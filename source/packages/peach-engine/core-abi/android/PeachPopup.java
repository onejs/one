package dev.peach.core;

import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewTreeObserver;
import android.widget.PopupWindow;
import java.util.function.BiConsumer;

final class PeachPopup extends PeachDOMPresentation {
  private final ViewTreeObserver.OnPreDrawListener showOnLayout = this::showOnLayout;
  private final Runnable dismissWindow = this::dismissWindow;
  private PopupWindow window;
  private ViewTreeObserver pendingLayout;
  private Props spec;
  private final int[] rootLocation = new int[2];
  private final int[] anchorLocation = new int[2];
  private int x;
  private int y;
  private int offsetX;
  private int offsetY;
  private int width;
  private int height;
  private int activationKey = KeyEvent.KEYCODE_UNKNOWN;
  private boolean closing;

  PeachPopup(PeachActivity activity, Context context, long inputRoot, BiConsumer<String, String> emit) {
    super(activity, context, inputRoot, emit);
  }

  @Override void apply(Props next) {
    spec = next;
    if (!next.open) {
      close();
      return;
    }
    if (closing) dismissWindow();
    boolean dismissible = !next.manual;
    if (window != null && window.isFocusable() != dismissible) {
      window.setFocusable(dismissible);
      window.setOutsideTouchable(dismissible);
      window.update();
    }
    scheduleLayout();
  }

  @Override void hardwareKey(KeyEvent event) {
    int code = event.getKeyCode();
    if (code != KeyEvent.KEYCODE_ENTER && code != KeyEvent.KEYCODE_NUMPAD_ENTER &&
        code != KeyEvent.KEYCODE_DPAD_CENTER && code != KeyEvent.KEYCODE_SPACE) return;
    if (event.getAction() == KeyEvent.ACTION_DOWN) activationKey = code;
    else if (activationKey == code) {
      activationKey = KeyEvent.KEYCODE_UNKNOWN;
      if (closing) dismissWindow();
    }
  }

  void scheduleLayout() {
    if (spec == null || !spec.open || pendingLayout != null) return;
    pendingLayout = getViewTreeObserver();
    pendingLayout.addOnPreDrawListener(showOnLayout);
    // the popup's content is in its own window, so a change there alone draws nothing here
    getRootView().invalidate();
  }

  private boolean showOnLayout() {
    cancelLayout();
    ContentRect frame = spec.contentRect;
    if (getWindowToken() == null || content.getChildCount() == 0 || frame == null) return true;
    float density = getResources().getDisplayMetrics().density;
    double left = frame.x;
    double top = frame.y;
    x = (int) Math.round(left * density);
    y = (int) Math.round(top * density);
    int nextWidth = (int) Math.round((left + frame.width) * density) - x;
    int nextHeight = (int) Math.round((top + frame.height) * density) - y;
    if (nextWidth <= 0 || nextHeight <= 0) {
      close();
      return true;
    }
    getRootView().getLocationOnScreen(rootLocation);
    getLocationOnScreen(anchorLocation);
    int nextOffsetX = x + rootLocation[0] - anchorLocation[0];
    int nextOffsetY = y + rootLocation[1] - anchorLocation[1] - getHeight();
    if (window != null && width == nextWidth && height == nextHeight &&
        offsetX == nextOffsetX && offsetY == nextOffsetY) return true;
    width = nextWidth;
    height = nextHeight;
    offsetX = nextOffsetX;
    offsetY = nextOffsetY;
    if (window != null) {
      window.update(this, offsetX, offsetY, width, height);
      return true;
    }
    boolean dismissible = !spec.manual;
    PopupWindow anchorWindow = new PopupWindow(content, width, height, dismissible);
    window = anchorWindow;
    anchorWindow.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
    anchorWindow.setOutsideTouchable(dismissible);
    anchorWindow.setOnDismissListener(() -> {
      if (window != anchorWindow) return;
      window = null;
      if (closing) dismissWindow();
      else emitDismiss(spec);
    });
    anchorWindow.showAsDropDown(this, offsetX, offsetY, Gravity.LEFT);
    return true;
  }

  @Override void offsetContentTouch(MotionEvent event, int[] anchor) {
    event.offsetLocation(x, y);
  }

  private void cancelLayout() {
    if (pendingLayout == null) return;
    if (pendingLayout.isAlive()) pendingLayout.removeOnPreDrawListener(showOnLayout);
    pendingLayout = null;
  }

  @Override void close() {
    cancelLayout();
    if (window == null || closing) return;
    if (activationKey == KeyEvent.KEYCODE_UNKNOWN) {
      dismissWindow();
      return;
    }
    // keep the input channel alive until the key that activated the item is released.
    closing = true;
    content.setAlpha(0);
    window.setTouchable(false);
    window.update();
    content.postDelayed(dismissWindow, 1000);
  }

  private void dismissWindow() {
    content.removeCallbacks(dismissWindow);
    activationKey = KeyEvent.KEYCODE_UNKNOWN;
    closing = false;
    content.setAlpha(1);
    PopupWindow closed = window;
    window = null;
    if (closed != null) closed.dismiss();
  }
}
