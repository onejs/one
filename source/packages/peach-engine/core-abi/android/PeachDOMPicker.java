package dev.peach.core;

import android.content.Context;
import android.view.Gravity;
import android.widget.Button;

// an html control a tap opens as a picker dialog; its value sits inside the author's css box
// at the start edge, centered vertically, as a browser draws a select or date input
abstract class PeachDOMPicker extends Button {
  private final int[] padding = new int[4];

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

  void applyDOMPadding(long core, long node, float density) {
    if (!PeachEditText.readDOMPadding(core, node, density, padding)) return;
    if (getPaddingLeft() != padding[0] || getPaddingTop() != padding[1]
        || getPaddingRight() != padding[2] || getPaddingBottom() != padding[3])
      setPadding(padding[0], padding[1], padding[2], padding[3]);
  }
}
