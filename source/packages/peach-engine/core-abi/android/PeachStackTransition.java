package dev.peach.core;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.AnimatorSet;
import android.animation.ObjectAnimator;
import android.graphics.Rect;
import android.util.LongSparseArray;
import android.view.View;
import android.view.animation.AnimationUtils;
import android.view.animation.Interpolator;
import android.view.animation.LinearInterpolator;

// pushes and pops play the platform's activity open and close transitions (activity_open_*
// and activity_close_* in frameworks/base), the default react-native-screens transitions on android
final class PeachStackTransition {
  interface Retired {
    void send(long stack, long screen);
  }

  private static final class Shown {
    final long current;
    final long leaving;

    Shown(long current, long leaving) {
      this.current = current;
      this.leaving = leaving;
    }
  }

  private final Retired retired;
  private final LongSparseArray<Shown> shown = new LongSparseArray<>();
  private final LongSparseArray<AnimatorSet> running = new LongSparseArray<>();

  PeachStackTransition(Retired retired) {
    this.retired = retired;
  }

  // returns whether a transition owns the visibility of the stack's screens. a popped screen
  // stays mounted as `leaving` until its close ends and the stack reports it retired.
  boolean apply(long stack, long current, long previous, long leaving, View currentView,
      View previousView, View leavingView) {
    Shown last = shown.get(stack);
    shown.put(stack, new Shown(current, leaving));
    if (last != null && last.current == current && last.leaving == leaving)
      return running.get(stack) != null;
    end(stack);
    if (leaving != 0 && (last == null || last.leaving != leaving)) {
      // a predictive back gesture has already slid the popped screen away and hidden it
      if (currentView == null || leavingView == null
          || leavingView.getVisibility() != View.VISIBLE) {
        retired.send(stack, leaving);
        return false;
      }
      close(stack, leaving, currentView, previousView, leavingView);
      return true;
    }
    if (last == null || last.current != previous || currentView == null || previousView == null)
      return false;
    open(stack, currentView, previousView);
    return true;
  }

  void end(long stack) {
    AnimatorSet set = running.get(stack);
    if (set != null) set.end();
  }

  void remove(long stack) {
    end(stack);
    shown.remove(stack);
  }

  private void open(long stack, View current, View previous) {
    float distance = distance(current);
    ObjectAnimator enter = slide(current, distance, 0);
    ObjectAnimator exit = slide(previous, 0, -distance);
    ObjectAnimator fade = fade(current, 0, 1, 50);
    clipBeside(enter, previous, current);
    AnimatorSet set = new AnimatorSet();
    set.playTogether(enter, exit, fade);
    finish(set, stack, () -> {
      current.setTranslationX(0);
      current.setAlpha(1);
      previous.setTranslationX(0);
      previous.setClipBounds(null);
      previous.setVisibility(View.INVISIBLE);
    });
    current.setAlpha(0);
    current.setTranslationX(distance);
    current.setVisibility(View.VISIBLE);
    previous.setVisibility(View.VISIBLE);
    set.start();
  }

  // the closing screen stays above the one it uncovers, as a closing activity does
  private void close(long stack, long leaving, View current, View previous, View closing) {
    float distance = distance(current);
    ObjectAnimator enter = slide(current, -distance, 0);
    ObjectAnimator exit = slide(closing, 0, distance);
    ObjectAnimator fade = fade(closing, 1, 0, 35);
    clipBeside(exit, current, closing);
    AnimatorSet set = new AnimatorSet();
    set.playTogether(enter, exit, fade);
    finish(set, stack, () -> {
      current.setTranslationX(0);
      current.setClipBounds(null);
      closing.setVisibility(View.INVISIBLE);
      closing.setTranslationX(0);
      closing.setAlpha(1);
      retired.send(stack, leaving);
    });
    current.setTranslationX(-distance);
    current.setVisibility(View.VISIBLE);
    if (previous != null) previous.setVisibility(View.INVISIBLE);
    set.start();
  }

  private void finish(AnimatorSet set, long stack, Runnable done) {
    set.addListener(new AnimatorListenerAdapter() {
      @Override public void onAnimationEnd(Animator animation) {
        if (running.get(stack) != set) return;
        running.remove(stack);
        done.run();
      }
    });
    running.put(stack, set);
  }

  // an activity is opaque once faded in, so the screen under it shows only beside it
  private static void clipBeside(ObjectAnimator tick, View covered, View covering) {
    Rect uncovered = new Rect();
    tick.addUpdateListener(animator -> {
      if (covering.getAlpha() < 1) {
        covered.setClipBounds(null);
        return;
      }
      uncovered.set(0, 0, Math.round(covering.getTranslationX() - covered.getTranslationX()),
          covered.getHeight());
      covered.setClipBounds(uncovered);
    });
  }

  private static float distance(View view) {
    return 96 * view.getResources().getDisplayMetrics().density;
  }

  private static ObjectAnimator slide(View view, float from, float to) {
    ObjectAnimator slide = ObjectAnimator.ofFloat(view, View.TRANSLATION_X, from, to);
    Interpolator emphasized = AnimationUtils.loadInterpolator(view.getContext(),
        android.R.interpolator.fast_out_extra_slow_in);
    slide.setInterpolator(emphasized);
    slide.setDuration(450);
    return slide;
  }

  private static ObjectAnimator fade(View view, float from, float to, long delay) {
    ObjectAnimator fade = ObjectAnimator.ofFloat(view, View.ALPHA, from, to);
    fade.setInterpolator(new LinearInterpolator());
    fade.setStartDelay(delay);
    fade.setDuration(83);
    return fade;
  }
}
