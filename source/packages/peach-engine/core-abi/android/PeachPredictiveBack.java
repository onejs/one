package dev.peach.core;

import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import androidx.transition.Slide;
import androidx.transition.Transition;
import androidx.transition.TransitionListenerAdapter;
import androidx.transition.TransitionManager;
import androidx.transition.TransitionSeekController;

final class PeachPredictiveBack {
  private static final class Gesture {
    final ViewGroup stack;
    final View current;
    final View previous;
    TransitionSeekController controller;
    Runnable onCommit;
    float progress;
    boolean settling;

    Gesture(ViewGroup stack, View current, View previous) {
      this.stack = stack;
      this.current = current;
      this.previous = previous;
    }

    void restore() {
      current.setVisibility(View.VISIBLE);
      previous.setVisibility(View.INVISIBLE);
    }
  }

  private Gesture gesture;

  void remove(View stack) {
    if (gesture != null && gesture.stack == stack) clear();
  }

  boolean owns(View stack, View current, View previous) {
    if (gesture == null || gesture.stack != stack) return false;
    if (gesture.current == current && gesture.previous == previous) return true;
    clear();
    return false;
  }

  void start(ViewGroup stack, View current, View previous) {
    clear();
    Gesture next = new Gesture(stack, current, previous);
    Transition transition = new Slide(Gravity.END).addTarget(current);
    transition.addListener(new TransitionListenerAdapter() {
      @Override public void onTransitionEnd(Transition ended, boolean reverse) {
        if (gesture != next || next.onCommit == null || reverse) return;
        ended.removeListener(this);
        gesture = null;
        next.onCommit.run();
      }
    });
    next.controller = TransitionManager.controlDelayedTransition(stack, transition);
    if (next.controller == null) return;
    gesture = next;
    current.setVisibility(View.INVISIBLE);
    previous.setVisibility(View.VISIBLE);
    next.controller.addOnReadyListener(controller -> {
      if (gesture != next) return;
      if (controller.getDurationMillis() == 0) {
        clear();
        if (next.onCommit != null) next.onCommit.run();
      } else if (!next.settling) {
        controller.setCurrentFraction(next.progress);
      }
    });
  }

  void progress(float progress) {
    if (gesture == null || gesture.settling) return;
    gesture.progress = progress;
    if (gesture.controller.isReady()) gesture.controller.setCurrentFraction(progress);
  }

  void cancel() {
    Gesture current = gesture;
    if (current == null || current.settling) return;
    current.settling = true;
    current.controller.animateToStart(() -> {
      if (gesture != current) return;
      gesture = null;
      current.restore();
    });
  }

  boolean commit(Runnable onCommit) {
    if (gesture == null || gesture.settling) return false;
    gesture.settling = true;
    gesture.onCommit = onCommit;
    gesture.controller.animateToEnd();
    return true;
  }

  void clear() {
    Gesture current = gesture;
    if (current == null) return;
    gesture = null;
    TransitionManager.endTransitions(current.stack);
    current.restore();
  }
}
