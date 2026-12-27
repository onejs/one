package dev.peach.core;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.view.View;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.RadioButton;

// an html checkbox or radio as android's own. the page hears the tap and flips it, so the view only shows the state
final class PeachDOMCheckable {
  static final class Props {
    final boolean radio, checked, disabled;
    final Integer tint;

    Props(PeachContainerRecord record) {
      radio = record.flag();
      checked = record.flag();
      disabled = record.flag();
      tint = record.color();
    }
  }

  static CompoundButton create(Context context, Props props) {
    CompoundButton view = props.radio ? new RadioButton(context) {
      @Override public void toggle() {}
      @Override protected void onDraw(Canvas canvas) { fit(this, canvas); super.onDraw(canvas); }
    } : new CheckBox(context) {
      @Override public void toggle() {}
      @Override protected void onDraw(Canvas canvas) { fit(this, canvas); super.onDraw(canvas); }
    };
    // the css box is the control's size
    view.setMinimumWidth(0);
    view.setMinimumHeight(0);
    view.setPadding(0, 0, 0, 0);
    configure(view, props);
    return view;
  }

  // a smaller css box shrinks the control with it, as in a browser
  private static void fit(CompoundButton view, Canvas canvas) {
    Drawable button = view.getButtonDrawable();
    if (button == null) return;
    final float scale = Math.min((float) view.getWidth() / button.getIntrinsicWidth(),
        (float) view.getHeight() / button.getIntrinsicHeight());
    if (scale < 1) canvas.scale(scale, scale, 0, view.getHeight() / 2f);
  }

  static void configure(CompoundButton view, Props props) {
    if (props.tint == null && view.getTag() != null) view.setButtonDrawable(themed(view.getContext(), props.radio));
    // a tint colors the drawable itself: one set on the view goes over every drawable it takes later
    if (props.tint != null) view.getButtonDrawable().mutate().setTint(props.tint);
    view.setTag(props.tint);
    view.setChecked(props.checked);
    view.setEnabled(!props.disabled);
  }

  // a tint taken off leaves a drawable no colors, so the theme's own comes from a new control
  private static Drawable themed(Context context, boolean radio) {
    return (radio ? new RadioButton(context) : new CheckBox(context)).getButtonDrawable();
  }

  static boolean shows(View view, Props props) {
    return props == null ? !(view instanceof CheckBox || view instanceof RadioButton)
        : props.radio ? view instanceof RadioButton : view instanceof CheckBox;
  }
}
