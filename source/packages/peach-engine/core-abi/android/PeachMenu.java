package dev.peach.core;

import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.Drawable;
import android.os.SystemClock;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.util.SparseArray;
import android.view.GestureDetector;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.SubMenu;
import android.view.TouchDelegate;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.PopupMenu;


import java.util.HashMap;
import java.util.function.BiConsumer;
import java.util.function.Consumer;

final class PeachMenu {
  static final class Selection {
    final String type;
    final String id;
    final boolean value;
    final int index;

    Selection(String type, String id, boolean value, int index) {
      this.type = type;
      this.id = id;
      this.value = value;
      this.index = index;
    }
  }

  private static final class Entry {
    final String type, id, title, parent, image, state;
    final boolean hidden, disabled, destructive;
    final Integer titleColor, imageColor;
    final boolean[] values;

    Entry(PeachContainerRecord record) {
      type = record.string("");
      id = record.string("");
      title = record.string("");
      parent = record.string("");
      hidden = record.flag();
      disabled = record.flag();
      destructive = record.flag();
      titleColor = record.color();
      image = record.string("");
      imageColor = record.color();
      state = record.string("");
      values = new boolean[record.count()];
      for (int index = 0; index < values.length; index++) values[index] = record.flag();
    }
  }

  private PopupMenu active;

  String show(View anchor, byte[] bytes, int gravity, Consumer<Selection> finished) {
    if (anchor == null || !anchor.isShown() || !anchor.isAttachedToWindow())
      return "Menu trigger has no foreground native view";
    PopupMenu popup = new PopupMenu(anchor.getContext(), anchor);
    popup.setGravity(gravity);
    try {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      int count = record.count();
      HashMap<String, Menu> containers = new HashMap<>();
      SparseArray<Selection> selections = new SparseArray<>();
      Menu menu = popup.getMenu();
      int nextId = 1;
      for (int index = 0; index < count; index++) {
        Entry item = new Entry(record);
        if (item.hidden) continue;
        Menu parent = containers.getOrDefault(item.parent, menu);
        boolean enabled = !item.disabled;
        switch (item.type) {
          case "submenu":
          case "section":
            SubMenu submenu = parent.addSubMenu(Menu.NONE, nextId++, Menu.NONE, item.title);
            submenu.getItem().setEnabled(enabled);
              style(anchor, submenu.getItem(), item);
            containers.put(item.id, submenu);
            break;
          case "controlGroup":
            containers.put(item.id, parent);
            break;
          case "action":
            int actionId = nextId++;
              MenuItem action = parent.add(Menu.NONE, actionId, Menu.NONE, item.title).setEnabled(enabled);
              style(anchor, action, item);
            selections.put(actionId, new Selection(item.type, item.id, false, 0));
            break;
          case "toggle":
            for (int sourceIndex = 0; sourceIndex < item.values.length; sourceIndex++) {
              int toggleId = nextId++;
              String label = item.values.length == 1 ? item.title : item.title + " " + (sourceIndex + 1);
              boolean checked = item.values[sourceIndex];
              MenuItem toggle = parent.add(Menu.NONE, toggleId, Menu.NONE, label);
              toggle.setEnabled(enabled).setCheckable(true).setChecked(checked);
              selections.put(toggleId, new Selection(item.type, item.id, !checked, sourceIndex));
            }
            break;
        }
      }
      Selection[] selected = {null};
      popup.setOnMenuItemClickListener(item -> {
        selected[0] = selections.get(item.getItemId());
        return selected[0] != null;
      });
      popup.setOnDismissListener(ignored -> {
        if (active == popup) active = null;
        finished.accept(selected[0]);
      });
      close();
      popup.show();
      active = popup;
      return null;
    } catch (IllegalArgumentException | WindowManager.BadTokenException error) {
      return "Menu could not open: " + error.getMessage();
    }
  }

  void close() {
    if (active != null) active.dismiss();
  }

  static final class ContextPress {
    private final GestureDetector detector;
    private View anchor;
    private Consumer<MotionEvent> open;

    ContextPress(Context context) {
      detector = new GestureDetector(context, new GestureDetector.SimpleOnGestureListener() {
        @Override public boolean onDown(MotionEvent event) { return true; }

        @Override public void onLongPress(MotionEvent event) {
          if (anchor == null || !anchor.isShown() || !anchor.isAttachedToWindow()) return;
          open.accept(event);
        }
      });
    }

