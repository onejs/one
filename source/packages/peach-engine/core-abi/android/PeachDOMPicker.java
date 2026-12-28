package dev.peach.core;

import android.content.Context;
import android.view.Gravity;
import android.view.MotionEvent;
import android.widget.Button;
import java.util.function.BooleanSupplier;

// an html control a tap opens as a picker dialog
abstract class PeachDOMPicker extends Button {
  private final BooleanSupplier canStartTouch;

  PeachDOMPicker(Context context, BooleanSupplier canStartTouch) {
    super(context, null, android.R.attr.borderlessButtonStyle);
    this.canStartTouch = canStartTouch;
    setAllCaps(false);
    setMinHeight(0);
    setMinimumHeight(0);
    setMinWidth(0);
    setMinimumWidth(0);
    setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
    setOnClickListener(view -> open());
  }

  @Override public boolean dispatchTouchEvent(MotionEvent event) {
    if (event.getActionMasked() == MotionEvent.ACTION_DOWN && !canStartTouch.getAsBoolean()) return false;
    return super.dispatchTouchEvent(event);
  }

  abstract void open();
}
