package dev.peach.core;

import android.content.Context;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;

import androidx.recyclerview.widget.DiffUtil;
import androidx.recyclerview.widget.RecyclerView;
import androidx.viewpager2.widget.ViewPager2;
import dev.onejs.onenative.OneNativeBackdropGroup;


import java.util.ArrayList;
import java.util.function.BiConsumer;

final class PeachPager extends FrameLayout {
  private static final class PageHolder extends RecyclerView.ViewHolder {
    final OneNativeBackdropGroup frame;

    PageHolder(ViewGroup parent) {
      super(new OneNativeBackdropGroup(parent.getContext()));
      frame = (OneNativeBackdropGroup) itemView;
      frame.setLayoutParams(new ViewGroup.LayoutParams(
          LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
    }
  }

  private final class Pages extends RecyclerView.Adapter<PageHolder> {
    @Override public int getItemCount() { return pages.size(); }

    @Override public PageHolder onCreateViewHolder(ViewGroup parent, int type) {
      return new PageHolder(parent);
    }

    @Override public void onBindViewHolder(PageHolder holder, int position) {
      View page = pages.get(position);
      if (page.getParent() == holder.frame) return;
      holder.frame.removeAllViews();
      if (page.getParent() instanceof ViewGroup) ((ViewGroup) page.getParent()).removeView(page);
      holder.frame.addView(page);
    }

    @Override public void onViewRecycled(PageHolder holder) {
      holder.frame.removeAllViews();
    }
  }

  private final ViewPager2 pager;
  private final Pages adapter = new Pages();
  private final BiConsumer<String, String> events;
  private final PeachActivity activity;
  private final long node;
  private final ArrayList<View> pages = new ArrayList<>();
  private final ArrayList<View> nextPages = new ArrayList<>();
  private final int touchSlop;
  private int initialPage;
  private int selected = -1;
  private boolean initialized;
  private boolean scrollEnabled = true;
  private boolean userInputEnabled = true;
  private boolean gestureBlocked;
  private boolean dismissKeyboard;
  private boolean followed;
  private float margin;
  private float initialX;
  private float initialY;

  PeachPager(PeachActivity activity, Context context, long node, Runnable takeNativeTouch,
      BiConsumer<String, String> events) {
    super(context);
    this.activity = activity;
    this.node = node;
    this.events = events;
    touchSlop = ViewConfiguration.get(activity).getScaledTouchSlop();
    pager = new ViewPager2(context);
    pager.setSaveEnabled(false);
    pager.setAdapter(adapter);
    addView(pager, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
    pager.setPageTransformer((page, position) -> {
      boolean horizontal = pager.getOrientation() == ViewPager2.ORIENTATION_HORIZONTAL;
      float offset = margin * position;
      page.setTranslationX(horizontal ? offset
          * (pager.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL ? -1 : 1) : 0);
      page.setTranslationY(horizontal ? 0 : offset);
    });
    pager.registerOnPageChangeCallback(new ViewPager2.OnPageChangeCallback() {
      @Override public void onPageScrolled(int position, float offset, int pixels) {
        if (!pages.isEmpty()) scroll(position, offset);
      }

      @Override public void onPageSelected(int position) { select(position); }

      @Override public void onPageScrollStateChanged(int state) {
        String name;
        if (state == ViewPager2.SCROLL_STATE_DRAGGING) {
          takeNativeTouch.run();
          if (dismissKeyboard) {
            InputMethodManager keyboard = activity.getSystemService(InputMethodManager.class);
            keyboard.hideSoftInputFromWindow(getWindowToken(), 0);
          }
          name = "dragging";
        } else if (state == ViewPager2.SCROLL_STATE_SETTLING) {
          name = "settling";
          // its draw puts one's frame behind android's step
          if (followed) invalidate();
        } else {
          if (!pages.isEmpty()) scroll(pager.getCurrentItem(), 0);
          name = "idle";
        }
        events.accept("onPageScrollStateChanged", "{\"pageScrollState\":\"" + name + "\"}");
      }
    });
  }

  // pager_record.h
  static final class Props {
    final int initialPage, offscreenPageLimit, overScrollMode;
    final boolean scrollEnabled, vertical, rtl, overdrag, dismissKeyboardOnDrag, followed;
    final double pageMargin;

    Props(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      initialPage = (int) record.number();
      scrollEnabled = record.flag();
      vertical = record.flag();
      rtl = record.flag();
      pageMargin = record.number();
      overdrag = record.flag();
      double limit = record.number();
      offscreenPageLimit = Double.isNaN(limit) ? ViewPager2.OFFSCREEN_PAGE_LIMIT_DEFAULT : (int) limit;
      overScrollMode = (int) record.number();
      dismissKeyboardOnDrag = record.flag();
      followed = record.flag();
    }
  }

  void configure(Props props) {
    if (!initialized) initialPage = props.initialPage;
    boolean enabled = props.scrollEnabled;
    if (enabled != scrollEnabled) {
      scrollEnabled = enabled;
      setScrollEnabled(enabled);
    }
    int orientation = props.vertical ? ViewPager2.ORIENTATION_VERTICAL : ViewPager2.ORIENTATION_HORIZONTAL;
    if (orientation != pager.getOrientation()) pager.setOrientation(orientation);
    int direction = props.rtl ? View.LAYOUT_DIRECTION_RTL : View.LAYOUT_DIRECTION_LTR;
    if (direction != pager.getLayoutDirection()) pager.setLayoutDirection(direction);
    int limit = props.offscreenPageLimit;
    if (limit != pager.getOffscreenPageLimit()) pager.setOffscreenPageLimit(limit);
    int overScroll = props.overScrollMode == 1 ? View.OVER_SCROLL_ALWAYS
        : props.overScrollMode == 2 ? View.OVER_SCROLL_NEVER : View.OVER_SCROLL_IF_CONTENT_SCROLLS;
    pager.getChildAt(0).setOverScrollMode(overScroll);
    margin = (float) props.pageMargin * getResources().getDisplayMetrics().density;
    pager.requestTransform();
    dismissKeyboard = props.dismissKeyboardOnDrag;
    if (props.followed != followed) {
      followed = props.followed;
      // one may settle just now
      invalidate();
    }
  }

  void placePage(View page) { nextPages.add(page); }

  double[] pageOffset(View page) {
    if (!page.isAttachedToWindow() || page.getWidth() == 0 || page.getHeight() == 0) return null;
    ViewParent parent = page.getParent();
    View list = pager.getChildAt(0);
    if (!(parent instanceof View) || parent.getParent() != list) return null;
    View holder = (View) parent;
    return new double[] {
        holder.getX() + list.getX() + pager.getX() - list.getScrollX() - pager.getScrollX(),
        holder.getY() + list.getY() + pager.getY() - list.getScrollY() - pager.getScrollY(),
    };
  }

  void finishPages() {
    if (pages.equals(nextPages)) {
      nextPages.clear();
      return;
    }
    int target = initialized ? pager.getCurrentItem() : initialPage;
    DiffUtil.DiffResult change = DiffUtil.calculateDiff(new DiffUtil.Callback() {
      @Override public int getOldListSize() { return pages.size(); }
      @Override public int getNewListSize() { return nextPages.size(); }
      @Override public boolean areItemsTheSame(int oldIndex, int newIndex) {
        return pages.get(oldIndex) == nextPages.get(newIndex);
      }
      @Override public boolean areContentsTheSame(int oldIndex, int newIndex) { return true; }
    });
    pages.clear();
    pages.addAll(nextPages);
    nextPages.clear();
    change.dispatchUpdatesTo(adapter);
    if (pages.isEmpty()) {
      selected = -1;
      return;
    }
    initialized = true;
    pager.setCurrentItem(Math.min(target, pages.size() - 1), false);
    select(pager.getCurrentItem());
  }

  void setPage(int index, boolean animated) {
    if (!initialized) {
      initialPage = index;
      return;
    }
    if (index < 0 || index >= pages.size()) return;
    pager.setCurrentItem(index, animated);
    if (!animated) scroll(index, 0);
  }

  void setScrollEnabled(boolean enabled) {
    userInputEnabled = enabled;
    updateUserInput();
  }

  private void updateUserInput() {
    boolean enabled = userInputEnabled && !gestureBlocked;
    if (pager.isUserInputEnabled() != enabled) pager.setUserInputEnabled(enabled);
  }

  @Override public boolean dispatchTouchEvent(MotionEvent event) {
    int action = event.getActionMasked();
    if (action == MotionEvent.ACTION_MOVE && userInputEnabled) {
      // the core receives each sample after the native views dispatch it.
      boolean horizontal = pager.getOrientation() == ViewPager2.ORIENTATION_HORIZONTAL;
      gestureBlocked = !activity.allowsNativeScrollPan(node, pager, horizontal)
          || activity.nativeGestureBlocked(node);
      updateUserInput();
    }
    boolean handled = super.dispatchTouchEvent(event);
    if (gestureBlocked && (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL)) {
      gestureBlocked = false;
      updateUserInput();
    }
    return handled;
  }

  private void select(int position) {
    if (position == selected || position >= pages.size()) return;
    selected = position;
    events.accept("onPageSelected", "{\"position\":" + position + "}");
  }

  private void scroll(int position, float offset) {
    events.accept("onPageScroll", "{\"position\":" + position + ",\"offset\":" + offset + "}");
    if (followed) activity.containerMoved();
  }

  @Override public void computeScroll() {
    if (followed && pager.getScrollState() == ViewPager2.SCROLL_STATE_SETTLING) activity.glideGoesOn(this);
  }

  @Override public boolean onInterceptTouchEvent(MotionEvent event) {
    ViewParent ancestor = getParent();
    while (ancestor != null && !(ancestor instanceof ViewPager2)) ancestor = ancestor.getParent();
    if (ancestor != null) {
      ViewPager2 outer = (ViewPager2) ancestor;
      if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
        initialX = event.getX();
        initialY = event.getY();
        getParent().requestDisallowInterceptTouchEvent(true);
      } else if (event.getActionMasked() == MotionEvent.ACTION_MOVE) {
        boolean horizontal = outer.getOrientation() == ViewPager2.ORIENTATION_HORIZONTAL;
        float dx = event.getX() - initialX;
        float dy = event.getY() - initialY;
        float along = horizontal ? dx : dy;
        float across = horizontal ? dy : dx;
        int direction = -(int) Math.signum(along);
        if (Math.abs(along) / 2 > touchSlop || Math.abs(across) > touchSlop) {
          boolean canScroll = pager.isUserInputEnabled()
              && (horizontal ? pager.canScrollHorizontally(direction) : pager.canScrollVertically(direction));
          getParent().requestDisallowInterceptTouchEvent(Math.abs(along) / 2 >= Math.abs(across) && canScroll);
        }
      }
    }
    return super.onInterceptTouchEvent(event);
  }
}
