package dev.peach.core;

import android.content.Context;
import android.content.DialogInterface;
import android.view.View;
import android.view.ViewGroup;
import androidx.appcompat.app.AlertDialog;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import java.util.ArrayList;
import java.util.function.BiConsumer;
import org.json.JSONObject;

final class PeachMaterialDialog extends PeachDOMPresentation {
  private final BiConsumer<String, String> emit;
  private AlertDialog dialog;
  private Props latest;
  private Props shownAlert;

  PeachMaterialDialog(PeachActivity activity, Context context, long inputRoot, BiConsumer<String, String> emit) {
    super(activity, context, inputRoot, emit);
    this.emit = emit;
    content.addOnLayoutChangeListener(this::contentLayout);
  }

  @Override void apply(Props props) {
    latest = props;
    if (!props.open) {
      close();
      return;
    }
    boolean alert = props.kind == Props.MATERIAL_ALERT;
    boolean replacing = dialog != null;
    if (replacing) {
      if (!alert || props.sameAlert(shownAlert)) return;
      // a shown alert's buttons stay bound to the actions it drew, so present the new ones.
      AlertDialog replaced = dialog;
      dialog = null;
      replaced.dismiss();
    }
    shownAlert = alert ? props : null;

    MaterialAlertDialogBuilder builder = new MaterialAlertDialogBuilder(
        PeachTabs.materialContext(getContext()));
    ArrayList<Action> buttons = new ArrayList<>();
    int[] positions = {DialogInterface.BUTTON_POSITIVE, DialogInterface.BUTTON_NEGATIVE,
        DialogInterface.BUTTON_NEUTRAL};
    if (alert) {
      builder.setTitle(props.title).setMessage(props.message);
      Action cancel = null;
      for (Action action : props.actions) {
        if (cancel == null && "cancel".equals(action.role)) cancel = action;
        else buttons.add(action);
      }
      if (cancel != null) buttons.add(Math.min(1, buttons.size()), cancel);
      if (buttons.size() <= positions.length) {
        if (buttons.size() == 1 && cancel != null) positions[0] = DialogInterface.BUTTON_NEGATIVE;
        for (int index = 0; index < buttons.size(); index++) {
          String label = buttons.get(index).label;
          switch (positions[index]) {
            case DialogInterface.BUTTON_POSITIVE: builder.setPositiveButton(label, null); break;
            case DialogInterface.BUTTON_NEGATIVE: builder.setNegativeButton(label, null); break;
            case DialogInterface.BUTTON_NEUTRAL: builder.setNeutralButton(label, null); break;
          }
        }
      } else {
        CharSequence[] labels = new CharSequence[buttons.size()];
        for (int index = 0; index < labels.length; index++)
          labels[index] = buttons.get(index).label;
        // alert list dialogs display the message in the title area.
        String title = props.title;
        String message = props.message;
        builder.setTitle(title.isEmpty() ? message : message.isEmpty() ? title : title + "\n" + message);
        builder.setMessage(null);
        builder.setItems(labels, null);
      }
    } else {
      builder.setView(content);
    }
    AlertDialog presented = builder.create();
    dialog = presented;
    presented.setCanceledOnTouchOutside(props.dismissOutside);
    presented.setOnCancelListener(ignored -> emit.accept("dismiss", "{}"));
    presented.setOnDismissListener(ignored -> {
      if (dialog != presented) return;
      dialog = null;
      detachContent();
      // back and outside presses can be refused or ignored by a controlled root.
      activity.getWindow().getDecorView().post(() -> {
        if (dialog == null && latest != null && latest.open) apply(latest);
      });
    });
    presented.show();
    if (alert) {
      if (buttons.size() <= positions.length) {
        for (int index = 0; index < buttons.size(); index++) {
          Action action = buttons.get(index);
          presented.getButton(positions[index]).setOnClickListener(view -> choose(action));
        }
      } else {
        presented.getListView().setOnItemClickListener(
            (parent, view, position, id) -> choose(buttons.get(position)));
      }
    }
    if (!replacing) emit.accept("shown", "{}");
  }

  private void choose(Action item) {
    emit.accept("action", "{\"id\":" + JSONObject.quote(item.id) + "}");
  }

  private void contentLayout(View view, int left, int top, int right, int bottom,
      int oldLeft, int oldTop, int oldRight, int oldBottom) {
    if (right - left == oldRight - oldLeft && bottom - top == oldBottom - oldTop) return;
    float density = getResources().getDisplayMetrics().density;
    emit.accept("layout", "{\"width\":" + (right - left) / density
        + ",\"height\":" + (bottom - top) / density + "}");
  }

  private void detachContent() {
    if (content.getParent() instanceof ViewGroup)
      ((ViewGroup) content.getParent()).removeView(content);
  }

  @Override void close() {
    latest = null;
    shownAlert = null;
    if (dialog == null) return;
    AlertDialog closed = dialog;
    dialog = null;
    closed.dismiss();
    detachContent();
  }
}
