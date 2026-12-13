package dev.peach.core;

import android.content.Context;
import android.view.MotionEvent;
import java.util.function.BiConsumer;

final class PeachKotlinSourceView extends PeachMount.KotlinSourceView {
  private final OneKotlinSourceHostView content;
  private final Runnable takeTouch;

  PeachKotlinSourceView(Context context, Runnable takeTouch, BiConsumer<String, String> events) {
    super(context);
    this.takeTouch = takeTouch;
    content = new OneKotlinSourceHostView(context, events);
    setClipChildren(false);
    addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
  }

  @Override void configure(PeachMount.KotlinSourceProps props) {
    content.configure(props.source, props.view, props.contractHash, props.props);
  }

  @Override void dispose() { content.dispose(); }

  @Override public boolean dispatchTouchEvent(MotionEvent event) {
    boolean handled = super.dispatchTouchEvent(event);
    if (handled) takeTouch.run();
    return handled;
  }
}
