package dev.peach.core;

import android.content.Context;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.widget.FrameLayout;
import dev.onejs.onenative.OneNativeBackdropGroup;
import java.util.function.BiConsumer;

abstract class PeachDOMPresentation extends FrameLayout {
  static final class Action {
    final String id, label, role;

    Action(PeachContainerRecord record) {
      id = record.string("");
      label = record.string("");
      role = record.string("");
    }

    boolean same(Action other) {
      return id.equals(other.id) && label.equals(other.label) && role.equals(other.role);
    }
  }

  static final class ContentRect {
    final double x, y, width, height;

    ContentRect(PeachContainerRecord record) {
      x = record.number();
      y = record.number();
      width = record.number();
      height = record.number();
    }
  }

  static final class Props {
    static final int DIALOG = 1, MATERIAL_CARD = 2, MATERIAL_ALERT = 3;
    final int kind, revision, acknowledged;
    final boolean open, manual, dismissOutside;
    final ContentRect contentRect;
    final String title, message;
    final Action[] actions;

    Props(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      kind = (int) record.number();
      open = record.flag();
      revision = (int) record.number();
      acknowledged = (int) record.number();
      manual = record.flag();
      dismissOutside = record.flag();
      contentRect = record.flag() ? new ContentRect(record) : null;
      title = record.string("");
      message = record.string("");
      actions = new Action[record.count()];
      for (int index = 0; index < actions.length; index++) actions[index] = new Action(record);
    }

    boolean sameAlert(Props other) {
      if (other == null || !title.equals(other.title) || !message.equals(other.message) ||
          actions.length != other.actions.length) return false;
      for (int index = 0; index < actions.length; index++)
        if (!actions[index].same(other.actions[index])) return false;
      return true;
    }
  }

  final PeachActivity activity;
  final OneNativeBackdropGroup content;
  private final BiConsumer<String, String> emit;

  PeachDOMPresentation(PeachActivity activity, Context context, long inputRoot, BiConsumer<String, String> emit) {
    super(context);
    this.activity = activity;
    this.emit = emit;
    content = new PeachActivity.HardwareKeyFrame(activity, context) {
      private final int[] anchor = new int[2];

      @Override public boolean dispatchTouchEvent(MotionEvent event) {
        MotionEvent coreEvent = MotionEvent.obtain(event);
        offsetContentTouch(coreEvent, anchor);
        try {
          return activity.dispatchCoreTouch(coreEvent, inputRoot, () -> super.dispatchTouchEvent(event));
        } finally {
          coreEvent.recycle();
        }
      }

      @Override public boolean onTouchEvent(MotionEvent event) { return true; }

      @Override public boolean dispatchKeyEventPreIme(KeyEvent event) {
        if (event.getAction() == KeyEvent.ACTION_DOWN) hardwareKey(event);
        boolean handled = super.dispatchKeyEventPreIme(event);
        if (event.getAction() == KeyEvent.ACTION_UP) hardwareKey(event);
        return handled;
      }

      @Override public boolean dispatchKeyEvent(KeyEvent event) {
        return super.dispatchKeyEvent(event) || activity.dispatchPeachCommand(event, findFocus(), false);
      }

      @Override public boolean dispatchKeyShortcutEvent(KeyEvent event) {
        return super.dispatchKeyShortcutEvent(event) || activity.dispatchPeachCommand(event, findFocus(), true);
      }
    };
  }

  void offsetContentTouch(MotionEvent event, int[] anchor) {
    // dispatchTouchEvent here already receives content-local coordinates.
    getLocationInWindow(anchor);
    event.offsetLocation(anchor[0], anchor[1]);
  }

  final void emitDismiss(Props spec) {
    emit.accept("dismiss", "{\"revision\":" + spec.revision + ",\"eventCount\":" + (spec.acknowledged + 1) + "}");
  }

  void hardwareKey(KeyEvent event) {}
  abstract void apply(Props spec);
  abstract void close();
}
