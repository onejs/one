package dev.peach.core;

import android.content.Context;
import android.os.Bundle;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.widget.FrameLayout;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentContainerView;
import androidx.fragment.app.FragmentManager;
import androidx.fragment.app.FragmentTransaction;
import androidx.transition.Fade;
import androidx.transition.Slide;
import androidx.transition.Transition;
import androidx.transition.TransitionListenerAdapter;
import com.google.android.material.transition.Hold;
import com.google.android.material.transition.MaterialSharedAxis;
import dev.onejs.onenative.OneNativeBackdropGroup;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;

// a stack's screens are fragments. its own FragmentManager keeps the back stack, plays the
// transitions and takes the system back, as NavHostFragment does for a navigation graph
final class PeachStack extends FrameLayout {
  interface Events {
    void retired(long screen);
    // android popped `from` by itself and shows `to`
    void popped(long from, long to);
    // the manager may have added back callbacks above the page's
    void restacked();
  }

  public static final class Host extends Fragment {
    private PeachStack stack;

    public Host() {}

    // the page mounts its own screens again, so a host android restored goes, with its screens
    @Override public void onCreate(Bundle state) {
      super.onCreate(state);
      if (stack == null)
        getParentFragmentManager().beginTransaction().remove(this).commitAllowingStateLoss();
    }

    @Override public void onResume() {
      super.onResume();
      if (stack != null) stack.post(stack::resumed);
    }

    @Override public View onCreateView(LayoutInflater inflater, ViewGroup parent, Bundle state) {
      if (stack == null) return null;
      FragmentContainerView container = new FragmentContainerView(stack.getContext());
      container.setId(stack.containerId);
      return container;
    }
  }

  public static final class Screen extends Fragment {
    private PeachStack stack;
    private long node;
    private OneNativeBackdropGroup frame;

    public Screen() {}

    @Override public View onCreateView(LayoutInflater inflater, ViewGroup parent, Bundle state) {
      if (stack == null) return null;
      frame = new OneNativeBackdropGroup(stack.getContext());
      frame.setTransitionGroup(true);
      frame.setTag(this);
      show();
      return frame;
    }

    @Override public void onDestroyView() {
      super.onDestroyView();
      if (frame != null) frame.removeAllViews();
      frame = null;
      if (stack != null && !stack.entries.contains(node)) stack.release(node);
    }

    private void transitions(int animation, Screen covered) {
      setEnterTransition(transition(animation, true, false));
      setReturnTransition(transition(animation, false, false));
      if (covered == null) return;
      covered.setExitTransition(transition(animation, true, true));
      covered.setReenterTransition(transition(animation, false, true));
    }

    private static Transition transition(int animation, boolean forward, boolean covered) {
      if (animation == NONE) return null;
      Transition transition = style(animation, forward, covered);
      transition.addListener(new TransitionListenerAdapter() {
        @Override public void onTransitionStart(Transition moving) { transitions++; }
        @Override public void onTransitionEnd(Transition moving) { transitions--; }
      });
      return transition;
    }

    private static Transition style(int animation, boolean forward, boolean covered) {
      switch (animation) {
        case FADE: return new Fade();
        case SLIDE_FROM_RIGHT: return new Slide(covered ? Gravity.LEFT : Gravity.RIGHT);
        case SLIDE_FROM_LEFT: return new Slide(covered ? Gravity.RIGHT : Gravity.LEFT);
        case SLIDE_FROM_BOTTOM: return covered ? new Hold() : new Slide(Gravity.BOTTOM);
        case FADE_FROM_BOTTOM: return new MaterialSharedAxis(MaterialSharedAxis.Y, forward);
        // material's parent-child transition supports fragment predictive back
        default: return new MaterialSharedAxis(MaterialSharedAxis.Z, forward);
      }
    }

    private void show() {
      View content = stack.views.get(node);
      if (frame == null || content == null || content.getParent() == frame) return;
      if (content.getParent() != null) ((ViewGroup) content.getParent()).removeView(content);
      frame.removeAllViews();
      frame.addView(content);
    }
  }

  // the Stack's `animation` option, as native-stack.tsx numbers it
  private static final int NONE = 1, FADE = 2, SLIDE_FROM_RIGHT = 3, SLIDE_FROM_LEFT = 4,
      SLIDE_FROM_BOTTOM = 5, FADE_FROM_BOTTOM = 6;
  // added to the animation of a screen that shows the one beneath it
  private static final int SEE_THROUGH = 8;

  // screens on their way in or out
  static int transitions;

  private final int containerId = View.generateViewId();
  private final Events events;
  private final HashMap<Long, View> views = new HashMap<>();
  private final HashMap<Long, Screen> screens = new HashMap<>();
  // the screens the FragmentManager holds, bottom first
  private final ArrayList<Long> entries = new ArrayList<>();
  private ArrayList<Long> order = new ArrayList<>();
  private long[] animations = {};
  private ArrayList<Long> leaving = new ArrayList<>();
  private boolean active;
  private boolean syncing;
  private FragmentManager parent;
  private FragmentManager fragments;
  private Host host;
  // a gesture's pop is only reported as committed, once per fragment and before its entry is gone,
  // so the entries are read when the manager is done
  private final Runnable readPop = this::readPop;
  private final FragmentManager.OnBackStackChangedListener popped =
      new FragmentManager.OnBackStackChangedListener() {
        @Override public void onBackStackChanged() {}

        @Override public void onBackStackChangeCommitted(Fragment fragment, boolean pop) {
          if (!pop || syncing) return;
          removeCallbacks(readPop);
          post(readPop);
        }
      };

  PeachStack(Context context, Events events) {
    super(context);
    setId(View.generateViewId());
    this.events = events;
  }

