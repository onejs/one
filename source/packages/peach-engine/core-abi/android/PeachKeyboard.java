package dev.peach.core;

import android.view.View;
import android.view.animation.AnimationUtils;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsAnimationCompat;
import androidx.core.view.WindowInsetsCompat;
import java.util.List;

final class PeachKeyboard {
  interface Listener {
    void send(int phase, float height, float progress, long duration, int target, boolean inFrame);
  }

  private final View root;
  private final PeachReports reports;
  private final Listener listener;
  private WindowInsetsAnimationCompat transition;
  private int height;
  private int openHeight;
  private int destination;
  // ms of the vsync the transition started in
  private long started;

  PeachKeyboard(View root, PeachReports reports, PeachFrameLoop frames, Listener listener, Runnable insetsChanged) {
    this.root = root;
    this.reports = reports;
    this.listener = listener;
    ViewCompat.setWindowInsetsAnimationCallback(root, new WindowInsetsAnimationCompat.Callback(
        WindowInsetsAnimationCompat.Callback.DISPATCH_MODE_CONTINUE_ON_SUBTREE) {
        @Override public void onPrepare(WindowInsetsAnimationCompat animation) {
          if ((animation.getTypeMask() & WindowInsetsCompat.Type.ime()) == 0) return;
          transition = animation;
          // the one it takes over from has no step left
          frames.endSteps();
        }

        @Override public WindowInsetsAnimationCompat.BoundsCompat onStart(
            WindowInsetsAnimationCompat animation, WindowInsetsAnimationCompat.BoundsCompat bounds) {
          if (animation == transition) {
            if (destination > 0) openHeight = destination;
            emit(0, destination, animation.getDurationMillis());
            started = AnimationUtils.currentAnimationTimeMillis();
            frames.startSteps();
          }
          return bounds;
        }

        @Override public WindowInsetsCompat onProgress(
            WindowInsetsCompat insets, List<WindowInsetsAnimationCompat> animations) {
          if (transition != null && animations.contains(transition)) {
            height = insets.getInsets(WindowInsetsCompat.Type.ime()).bottom;
            emit(1, height, transition.getDurationMillis());
            // android starts a transition and takes its first step amid the draw, too late for a frame
            if (AnimationUtils.currentAnimationTimeMillis() == started) return insets;
            // the draw to come in this refresh shows the keyboard here
            reports.flush();
            frames.step();
          }
          return insets;
        }

        @Override public void onEnd(WindowInsetsAnimationCompat animation) {
          if (animation == transition) {
            transition = null;
            height = destination;
            emit(2, height, animation.getDurationMillis());
            frames.endSteps();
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
    reports.add(inFrame -> listener.send(phase, pixels / density, progress, duration, target, inFrame));
  }
}
