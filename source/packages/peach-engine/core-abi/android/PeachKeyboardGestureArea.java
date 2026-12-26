package dev.peach.core;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Insets;
import android.os.Build;
import android.os.CancellationSignal;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.WindowInsets;
import android.view.WindowInsetsAnimationControlListener;
import android.view.WindowInsetsAnimationController;
import android.view.WindowInsetsController;
import android.view.animation.LinearInterpolator;
import android.widget.FrameLayout;

final class PeachKeyboardGestureArea extends FrameLayout {
  private final ViewConfiguration touch;
  private boolean showOnSwipeUp;
  private boolean dismissOnSwipeDown;
  private boolean followsFinger;
  private boolean boxNone;
  private int offset;
  private boolean initiallyShown;
  private float startX;
  private float startY;
  private float movement;
  private VelocityTracker velocity;
  private CancellationSignal request;
  private WindowInsetsAnimationController animation;
  private ValueAnimator settle;
  private final Runnable settles;

  // settles is told once the finger is gone and the keyboard goes the rest of its way by itself
  PeachKeyboardGestureArea(Context context, Runnable settles) {
    super(context);
    this.settles = settles;
    touch = ViewConfiguration.get(context);
  }

  void configure(boolean show, boolean dismiss, boolean follows, boolean boxNone, double offset) {
    showOnSwipeUp = show;
    dismissOnSwipeDown = dismiss;
    followsFinger = follows;
    this.boxNone = boxNone;
    this.offset = (int) Math.round(offset * getResources().getDisplayMetrics().density);
  }

  @Override public boolean dispatchTouchEvent(MotionEvent event) {
    if (Build.VERSION.SDK_INT >= 30) {
      switch (event.getActionMasked()) {
        case MotionEvent.ACTION_DOWN:
          stopTracking();
          if (showOnSwipeUp || dismissOnSwipeDown) {
            velocity = VelocityTracker.obtain();
            velocity.addMovement(event);
            startX = event.getRawX();
            startY = event.getRawY();
            movement = 0;
          }
          break;
        case MotionEvent.ACTION_MOVE:
          if (velocity != null) move(event);
          break;
        case MotionEvent.ACTION_UP:
          if (velocity != null && animation != null && animation.isReady()) {
            velocity.addMovement(event);
            velocity.computeCurrentVelocity(1000);
            finishGesture(velocity.getYVelocity());
          } else if (request != null) {
            request.cancel();
          }
          stopTracking();
          break;
        case MotionEvent.ACTION_CANCEL:
        case MotionEvent.ACTION_POINTER_DOWN:
          if (velocity != null && request != null) request.cancel();
          stopTracking();
          break;
      }
    }
    return super.dispatchTouchEvent(event);
  }

  @Override public boolean onTouchEvent(MotionEvent event) {
    return (velocity != null && !boxNone) || super.onTouchEvent(event);
  }

  @Override protected void onDetachedFromWindow() {
    if (request != null) request.cancel();
    stopTracking();
    super.onDetachedFromWindow();
  }

  private void stopTracking() {
    if (velocity != null) velocity.recycle();
    velocity = null;
  }

  private void move(MotionEvent event) {
    velocity.addMovement(event);
    if (settle != null) return;
    float dy = event.getRawY() - startY;
    if (request != null) {
      movement = dy;
      if (animation != null && animation.isReady()) followDrag();
      return;
    }
    if (Math.abs(dy) < touch.getScaledTouchSlop()
        || Math.abs(dy) <= Math.abs(event.getRawX() - startX)) return;
    WindowInsets insets = getRootWindowInsets();
    WindowInsetsController controller = getWindowInsetsController();
    if (insets == null || controller == null) return;
    int ime = WindowInsets.Type.ime();
    initiallyShown = insets.isVisible(ime);
    if (initiallyShown ? !dismissOnSwipeDown || dy <= 0 : !showOnSwipeUp || dy >= 0) return;
    if (initiallyShown && followsFinger) {
      View window = getRootView();
      int[] position = new int[2];
      window.getLocationOnScreen(position);
      if (position[1] + window.getHeight() - event.getRawY()
          > insets.getInsets(ime).bottom + offset) return;
    }
    startY = event.getRawY();
    request = new CancellationSignal();
    controller.controlWindowInsetsAnimation(ime, -1, new LinearInterpolator(), request,
        new WindowInsetsAnimationControlListener() {
          @Override public void onReady(WindowInsetsAnimationController control, int types) {
            animation = control;
            followDrag();
          }

          @Override public void onFinished(WindowInsetsAnimationController control) { resetControl(); }

          @Override public void onCancelled(WindowInsetsAnimationController control) { resetControl(); }
        });
  }

  private void followDrag() {
    int start = (initiallyShown ? animation.getShownStateInsets() : animation.getHiddenStateInsets()).bottom;
    setImeInset(start - Math.round(movement));
  }

  private void setImeInset(int bottom) {
    int hidden = animation.getHiddenStateInsets().bottom;
    int shown = animation.getShownStateInsets().bottom;
    int current = Math.max(hidden, Math.min(shown, bottom));
    float open = shown == hidden ? 0f : (float) (current - hidden) / (shown - hidden);
    Insets insets = animation.getCurrentInsets();
    animation.setInsetsAndAlpha(
        Insets.of(insets.left, insets.top, insets.right, current), 1f, initiallyShown ? 1f - open : open);
  }

  private void finishGesture(float velocityY) {
    WindowInsetsAnimationController control = animation;
    int hidden = control.getHiddenStateInsets().bottom;
    int shown = control.getShownStateInsets().bottom;
    int current = control.getCurrentInsets().bottom;
    boolean open = current != (initiallyShown ? shown : hidden)
        ? Math.abs(velocityY) >= touch.getScaledMinimumFlingVelocity()
            ? velocityY < 0 : current - hidden >= shown - current
        : initiallyShown;
    int target = open ? shown : hidden;
    if (current == target) {
      control.finish(open);
      return;
    }
    settle = ValueAnimator.ofInt(current, target);
    settle.addUpdateListener(value -> {
      if (control.isReady()) setImeInset((int) value.getAnimatedValue());
    });
    settle.addListener(new AnimatorListenerAdapter() {
      @Override public void onAnimationEnd(Animator value) {
        settle = null;
        if (control.isReady()) control.finish(open);
      }
    });
    settle.start();
    settles.run();
  }

  private void resetControl() {
    request = null;
    animation = null;
    if (settle != null) settle.cancel();
  }
}
