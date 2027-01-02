package dev.peach.core;

import android.content.Context;
import android.graphics.Color;
import android.view.MotionEvent;
import android.view.View;
import androidx.swiperefreshlayout.widget.SwipeRefreshLayout;
import dev.onejs.onenative.OneNativeBackdropGroup;

final class PeachRefreshLayout extends SwipeRefreshLayout {
  final OneNativeBackdropGroup content;
  private final Runnable takeTouch;
  private final PeachActivity activity;
  private final long node;
  private boolean interceptDisallowed;
  private int size = DEFAULT;
  private float offset;
  private boolean refreshing;
  private boolean ready;

  PeachRefreshLayout(PeachActivity activity, Context context, long node, Runnable takeTouch, Runnable requestRefresh) {
    super(context);
    this.activity = activity;
    this.node = node;
    this.takeTouch = takeTouch;
    content = new OneNativeBackdropGroup(context);
    addView(content);
    setOnChildScrollUpCallback((parent, child) -> {
      View scroll = content.getChildAt(0);
      return scroll != null && scroll.canScrollVertically(-1);
    });
    setOnRefreshListener(requestRefresh::run);
  }

  static final class Props {
    final boolean enabled, large, refreshing;
    final float offset;
    final int background;
    final int[] colors;

    Props(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      enabled = record.flag();
      large = record.flag();
      offset = (float) record.number();
      refreshing = record.flag();
      background = record.color(0xfffafafa);
      int count = record.count();
      colors = new int[Math.max(1, count)];
      if (count == 0) colors[0] = Color.BLACK;
      for (int index = 0; index < count; index++) colors[index] = record.color(Color.BLACK);
    }
  }

  void configure(Props props) {
    setEnabled(props.enabled);
    int nextSize = props.large ? LARGE : DEFAULT;
    if (size != nextSize) {
      size = nextSize;
      setSize(size);
    }
    offset = props.offset;
    setProgressBackgroundColorSchemeColor(props.background);
    setColorSchemeColors(props.colors);
    refreshing = props.refreshing;
    if (ready) applyProgress();
  }

  private void applyProgress() {
    float density = getResources().getDisplayMetrics().density;
    int diameter = getProgressCircleDiameter();
    int start = Math.round(offset * density) - diameter;
    int end = Math.round((offset + 64) * density) - diameter;
    if (start != getProgressViewStartOffset() || end != getProgressViewEndOffset())
      setProgressViewOffset(false, start, end);
    setRefreshing(refreshing);
  }

  @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    super.onLayout(changed, left, top, right, bottom);
    if (!ready) {
      ready = true;
      applyProgress();
    }
  }

  @Override public boolean onInterceptTouchEvent(MotionEvent event) {
    if (event.getActionMasked() == MotionEvent.ACTION_DOWN) interceptDisallowed = false;
    if (event.getActionMasked() == MotionEvent.ACTION_MOVE
        && (interceptDisallowed || !activity.allowsPullToRefresh(node))) return false;
    boolean intercept = super.onInterceptTouchEvent(event);
    if (intercept) {
      takeTouch.run();
      getParent().requestDisallowInterceptTouchEvent(true);
    }
    return intercept;
  }

  @Override public boolean onTouchEvent(MotionEvent event) {
    return (event.getActionMasked() != MotionEvent.ACTION_MOVE || activity.allowsPullToRefresh(node))
        && super.onTouchEvent(event);
  }

  @Override public void requestDisallowInterceptTouchEvent(boolean disallow) {
    interceptDisallowed = disallow;
    if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(disallow);
  }
}
