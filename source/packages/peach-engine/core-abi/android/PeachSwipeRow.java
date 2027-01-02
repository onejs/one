package dev.peach.core;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Rect;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import androidx.customview.widget.ViewDragHelper;
import com.google.android.material.button.MaterialButton;
import dev.onejs.onenative.OneNativeBackdropGroup;
import java.util.function.BiConsumer;
import java.util.function.Consumer;

final class PeachSwipeRow extends FrameLayout {
  final OneNativeBackdropGroup content;
  private final Context materialContext;
  private final LinearLayout leading;
  private final LinearLayout trailing;
  private final ViewDragHelper drag;
  private final Runnable takeTouch;
  private final Consumer<PeachSwipeRow> capture;
  private final BiConsumer<String, String> emit;
  private boolean fullLeading;
  private boolean fullTrailing;
  private int position;
  private boolean cancelled;
  private boolean tapToClose;
  private float downX;
  private float downY;
  private final Rect leadingClip = new Rect();
  private final Rect trailingClip = new Rect();

  PeachSwipeRow(Context context, Runnable takeTouch, Consumer<PeachSwipeRow> capture,
      BiConsumer<String, String> emit) {
    super(context);
    this.takeTouch = takeTouch;
    this.capture = capture;
    this.emit = emit;
    materialContext = PeachTabs.materialContext(context);
    leading = new LinearLayout(context);
    trailing = new LinearLayout(context);
    content = new OneNativeBackdropGroup(context) {
      @Override public boolean onTouchEvent(MotionEvent event) { return true; }
    };
    addView(leading, new FrameLayout.LayoutParams(LayoutParams.WRAP_CONTENT,
        LayoutParams.MATCH_PARENT, Gravity.START));
    addView(trailing, new FrameLayout.LayoutParams(LayoutParams.WRAP_CONTENT,
        LayoutParams.MATCH_PARENT, Gravity.END));
    addView(content, new FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT,
        LayoutParams.MATCH_PARENT));
    drag = ViewDragHelper.create(this, new ViewDragHelper.Callback() {
      @Override public boolean tryCaptureView(View child, int pointerId) {
        return child == content && (leading.getChildCount() > 0 || trailing.getChildCount() > 0);
      }

      @Override public int getViewHorizontalDragRange(View child) {
        return getWidth();
      }

      @Override public int clampViewPositionHorizontal(View child, int left, int dx) {
        int leftWidth = canFullSwipe(true) ? getWidth() : strip(true).getWidth();
        int rightWidth = canFullSwipe(false) ? getWidth() : strip(false).getWidth();
        return Math.max(-rightWidth, Math.min(leftWidth, left));
      }

      @Override public int clampViewPositionVertical(View child, int top, int dy) {
        return 0;
      }

      @Override public void onViewCaptured(View child, int pointerId) {
        takeTouch.run();
        ViewParent parent = getParent();
        if (parent != null) parent.requestDisallowInterceptTouchEvent(true);
        capture.accept(PeachSwipeRow.this);
      }

      @Override public void onViewPositionChanged(View child, int left, int top, int dx, int dy) {
        position = left;
        paintReveal();
      }

      @Override public void onViewReleased(View child, float vx, float vy) {
        boolean left = child.getLeft() > 0;
        int distance = Math.abs(child.getLeft());
        LinearLayout actions = strip(left);
        boolean commit = !cancelled && distance >= getWidth() / 2f && canFullSwipe(left);
        int first = actions.getChildCount() == 0 ? 0 : actions.getChildAt(0).getWidth();
        int target = !cancelled && !commit && distance > first / 4f
            ? Math.min(getWidth(), actions.getWidth()) : 0;
        if (drag.settleCapturedViewAt(left ? target : -target, 0)) postInvalidateOnAnimation();
        if (commit) emitAction(left != isRtl() ? "leading" : "trailing", 0);
      }
    });
    paintReveal();
  }

  static final class Props {
    final boolean fullLeading, fullTrailing;
    final Action[] leading, trailing;

    Props(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      fullLeading = record.flag();
      fullTrailing = record.flag();
      leading = readActions(record);
      trailing = readActions(record);
    }

    private static Action[] readActions(PeachContainerRecord record) {
      Action[] actions = new Action[record.count()];
      for (int index = 0; index < actions.length; index++) actions[index] = new Action(record);
      return actions;
    }
  }

  private static final class Action {
    final String title;
    final boolean destructive;
    final Integer color;

    Action(PeachContainerRecord record) {
      title = record.string("");
      destructive = record.flag();
      double rgba = record.number();
      color = Double.isNaN(rgba) ? null : Integer.rotateRight((int) (long) rgba, 8);
    }
  }

  void configure(Props props) {
    close();
    fullLeading = props.fullLeading;
    fullTrailing = props.fullTrailing;
    populate(leading, props.leading, "leading");
    populate(trailing, props.trailing, "trailing");
  }

  private void populate(LinearLayout strip, Action[] items, String edge) {
    strip.removeAllViews();
    for (int i = 0; i < items.length; i++) {
      Action item = items[i];
      final int index = i;
      MaterialButton button = new MaterialButton(materialContext);
      button.setText(item.title);
      if (item.color != null) {
        int color = item.color;
        button.setBackgroundTintList(ColorStateList.valueOf(color));
        button.setTextColor(androidx.core.graphics.ColorUtils.calculateLuminance(color) >= .179
            ? Color.BLACK : Color.WHITE);
      } else if (item.destructive) {
        button.setBackgroundTintList(ColorStateList.valueOf(
            com.google.android.material.color.MaterialColors.getColor(button,
                com.google.android.material.R.attr.colorError)));
        button.setTextColor(com.google.android.material.color.MaterialColors.getColor(button,
            com.google.android.material.R.attr.colorOnError));
      }
      button.setOnTouchListener((view, event) -> {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) takeTouch.run();
        return false;
      });
      button.setOnClickListener(view -> {
        close();
        emitAction(edge, index);
      });
      strip.addView(button, new LinearLayout.LayoutParams(
          ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }
  }

  @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    super.onLayout(changed, left, top, right, bottom);
    content.offsetLeftAndRight(position);
    paintReveal();
  }

  @Override public boolean onInterceptTouchEvent(MotionEvent event) {
    if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
      downX = event.getX();
      downY = event.getY();
      tapToClose = position != 0 && downX >= content.getLeft() && downX < content.getRight();
      cancelled = false;
      if (tapToClose) {
        takeTouch.run();
        return true;
      }
    }
    return drag.shouldInterceptTouchEvent(event);
  }

  @Override public boolean onTouchEvent(MotionEvent event) {
    int action = event.getActionMasked();
    if (action == MotionEvent.ACTION_CANCEL) cancelled = true;
    if (action == MotionEvent.ACTION_MOVE
        && (Math.abs(event.getX() - downX) > drag.getTouchSlop()
            || Math.abs(event.getY() - downY) > drag.getTouchSlop())) tapToClose = false;
    boolean closeOnUp = tapToClose && action == MotionEvent.ACTION_UP;
    drag.processTouchEvent(event);
    if (closeOnUp) close();
    return true;
  }

  @Override public void computeScroll() {
    if (drag.continueSettling(true)) postInvalidateOnAnimation();
  }

  void close() {
    if (position == 0) return;
    if (drag.smoothSlideViewTo(content, 0, 0)) postInvalidateOnAnimation();
  }

  private boolean isRtl() {
    return getLayoutDirection() == View.LAYOUT_DIRECTION_RTL;
  }

  private LinearLayout strip(boolean left) {
    return left != isRtl() ? leading : trailing;
  }

  private boolean canFullSwipe(boolean left) {
    return strip(left).getChildCount() > 0 && (left != isRtl() ? fullLeading : fullTrailing);
  }

  private void paintReveal() {
    LinearLayout left = strip(true);
    LinearLayout right = strip(false);
    int x = Math.max(0, Math.min(position, left.getWidth()));
    int y = Math.max(0, right.getWidth() + Math.min(0, position));
    leadingClip.set(0, 0, x, left.getHeight());
    trailingClip.set(y, 0, right.getWidth(), right.getHeight());
    left.setClipBounds(leadingClip);
    right.setClipBounds(trailingClip);
    left.setVisibility(position > 0 ? View.VISIBLE : View.INVISIBLE);
    right.setVisibility(position < 0 ? View.VISIBLE : View.INVISIBLE);
  }

  private void emitAction(String edge, int index) {
    emit.accept("action", "{\"edge\":\"" + edge + "\",\"index\":" + index + "}");
  }
}
