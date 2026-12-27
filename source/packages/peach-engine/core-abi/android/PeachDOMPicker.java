package dev.peach.core;

import android.content.Context;
import android.view.Gravity;
import android.widget.Button;

// an html control a tap opens as a picker dialog
abstract class PeachDOMPicker extends Button {
  PeachDOMPicker(Context context) {
    super(context, null, android.R.attr.borderlessButtonStyle);
    setAllCaps(false);
    setMinHeight(0);
    setMinimumHeight(0);
    setMinWidth(0);
    setMinimumWidth(0);
    setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
    setOnClickListener(view -> open());
  }

  abstract void open();
}