  void configure(long[] nodes, long[] leaving, boolean active, long[] animations) {
    boolean changed = !Arrays.equals(this.animations, animations);
    this.animations = animations;
    order = list(nodes);
    this.leaving = list(leaving);
    this.active = active;
    if (changed && order.equals(entries)) arrange(0);
  }

  void place(long node, View view) {
    if (view instanceof PeachBottomSheet) {
      if (view.getParent() == this) return;
      if (view.getParent() != null) ((ViewGroup) view.getParent()).removeView(view);
      addView(view);
      return;
    }
    views.put(node, view);
    Screen screen = screens.get(node);
    if (screen != null) screen.show();
  }

  void forget(View view) { views.values().remove(view); }

  @Override protected void onAttachedToWindow() {
    super.onAttachedToWindow();
    sync();
  }

  void sync() {
    if (order.isEmpty() || syncing || !isAttachedToWindow()) return;
    // android refuses a host inside a screen it is taking away; attaching to the next screen syncs again
    if (host == null && !hostable()) return;
    // a saved manager refuses pops; the host syncs again when it resumes
    if (host != null && fragments.isStateSaved()) return;
    readPop();
    syncing = true;
    if (host == null) {
      parent = FragmentManager.findFragmentManager(this);
      host = new Host();
      host.stack = this;
      parent.beginTransaction().setReorderingAllowed(true).add(this, host, null)
          .commitNowAllowingStateLoss();
      fragments = host.getChildFragmentManager();
      fragments.addOnBackStackChangedListener(popped);
    }
    int kept = 0;
    while (kept < entries.size() && kept < order.size() && entries.get(kept).equals(order.get(kept)))
      kept++;
    boolean pops = entries.size() > kept;
    boolean pushes = order.size() > kept;
    if (pops || pushes) {
      boolean still = entries.isEmpty() || (pops && pushes);
      if (pops && entries.size() > 1)
        fragments.popBackStack(name(entries.get(Math.max(kept, 1))),
            FragmentManager.POP_BACK_STACK_INCLUSIVE);
      ArrayList<Long> dropped = drop(kept);
      if (still) {
        for (Screen screen : screens.values()) screen.transitions(NONE, screen);
      } else arrange(kept);
      for (int i = kept; i < order.size(); i++) {
        long node = order.get(i);
        entries.add(node);
        Screen screen = screen(node);
        FragmentTransaction push = fragments.beginTransaction().setReorderingAllowed(true);
        if (i > 0 && (animations[i] & SEE_THROUGH) != 0) push.add(containerId, screen);
        else push.replace(containerId, screen);
        push.setPrimaryNavigationFragment(screen);
        if (i > 0) push.addToBackStack(name(node));
        push.commitAllowingStateLoss();
      }
      fragments.executePendingTransactions();
      // a swap itself stands still, and its screens still go back the way they are meant to
      if (still) arrange(0);
      releaseHidden(dropped);
      events.restacked();
    }
    // only the stack on show takes the system back
    boolean primary = parent.getPrimaryNavigationFragment() == host;
    if (primary != active)
      parent.beginTransaction().setReorderingAllowed(true)
          .setPrimaryNavigationFragment(active ? host : null).commitNowAllowingStateLoss();
    syncing = false;
    for (long node : new ArrayList<>(leaving))
      if (!entries.contains(node) && !screens.containsKey(node)) release(node);
  }

  private boolean hostable() {
    for (ViewParent at = getParent(); at instanceof View; at = at.getParent()) {
      Object tag = ((View) at).getTag();
      if (tag instanceof Screen) return ((Screen) tag).isAdded();
    }
    return true;
  }

  private void arrange(int from) {
    for (int i = from; i < order.size(); i++)
      screen(order.get(i)).transitions((int) animations[i] & ~SEE_THROUGH, i > 0 ? screen(order.get(i - 1)) : null);
  }

  private void resumed() {
    sync();
    events.restacked();
  }

  void remove() {
    order.clear();
    if (host == null) return;
    fragments.removeOnBackStackChangedListener(popped);
    if (!parent.isDestroyed())
      parent.beginTransaction().remove(host).commitAllowingStateLoss();
    host = null;
  }

  private void readPop() {
    if (host == null || syncing) return;
    int depth = fragments.getBackStackEntryCount() + 1;
    if (depth >= entries.size()) return;
    // a page that moved on meanwhile keeps its newer order, and the next sync brings android to it
    boolean current = order.equals(entries);
    ArrayList<Long> before = new ArrayList<>(entries);
    releaseHidden(drop(depth));
    if (current) order = new ArrayList<>(entries);
    for (int i = before.size() - 1; i >= depth; i--) events.popped(before.get(i), before.get(i - 1));
    events.restacked();
  }

  private ArrayList<Long> drop(int kept) {
    ArrayList<Long> dropped = new ArrayList<>(entries.subList(kept, entries.size()));
    entries.subList(kept, entries.size()).clear();
    return dropped;
  }

  // a covered screen has no view left to destroy; one on show goes when its transition ends
  private void releaseHidden(ArrayList<Long> dropped) {
    for (long node : dropped) {
      Screen screen = screens.get(node);
      if (screen != null && screen.frame == null && !entries.contains(node)) release(node);
    }
  }

  private void release(long node) {
    screens.remove(node);
    if (leaving.remove((Long) node)) events.retired(node);
  }

  private Screen screen(long node) {
    Screen screen = screens.get(node);
    if (screen != null) return screen;
    screen = new Screen();
    screen.stack = this;
    screen.node = node;
    screens.put(node, screen);
    return screen;
  }

  private static ArrayList<Long> list(long[] nodes) {
    ArrayList<Long> list = new ArrayList<>();
    for (long node : nodes) list.add(node);
    return list;
  }

  private static String name(long node) { return Long.toString(node); }
}
