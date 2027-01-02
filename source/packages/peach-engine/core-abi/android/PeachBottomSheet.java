package dev.peach.core;

import android.content.Context;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import androidx.activity.OnBackPressedCallback;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsCompat;

import com.google.android.material.bottomsheet.BottomSheetBehavior;
import com.google.android.material.bottomsheet.BottomSheetDialog;
import com.google.android.material.bottomsheet.BottomSheetDragHandleView;
import dev.onejs.onenative.OneNativeBackdropGroup;

import java.util.TreeSet;
import java.util.function.BiConsumer;

final class PeachBottomSheet extends FrameLayout {
  private final PeachActivity activity;
  private final BiConsumer<String, String> emit;
  private final long inputRoot;
  private BottomSheetDialog dialog;
  private final OnBackPressedCallback guardedBack = new OnBackPressedCallback(false) {
    @Override public void handleOnBackPressed() {
      activity.getOnBackPressedDispatcher().onBackPressed();
    }
  };
  private boolean requestedOpen;
  private int revision;
  private int handleHeight;
  private int previousWidth;
  private int previousHeight;

  final OneNativeBackdropGroup content;

  PeachBottomSheet(PeachActivity activity, Context context, long inputRoot, BiConsumer<String, String> emit) {
    super(context);
    content = new OneNativeBackdropGroup(context);
    this.activity = activity;
    this.emit = emit;
    this.inputRoot = inputRoot;
    content.addOnLayoutChangeListener((view, left, top, right, bottom,
        oldLeft, oldTop, oldRight, oldBottom) -> reportLayout());
  }

  static final class Props {
    final boolean open, modal, dragIndicator, guarded;
    final int revision;
    final double fraction, contentHeight, initialDetent;
    final double[] detents;

    Props(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      open = record.flag();
      revision = (int) record.number();
      modal = record.flag();
      fraction = record.number();
      guarded = record.flag();
      if (record.flag()) {
        dragIndicator = record.flag();
        contentHeight = record.number();
        initialDetent = record.number();
        detents = new double[record.count()];
        for (int index = 0; index < detents.length; index++) detents[index] = record.number();
      } else {
        dragIndicator = false;
        contentHeight = initialDetent = Double.NaN;
        detents = null;
      }
    }
  }

  void apply(Props props) {
    if (!props.open) {
      requestedOpen = false;
      close();
      return;
    }
    int nextRevision = props.revision;
    if (requestedOpen && revision == nextRevision) {
      if (dialog != null) guard(props.guarded);
      if (dialog != null && props.detents != null) configureDetents(props, false);
      return;
    }
    if (dialog != null) close();
    revision = nextRevision;
    requestedOpen = true;
    Context themed = PeachTabs.materialContext(getContext());
    BottomSheetDialog next = new BottomSheetDialog(themed) {
      private boolean contentTouch;
      private final int[] origin = new int[2];
      private final int[] anchor = new int[2];

      @Override public boolean dispatchTouchEvent(MotionEvent event) {
        content.getLocationInWindow(origin);
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
          float x = event.getX() - origin[0];
          float y = event.getY() - origin[1];
          contentTouch = x >= 0 && x < content.getWidth() && y >= 0 && y < content.getHeight();
        }
        if (!contentTouch) return super.dispatchTouchEvent(event);
        // the core still lays out content relative to the activity's sheet anchor.
        PeachBottomSheet.this.getLocationInWindow(anchor);
        MotionEvent coreEvent = MotionEvent.obtain(event);
        coreEvent.offsetLocation(anchor[0] - origin[0], anchor[1] - origin[1]);
        try {
          return activity.dispatchCoreTouch(coreEvent, inputRoot, () -> super.dispatchTouchEvent(event));
        } finally {
          coreEvent.recycle();
        }
      }
    };
    dialog = next;
    boolean uiSheet = props.detents != null;
    if (uiSheet && props.dragIndicator) {
      LinearLayout column = new LinearLayout(themed);
      column.setOrientation(LinearLayout.VERTICAL);
      BottomSheetDragHandleView handle = new BottomSheetDragHandleView(themed);
      column.addView(handle, ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
      handle.measure(MeasureSpec.UNSPECIFIED, MeasureSpec.UNSPECIFIED);
      handleHeight = handle.getMeasuredHeight();
      column.addView(content, ViewGroup.LayoutParams.MATCH_PARENT, 0);
      next.setContentView(column);
    } else {
      next.setContentView(content, new ViewGroup.LayoutParams(
          ViewGroup.LayoutParams.MATCH_PARENT, 0));
    }
    // material pads the sheet above the system bar. the page pads for it itself, as on ios and
    // the web, so its content reaches down over that padding
    View body = content.getParent() instanceof LinearLayout ? (View) content.getParent() : content;
    ((ViewGroup.MarginLayoutParams) body.getLayoutParams()).bottomMargin = -bottomInset();
    ((ViewGroup) body.getParent()).setClipToPadding(false);
    if (uiSheet) configureDetents(props, true);
    else {
      int available = activity.getWindow().getDecorView().getHeight();
      resizeContent(Math.min(available,
          (int) Math.round(available * props.fraction) + bottomInset()));
      next.getBehavior().setState(BottomSheetBehavior.STATE_EXPANDED);
    }
    if (!props.modal)
      next.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
    next.setDismissWithAnimation(true);
    next.getOnBackPressedDispatcher().addCallback(next, guardedBack);
    guard(props.guarded);
    next.setOnDismissListener(ignored -> {
      if (dialog != next) return;
      dialog = null;
      detachContent();
      emit.accept("dismiss", "{}");
    });
    next.show();
    if (uiSheet) emit.accept("shown", "{}");
  }

