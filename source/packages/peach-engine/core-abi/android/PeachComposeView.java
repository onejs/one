package dev.peach.core;

import android.content.Context;
import android.view.MotionEvent;
import dev.onejs.one.compose.PeachComposeNodeView;
import java.util.function.BiConsumer;
import java.util.Map;

final class PeachComposeView extends PeachMount.ComposeView {
  private final PeachComposeNodeView content;
  private final Runnable takeTouch;

  PeachComposeView(Context context, Runnable takeTouch, PeachImageLoader images, BiConsumer<String, String> events) {
    super(context);
    this.takeTouch = takeTouch;
    content = new PeachComposeNodeView(context, events, images::loadDrawable);
    setClipChildren(false);
    addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
  }

  @Override void configure(Map<String, Object> props) { content.configure(props); }

  @Override void place(PeachMount.ComposeView child, int index) {
    PeachComposeNodeView next = ((PeachComposeView) child).content;
    if (index < content.getLogicalChildCount() && content.logicalChildAt(index) == next)
      return;
    content.addLogicalChild(next, index);
  }

  @Override void remove(PeachMount.ComposeView child) {
    content.removeLogicalChild(((PeachComposeView) child).content);
  }

  @Override void dispose() { content.dispose(); }

  @Override public boolean dispatchTouchEvent(MotionEvent event) {
    boolean handled = super.dispatchTouchEvent(event);
    if (handled) takeTouch.run();
    return handled;
  }
}
