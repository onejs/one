package dev.peach.core;

import android.content.Context;
import android.view.ContextThemeWrapper;
import android.widget.ArrayAdapter;
import android.widget.Spinner;
import androidx.appcompat.app.AlertDialog;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;
import org.json.JSONObject;

final class PeachDOMSelect extends PeachDOMPicker {
  private final BiConsumer<String, String> emit;
  private Props spec;

  static final class Props {
    final String selection, label;
    final boolean disabled;
    final int acknowledged;
    final Option[] options;

    Props(PeachContainerRecord record) {
      selection = record.string("");
      label = record.string("");
      disabled = record.flag();
      acknowledged = (int) record.number();
      options = new Option[record.count()];
      for (int index = 0; index < options.length; index++) options[index] = new Option(record);
    }
  }

  private static final class Option {
    final String key, label;
    final boolean disabled;
    Option(PeachContainerRecord record) {
      key = record.string("");
      label = record.string("");
      disabled = record.flag();
    }
  }
  private AlertDialog picker;

  PeachDOMSelect(Context context, BooleanSupplier canStartTouch, BiConsumer<String, String> emit) {
    super(context, canStartTouch);
    this.emit = emit;
  }

  void configure(Props next) {
    close();
    spec = next;
    Option[] options = spec.options;
    int selected = selectedIndex(options);
    setText(selected < 0 ? "" : options[selected].label);
    setContentDescription(spec.label);
    setEnabled(!spec.disabled);
  }

  private int selectedIndex(Option[] options) {
    String key = spec.selection;
    for (int index = 0; index < options.length; index++)
      if (options[index].key.equals(key)) return index;
    return -1;
  }

  @Override void open() {
    if (picker != null || !isEnabled()) return;
    Option[] options = spec.options;
    String[] labels = new String[options.length];
    for (int index = 0; index < labels.length; index++)
      labels[index] = options[index].label;
    Context themed = new ContextThemeWrapper(getContext(), PeachActivity.materialTheme(getContext()));
    ArrayAdapter<String> rows = new ArrayAdapter<String>(themed,
        android.R.layout.simple_list_item_single_choice, labels) {
      @Override public boolean areAllItemsEnabled() { return false; }
      @Override public boolean isEnabled(int position) {
        return !options[position].disabled;
      }
    };
    picker = new AlertDialog.Builder(themed)
        .setSingleChoiceItems(rows, selectedIndex(options), (dialog, index) -> {
          close();
          String key = options[index].key;
          int count = spec.acknowledged + 1;
          emit.accept("change", "{\"key\":" + JSONObject.quote(key) + ",\"eventCount\":" + count + "}");
        }).create();
    picker.setOnDismissListener(dialog -> { if (picker == dialog) picker = null; });
    picker.show();
  }

  void close() {
    if (picker == null) return;
    AlertDialog open = picker;
    picker = null;
    open.dismiss();
  }

  @Override public CharSequence getAccessibilityClassName() { return Spinner.class.getName(); }

  @Override protected void onDetachedFromWindow() {
    close();
    super.onDetachedFromWindow();
  }
}