  private void guard(boolean guarded) {
    dialog.setCancelable(!guarded);
    guardedBack.setEnabled(guarded);
  }

  private int bottomInset() {
    return ViewCompat.getRootWindowInsets(activity.getWindow().getDecorView())
        .getInsets(WindowInsetsCompat.Type.systemBars()).bottom;
  }

  private void configureDetents(Props props, boolean initial) {
    BottomSheetBehavior<FrameLayout> behavior = dialog.getBehavior();
    int available = Math.max(1, activity.getWindow().getDecorView().getHeight());
    float density = getResources().getDisplayMetrics().density;
    int inset = bottomInset();
    TreeSet<Integer> heights = new TreeSet<>();
    for (double point : props.detents)
      if (Double.isFinite(point) && point > 0) heights.add(pixels(point, available, density));
    if (heights.isEmpty()) {
      double contentHeight = props.contentHeight;
      int fitted = contentHeight > 0 ? (int) Math.ceil(contentHeight * density) + handleHeight - inset
          : (int) Math.round(available * 0.5);
      heights.add(Math.max(1, Math.min(available, fitted)));
    }
    int lower = heights.first();
    int upper = heights.last();
    double initialPoint = props.initialDetent;
    int requested = initialPoint > 0 ? pixels(initialPoint, available, density) : upper;
    Integer middle = heights.higher(lower);
    if (requested > lower && requested < upper && heights.contains(requested)) middle = requested;
    boolean half = middle != null && middle < upper;
    resizeContent(Math.max(1, (half ? upper : Math.min(available, upper + inset)) - handleHeight));
    behavior.setFitToContents(!half);
    behavior.setSkipCollapsed(lower == upper);
    behavior.setPeekHeight(lower);
    if (half) {
      behavior.setHalfExpandedRatio((float) middle / available);
      behavior.setExpandedOffset(available - upper);
    }
    if (initial) {
      int state = requested == lower && lower != upper
          ? BottomSheetBehavior.STATE_COLLAPSED
          : half && requested == middle ? BottomSheetBehavior.STATE_HALF_EXPANDED
          : BottomSheetBehavior.STATE_EXPANDED;
      behavior.setState(state);
    }
  }

  private static int pixels(double point, int available, float density) {
    return Math.max(1, Math.min(available, (int) Math.round(point * (point <= 1 ? available : density))));
  }

  private void resizeContent(int height) {
    ViewGroup.LayoutParams frame = content.getLayoutParams();
    if (frame.height == height) return;
    frame.height = height;
    content.setLayoutParams(frame);
  }

  private void reportLayout() {
    int width = content.getWidth();
    int height = content.getHeight();
    if (dialog == null || (width == previousWidth && height == previousHeight)) return;
    previousWidth = width;
    previousHeight = height;
    float scale = getResources().getDisplayMetrics().density;
    emit.accept("layout", "{\"width\":" + width / scale + ",\"height\":" + height / scale + "}");
  }

  private void detachContent() {
    if (content.getParent() instanceof ViewGroup)
      ((ViewGroup) content.getParent()).removeView(content);
    handleHeight = 0;
    previousWidth = 0;
    previousHeight = 0;
  }

  void close() {
    if (dialog == null) return;
    BottomSheetDialog current = dialog;
    dialog = null;
    current.setDismissWithAnimation(false);
    current.dismiss();
    detachContent();
  }
}