    void begin(View view, Consumer<MotionEvent> action, MotionEvent event) {
      anchor = view;
      open = action;
      touch(event);
    }

    void touch(MotionEvent event) {
      if (anchor == null) return;
      detector.onTouchEvent(event);
      int action = event.getActionMasked();
      if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
        anchor = null;
        open = null;
      }
    }

    void cancel() {
      if (anchor == null) return;
      long now = SystemClock.uptimeMillis();
      MotionEvent event = MotionEvent.obtain(now, now, MotionEvent.ACTION_CANCEL, 0, 0, 0);
      touch(event);
      event.recycle();
    }
  }

  private static void style(View anchor, MenuItem item, Entry attributes) {
    if (attributes.destructive || attributes.titleColor != null) {
      int color = attributes.destructive ? Color.RED : attributes.titleColor;
      SpannableString title = new SpannableString(item.getTitle());
      title.setSpan(new ForegroundColorSpan(color), 0, title.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
      item.setTitle(title);
    }
    String image = attributes.image;
    if (!image.isEmpty()) {
      int resource = anchor.getResources().getIdentifier(image, "drawable", anchor.getContext().getPackageName());
      if (resource == 0) resource = anchor.getResources().getIdentifier(image, "drawable", "android");
      if (resource != 0) {
        Drawable icon = anchor.getResources().getDrawable(resource, anchor.getContext().getTheme()).mutate();
        if (attributes.imageColor != null) icon.setTint(attributes.imageColor);
        item.setIcon(icon);
      }
    }
    String state = attributes.state;
    if (state.equals("on") || state.equals("off")) item.setCheckable(true).setChecked(state.equals("on"));
  }

  static final class Trigger extends FrameLayout {
    private final GestureDetector detector;
    private final BiConsumer<View, MotionEvent> takeTouch;
    private int activation;
    private boolean ownsGesture;

    Trigger(Context context, BiConsumer<View, MotionEvent> takeTouch, Runnable open) {
      super(context);
      this.takeTouch = takeTouch;
      detector = new GestureDetector(context, new GestureDetector.SimpleOnGestureListener() {
        @Override public boolean onDown(MotionEvent event) { return true; }

        @Override public void onLongPress(MotionEvent event) {
          if (!isLongClickable() || !isAttachedToWindow()) return;
          ownsGesture = true;
          takeTouch.accept(Trigger.this, event);
          open.run();
        }
      });
      setOnLongClickListener(view -> {
        if (!isLongClickable()) return false;
        open.run();
        return true;
      });
      setOnClickListener(view -> open.run());
      setLongClickable(false);
      setClickable(false);
    }

    void configure(int activation) {
      if (this.activation == activation) return;
      cancelGesture();
      this.activation = activation;
      setLongClickable(activation == 1 || activation == 3);
      setClickable(activation == 2);
    }

    private void cancelGesture() {
      long now = SystemClock.uptimeMillis();
      MotionEvent cancel = MotionEvent.obtain(now, now, MotionEvent.ACTION_CANCEL, 0, 0, 0);
      detector.onTouchEvent(cancel);
      cancel.recycle();
      ownsGesture = false;
    }

    @Override protected void onDetachedFromWindow() {
      cancelGesture();
      super.onDetachedFromWindow();
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
      if (activation >= 2 && event.getActionMasked() == MotionEvent.ACTION_DOWN)
        takeTouch.accept(this, event);
      if (isLongClickable()) detector.onTouchEvent(event);
      boolean handled = super.dispatchTouchEvent(event);
      int action = event.getActionMasked();
      if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) ownsGesture = false;
      return handled;
    }

    @Override public boolean onInterceptTouchEvent(MotionEvent event) {
      return activation >= 2 || ownsGesture || super.onInterceptTouchEvent(event);
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
      return activation == 2 ? super.onTouchEvent(event) : thumbTakes(event) || isLongClickable();
    }

    // super would time a long press of its own. a menu that opens takes the finger off a slider's thumb as off a child
    private boolean thumbTakes(MotionEvent event) {
      TouchDelegate thumb = getTouchDelegate();
      if (thumb == null || activation == 3) return false;
      int action = event.getAction();
      if (ownsGesture) event.setAction(MotionEvent.ACTION_CANCEL);
      boolean taken = thumb.onTouchEvent(event);
      event.setAction(action);
      return taken;
    }
  }
}
