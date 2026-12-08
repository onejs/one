package dev.peach.core;

import android.view.View;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsAnimationCompat;
import androidx.core.view.WindowInsetsCompat;
import java.util.List;

final class PeachKeyboard {
  interface Listener {
    void send(int phase, float height, float progress, long duration, int target);
  }

  private final View root;
  private final Listener listener;
  private WindowInsetsAnimationCompat transition;
  private int height;
  private int openHeight;
  private int destination;

  PeachKeyboard(View root, Listener listener, Runnable insetsChanged) {
    this.root = root;
    this.listener = listener;
    ViewCompat.setWindowInsetsAnimationCallback(root, new WindowInsetsAnimationCompat.Callback(
        WindowInsetsAnimationCompat.Callback.DISPATCH_MODE_CONTINUE_ON_SUBTREE) {
        @Override public void onPrepare(WindowInsetsAnimationCompat animation) {
          if ((animation.getTypeMask() & WindowInsetsCompat.Type.ime()) != 0) transition = animation;
        }

        @Override public WindowInsetsAnimationCompat.BoundsCompat onStart(
            WindowInsetsAnimationCompat animation, WindowInsetsAnimationCompat.BoundsCompat bounds) {
          if (animation == transition) {
            if (destination > 0) openHeight = destination;
            emit(0, destination, animation.getDurationMillis());
          }
          return bounds;
        }

        @Override public WindowInsetsCompat onProgress(
            WindowInsetsCompat insets, List<WindowInsetsAnimationCompat> animations) {
          if (transition != null && animations.contains(transition)) {
            height = insets.getInsets(WindowInsetsCompat.Type.ime()).bottom;
            emit(1, height, transition.getDurationMillis());
          }
          return insets;
        }

        @Override public void onEnd(WindowInsetsAnimationCompat animation) {
          if (animation == transition) {
            transition = null;
            height = destination;
            emit(2, height, animation.getDurationMillis());
          }
        }
    });
    ViewCompat.setOnApplyWindowInsetsListener(root, (view, insets) -> {
      destination = insets.getInsets(WindowInsetsCompat.Type.ime()).bottom;
      if (transition == null && height != destination) {
        height = destination;
        if (height > 0) openHeight = height;
        emit(0, height, 0);
        emit(1, height, 0);
        emit(2, height, 0);
      }
      insetsChanged.run();
      return insets;
    });
  }

  private void emit(int phase, int pixels, long duration) {
    View focused = root.findFocus();
    int target = focused instanceof PeachEditText ? ((PeachEditText) focused).nativeTag() : -1;
    float density = root.getResources().getDisplayMetrics().density;
    float progress = openHeight == 0 ? 0f : Math.min(1f, (float) pixels / openHeight);
    listener.send(phase, pixels / density, progress, duration, target);
  }
}
