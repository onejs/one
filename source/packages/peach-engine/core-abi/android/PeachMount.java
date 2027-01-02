package dev.peach.core;

import android.content.Context;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SurfaceTexture;
import android.graphics.Typeface;
import android.graphics.fonts.Font;
import android.graphics.fonts.FontFamily;
import android.graphics.drawable.Animatable;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.os.Build;
import android.util.DisplayMetrics;
import android.util.LongSparseArray;
import android.util.TypedValue;
import android.text.Layout;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.TextureView;
import android.view.View;
import android.view.inputmethod.InputMethodManager;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.animation.DecelerateInterpolator;
import android.widget.CompoundButton;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.OverScroller;
import android.widget.ScrollView;
import android.widget.TextView;

import androidx.appcompat.widget.TooltipCompat;
import androidx.collection.MutableLongList;
import androidx.collection.MutableLongObjectMap;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat.AccessibilityActionCompat;
import com.google.android.material.button.MaterialButton;
import dev.onejs.onenative.OneNativeBackdrop;
import dev.onejs.onenative.OneNativeBackdropGroup;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;
import java.util.function.IntFunction;
import java.util.function.LongPredicate;
import java.util.function.LongSupplier;

import kotlin.Unit;

public final class PeachMount {
  // a filter leaves the theme's stateful tint in place when the page clears its color
  static void tint(Drawable drawable, Integer color) {
    if (drawable == null) return;
    if (color == null) drawable.clearColorFilter();
    else drawable.mutate().setColorFilter(color, PorterDuff.Mode.SRC_IN);
  }

  private static final int TEXT = 1;
  private static final int IMAGE = 2;
  private static final int SCROLL = 3;
  private static final int VECTOR = 5;
  private static final int SCROLL_NO_BOUNCE = 2;
  private static final int SCROLL_PAGING = 4;
  private static final int SCROLL_NO_SNAP_TO_START = 16;
  private static final int SCROLL_NO_SNAP_TO_END = 32;
  private static final int SCROLL_DISABLE_INTERVAL_MOMENTUM = 64;
  private static final int SCROLL_DISABLED = 128;
  private static final int SCROLL_NESTED = 256;
  private static final int CSS_SCROLL_BOTH = 2;
  private static final int CSS_SCROLL_NO_BARS = 4;
  private static final int CSS_SCROLL_NO_BOUNCE_X = 8;
  private static final int CSS_SCROLL_NO_BOUNCE_Y = 16;
  private static final int CSS_SCROLL_CONTAINED_X = 32;
  private static final int CSS_SCROLL_CONTAINED_Y = 64;
  private static final int SCROLL_TO_END = 1;
  private static final int FLASH_SCROLL_INDICATORS = 2;
  private static final int SEEK_SCROLL_END = 3;
  // peach_mount_interface_style
  private static final int INTERFACE_INHERIT = 0;
  private static final int INTERFACE_DARK = 2;

  private interface ScrollIndicators extends PeachBackground.Content {
    void flash();
    default boolean contained() { return false; }
    default void stopCoast() {}
  }

  private interface PlainScroll extends ScrollIndicators {
    PlainScrollDrag motion();
  }

  interface NativeScrollView extends ScrollIndicators {
    void setScrollEnabled(boolean enabled);
    void setPagingEnabled(boolean enabled);
    void setDecelerationRate(float rate);
    void setSnapInterval(int pixels);
    void setSnapOffsets(List<Integer> offsets);
    void setSnapToStart(boolean enabled);
    void setSnapToEnd(boolean enabled);
    void setDisableIntervalMomentum(boolean disabled);
    void scrollToPreservingMomentum(int x, int y);
    void reactSmoothScrollTo(int x, int y);
    void stopScrollAnimation();
  }

  private static final class ScrollOptions {
    final int flags;
    final float decelerationRate;
    final double snapInterval;
    final double[] snapOffsets;

    ScrollOptions(int flags, double decelerationRate, double snapInterval, double[] snapOffsets) {
      this.flags = flags;
      this.decelerationRate = (float) decelerationRate;
      this.snapInterval = snapInterval;
      this.snapOffsets = snapOffsets;
    }
  }

  private static final class ScrollCommand {
    final long handle;
    final int command;
    final double x;
    final double y;
    final boolean animated;

    ScrollCommand(long handle, int command, double x, double y, boolean animated) {
      this.handle = handle;
      this.command = command;
      this.x = x;
      this.y = y;
      this.animated = animated;
    }
  }

  interface ScrollListener {
    void moved(long node, int x, int y);
  }

  private static final class StackScreens {
    final long[] screens;
    final long[] leaving;
    final boolean active;
    final long[] animations;

    StackScreens(long[] screens, long[] leaving, boolean active, long[] animations) {
      this.animations = animations;
      this.screens = screens;
      this.leaving = leaving;
      this.active = active;
    }
  }

  private static final class PictureView extends ImageView implements PeachBackground.Content {
    private boolean repeat;
    private Paint tilePaint;
    private Matrix tileMatrix;
    private final RectF clip = new RectF();
    private PeachBackground rounded;
    private float placeX, placeY, placeWidth, placeHeight;

    PictureView(Context context) {
      super(context);
      setScaleType(ScaleType.MATRIX);
    }

    // the box whose corners the image takes where the view can't clip to them
    void round(PeachBackground value) {
      if (rounded == value) return;
      rounded = value;
      invalidate();
    }

    void setRepeat(boolean value) {
      if (repeat == value) return;
      repeat = value;
      if (!repeat && tilePaint != null) tilePaint.setShader(null);
      invalidate();
    }

    @Override public void setImageDrawable(Drawable drawable) {
      if (getDrawable() != drawable && tilePaint != null) tilePaint.setShader(null);
      super.setImageDrawable(drawable);
      fit();
    }

    void place(float[] rects, float density, int width, int height) {
      placeX = rects[0] * density;
      placeY = rects[1] * density;
      placeWidth = rects[2] * density;
      placeHeight = rects[3] * density;
      float left = rects[4] * density, top = rects[5] * density;
      float right = width - rects[6] * density, bottom = height - rects[7] * density;
      if (clip.left != left || clip.top != top || clip.right != right || clip.bottom != bottom) {
        clip.set(left, top, right, bottom);
        invalidate();
      }
      fit();
    }

    private void fit() {
      Drawable drawable = getDrawable();
      if (drawable == null) return;
      Matrix matrix = new Matrix();
      matrix.setScale(placeWidth / drawable.getIntrinsicWidth(), placeHeight / drawable.getIntrinsicHeight());
      matrix.postTranslate(placeX, placeY);
      setImageMatrix(matrix);
    }

    @Override public void draw(Canvas canvas) {
      PeachBackground.drawView(this, canvas);
    }
    @Override public void drawContent(Canvas canvas) { super.draw(canvas); }

    @Override protected void onDraw(Canvas canvas) {
      int saved = canvas.save();
      if (rounded != null) canvas.clipPath(rounded.shape());
      drawPicture(canvas);
      canvas.restoreToCount(saved);
    }

    private void drawPicture(Canvas canvas) {
      Drawable drawable = getDrawable();
      if (!repeat || !(drawable instanceof BitmapDrawable)) {
        canvas.clipRect(clip);
        super.onDraw(canvas);
        return;
      }
      BitmapDrawable picture = (BitmapDrawable) drawable;
      if (tilePaint == null) {
        tilePaint = new Paint();
        tileMatrix = new Matrix();
      }
      Bitmap bitmap = picture.getBitmap();
      if (tilePaint.getShader() == null)
        tilePaint.setShader(new BitmapShader(bitmap, Shader.TileMode.REPEAT, Shader.TileMode.REPEAT));
      tilePaint.setFilterBitmap(picture.isFilterBitmap());
      tileMatrix.set(getImageMatrix());
      tileMatrix.preScale((float) picture.getIntrinsicWidth() / bitmap.getWidth(),
                          (float) picture.getIntrinsicHeight() / bitmap.getHeight());
      tilePaint.getShader().setLocalMatrix(tileMatrix);
      canvas.drawRect(clip, tilePaint);
    }
  }

  private static final class Box extends OneNativeBackdropGroup implements PeachBackground.Content {
    final PeachContentClip clip = new PeachContentClip(this);

    Box(Context context) { super(context); }

    @Override public void draw(Canvas canvas) {
      PeachBackground.drawView(this, canvas);
    }
    @Override public void drawContent(Canvas canvas) { super.draw(canvas); }

    @Override protected void dispatchDraw(Canvas canvas) {
      int saved = clip.apply(canvas);
      super.dispatchDraw(canvas);
      canvas.restoreToCount(saved);
    }
  }

  // these place their children by their margins alone, so one that keeps its size moves with no layout pass
  private static boolean placesByMargins(FrameLayout container) {
    return container instanceof Box || (container != null && container.getClass() == OneNativeBackdropGroup.class);
  }

  // what these draw follows their size alone
  private static boolean movesWithoutLayout(View view) {
    return view instanceof Box || view instanceof PictureView || view instanceof PeachVector
        || view instanceof PeachText.InlineLabel || view instanceof PeachText.ParagraphLabel;
  }

  static final class ScrollMarker extends OneNativeBackdropGroup {
    ScrollMarker(Context context) { super(context); }
  }

  private static final class GPUCanvasHost extends OneNativeBackdropGroup {
    final PeachTextureView surface;
    private final LongSupplier core;
    private final long node;
    private PeachWorldAccessibility world;

    GPUCanvasHost(Context context, PeachTextureView surface, LongSupplier core, long node) {
      super(context);
      this.surface = surface;
      this.core = core;
      this.node = node;
    }

    private PeachWorldAccessibility worldAccessibility() {
      if (world == null && PeachWorldAccessibility.read(core.getAsLong(), node).length != 0)
        world = new PeachWorldAccessibility(this, core, node);
      return world;
    }

    @Override public AccessibilityNodeProvider getAccessibilityNodeProvider() {
      PeachWorldAccessibility helper = worldAccessibility();
      return helper == null ? super.getAccessibilityNodeProvider()
          : (AccessibilityNodeProvider) helper.getAccessibilityNodeProvider(this).getProvider();
    }

    @Override public boolean dispatchHoverEvent(MotionEvent event) {
      PeachWorldAccessibility helper = worldAccessibility();
      return (helper != null && helper.dispatchHoverEvent(event)) || super.dispatchHoverEvent(event);
    }
  }

  private static final class WebViewHost extends FrameLayout {
    final PeachWebView content;
    private final BooleanSupplier canStartTouch;

    WebViewHost(PeachActivity activity, Context context, Runnable takeNativeTouch,
                BooleanSupplier canStartTouch, BiConsumer<String, String> events) {
      super(context);
      this.canStartTouch = canStartTouch;
      content = new PeachWebView(activity, context, takeNativeTouch, events);
      addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
      if (event.getActionMasked() == MotionEvent.ACTION_DOWN && !canStartTouch.getAsBoolean()) return false;
      return super.dispatchTouchEvent(event);
    }
  }

  // react native layers the feedback drawable over the view's background and borders
  // (CompositeBackgroundDrawable feedbackUnderlay)
  private static final class ViewFeedback {
    final ColorDrawable fill = new ColorDrawable();
    final Drawable feedback;
    final Drawable foreground;
    Drawable under;
    Drawable background;

    ViewFeedback(Drawable feedback, Drawable foreground) {
      this.feedback = feedback;
      this.foreground = foreground;
    }

    void apply(View view, Drawable styled, int color) {
      Drawable base = styled == null ? fill : styled;
      if (styled == null) fill.setColor(color);
      if (background == null || under != base) {
        under = base;
        background = feedback == null ? base : new LayerDrawable(new Drawable[] {base, feedback});
      }
      if (view.getBackground() != background) view.setBackground(background);
      if (view.getForeground() != foreground) view.setForeground(foreground);
    }
  }

  private static final class InputCommand {
    final String name;
    final JSONArray arguments;

    InputCommand(String name, JSONArray arguments) {
      this.name = name;
      this.arguments = arguments;
    }
  }

  // native content that takes a finger only where the page's own hit test reaches it
  private abstract static class TouchHost extends FrameLayout {
    private BooleanSupplier canStartTouch;

    TouchHost(Context context) { super(context); }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
      if (event.getActionMasked() == MotionEvent.ACTION_DOWN && !canStartTouch.getAsBoolean()) return false;
      return super.dispatchTouchEvent(event);
    }
  }

  abstract static class ComposeView extends TouchHost {
    ComposeView(Context context) { super(context); }
    abstract void configure(Map<String, Object> props);
    abstract void place(ComposeView child, int index);
    abstract void remove(ComposeView child);
    abstract void dispose();
  }

  abstract static class KotlinSourceView extends TouchHost {
    KotlinSourceView(Context context) { super(context); }
    abstract void configure(KotlinSourceProps props);
    abstract void dispose();
    // the frame layout that holds react children over the native view
    OneNativeBackdropGroup childContainer() { return null; }
    // a view group places react children itself, sometimes in another window
    boolean placesChildren() { return false; }
    void placeChild(View child, int index) {}
    void layoutChild(View child, int left, int top, int width, int height) {}
    void removeChild(View child) {}
    // lays out children whose subtree asked for layout after the view group stopped the request
    void finishChildren() {}
  }

  static final class KotlinSourceProps {
    final String source, view, contractHash, props;

    KotlinSourceProps(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      source = record.string();
      view = record.string();
      contractHash = record.string();
      props = record.string();
    }
  }

  abstract static class CameraView extends FrameLayout {
    CameraView(Context context) { super(context); }
    abstract void configure(CameraProps props);
    abstract void applyZoom(double zoom);
    abstract void takePicture(int requestId, double quality, boolean base64);
    abstract void startRecording(int requestId, boolean audio);
    abstract void stopRecording(int requestId);
    abstract void showPreview(boolean shown);
    abstract void close();
    abstract void dispose();
  }

  // media_record.h Camera
  static final class CameraProps {
    final Boolean active;
    final String facing, flash, stabilization;
    final List<String> codeTypes;
    final boolean torch, hdr;
    final double zoom, fps;
    final long frameChannel;

    CameraProps(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      double enabled = record.number();
      active = Double.isNaN(enabled) ? null : enabled != 0;
      facing = record.string("back");
      int count = record.count();
      codeTypes = new ArrayList<>(count);
      for (int index = 0; index < count; index++) codeTypes.add(record.string(""));
      flash = record.string("off");
      torch = record.flag();
      double scale = record.number();
      zoom = Double.isNaN(scale) ? 0 : scale;
      record.string("");
      fps = record.number();
      hdr = record.flag();
      stabilization = record.string("off");
      frameChannel = (long) record.number();
    }
  }

  abstract static class VideoView extends FrameLayout {
    VideoView(Context context) { super(context); }
    abstract void configure(VideoProps props);
    abstract void close();
  }

  // UI.Map: the maps SDK view when the app carries a Maps key (maps/PeachMap.java). it owns
  // the touches it starts, so pans and pinches reach the map
  abstract static class MapHost extends FrameLayout {
    private final Runnable takeNativeTouch;
    private final BooleanSupplier canStartTouch;

    MapHost(Context context, Runnable takeNativeTouch, BooleanSupplier canStartTouch) {
      super(context);
      this.takeNativeTouch = takeNativeTouch;
      this.canStartTouch = canStartTouch;
    }

    abstract void configure(MapProps props);
    abstract void close();

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
      if (event.getActionMasked() == MotionEvent.ACTION_DOWN && !canStartTouch.getAsBoolean())
        return false;
      boolean handled = super.dispatchTouchEvent(event);
      if (handled && event.getActionMasked() == MotionEvent.ACTION_DOWN) takeNativeTouch.run();
      return handled;
    }
  }

  static final class MapProps {
    final double latitude, longitude, zoom;
    final String markers, overlays;

    MapProps(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      latitude = record.number();
      longitude = record.number();
      zoom = record.number();
      markers = record.string("[]");
      overlays = record.string("{}");
    }
  }

  static final class VideoProps {
    final String url, fit, command;
    final boolean autoplay;
    final long revision, seekToMs;

    VideoProps(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      url = record.string("");
      autoplay = record.flag();
      fit = record.string("");
      command = record.string("");
      revision = (long) record.number();
      seekToMs = (long) record.number();
    }
  }

  static final class ReservedRegionsView extends OneNativeBackdropGroup {
    final OneNativeBackdropGroup content;
    final Runnable dispose;

    ReservedRegionsView(View provider, Runnable dispose) {
      super(provider.getContext());
      this.dispose = dispose;
      content = new OneNativeBackdropGroup(getContext());
      setClipChildren(false);
      addView(provider, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
      addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
    }
  }

  static final class EffectView {
    final OneNativeBackdropGroup view;
    final Consumer<byte[]> update;
    // runs after each mount lays out the effect's children
    final Runnable mounted;

    EffectView(OneNativeBackdropGroup view, Consumer<byte[]> update) {
      this(view, update, () -> {});
    }

    EffectView(OneNativeBackdropGroup view, Consumer<byte[]> update, Runnable mounted) {
      this.view = view;
      this.update = update;
      this.mounted = mounted;
    }
  }

  private static final class EffectProps {
    final String kind;
    final byte[] props;

    EffectProps(String kind, byte[] props) {
      this.kind = kind;
      this.props = props;
    }
  }

  private static final class Node {
    final View view;
    float[] transform;
    boolean animationMatrix;
    boolean hidden;
    long backgroundRevision;
    double backgroundWidth, backgroundHeight;
    float blurSigma;
    PeachBackground background;
    OneNativeBackdrop backdrop;
    ViewFeedback systemButton;
    int systemButtonRevision;
    int scrollShift, appliedScrollShift;
    int scrollAnchorThreshold, scrollAnchorOffset;
    boolean pendingInitialScroll;
    int initialScrollX, initialScrollY;
    ScrollSeek seek;
    long coastTime;
    int coastPosition;
    double coastVelocity;
    boolean scrollUserActive;
    boolean applyingScrollAnchor;
    long scrollSampleTime;
    int scrollSampleX, scrollSampleY;
    int scrollMountTravelX, scrollMountTravelY;
    // a blur in a group of One's is kept, so whatever holds a page's elements is one
    final OneNativeBackdropGroup children;
    final EffectView effect;
    int revision;
    int interfaceStyle;
    long handle;
    long parentHandle;
    boolean retired;
    int image;
    boolean pixelated, imageFilter;
    float svgWidth, svgHeight;
    PeachText.Paragraph paragraph;
    ComposeView composeParent;
    PeachPager pagerParent;
    PeachStack stackParent;
    KotlinSourceView foreignParent;
    PeachDrawnSurface drawn;
    int cssScroll;
    HorizontalScrollView sideways;
    PeachContentClip clip;
    // the offset the core last took from this view
    int reportedX, reportedY;

    boolean coasting() {
      return view instanceof PlainScroll && (((PlainScroll) view).motion().coasting
          || (sideways != null && ((PlainScroll) sideways).motion().coasting));
    }

    Node(View view, OneNativeBackdropGroup children) {
      this(view, children, null);
    }

    Node(View view, OneNativeBackdropGroup children, EffectView effect) {
      this.view = view;
      this.children = children;
      this.effect = effect;
    }
  }

  private final class ScrollSeek {
    final long handle;
    final Node node;
    final PeachActivity activity;
    final double density = metrics.density;
    final double[] position = new double[1];
    int shown;

    ScrollSeek(long handle, Node node, PeachActivity activity) {
      this.handle = handle;
      this.node = node;
      this.activity = activity;
      shown = scrollPosition(node);
      position[0] = shown / density;
    }

    void step() {
      if (nodes.get(handle) != node || !node.view.isAttachedToWindow()) {
        stop(false);
        return;
      }
      position[0] += (scrollPosition(node) - shown) / density;
      int state = activity.scrollSeekFrame(handle, scrollEnd(node) / density, position);
      if (state != 0) {
        int offset = (int) Math.round(position[0] * density);
        View view = node.view;
        if (view instanceof HorizontalScrollView) view.scrollTo(offset, view.getScrollY());
        else view.scrollTo(view.getScrollX(), offset);
        shown = scrollPosition(node);
      }
      if (node.seek == this && state != 1) stop(true);
    }

    void stop(boolean report) {
      node.seek = null;
      if (nodes.get(handle) != node) return;
      activity.scrollSeekStop(handle);
      if (report)
        activity.publishNativeScroll(handle, PeachActivity.SCROLL_MOMENTUM_ENDED,
            node.view.getScrollX(), node.view.getScrollY(), 0, 0);
    }
  }

  private final class PlainScrollDrag {
    final long handle;
    final boolean horizontal;
    final boolean css;
    int start, seen, releaseVelocity;
    boolean joined, held, dragging, coasting, drawing;
    OverScroller glide;
    final PeachScrollSteps.Once once = new PeachScrollSteps.Once();

    PlainScrollDrag(long handle, boolean horizontal, boolean css) {
      this.handle = handle;
      this.horizontal = horizontal;
      this.css = css;
    }

    void begin(int position) {
      stopScrollSeek(handle);
      start = position;
      releaseVelocity = 0;
      joined = false;
    }

    void end(int position) {
      if (!css && !coasting && !joined) joined = joinScrollEnd(handle, position, position - start, 0);
    }

    void touching(int action) {
      if (action != MotionEvent.ACTION_DOWN) return;
      endCoast();
      held = true;
    }

    void touched(FrameLayout view, int action) {
      if (action != MotionEvent.ACTION_UP && action != MotionEvent.ACTION_CANCEL) return;
      held = false;
      if (!dragging) return;
      dragging = false;
      if (css && !coasting) {
        int position = horizontal ? view.getScrollX() : view.getScrollY();
        int rest = snap(position);
        if (rest != position) glide(view, position, rest, 0);
      }
      // CSS takes a drag end for the end of scrolling, even when momentum follows.
      if (!css || !coasting) report(PeachActivity.SCROLL_DRAG_ENDED);
      if (joined || coasting) report(PeachActivity.SCROLL_MOMENTUM_BEGAN);
    }

    void moved() {
      if (!held || dragging) return;
      dragging = true;
      ((PeachActivity) root.getContext()).takeNativeScrollTouch(handle);
      report(PeachActivity.SCROLL_DRAG_BEGAN);
    }

    void animate(View view) {
      glide = null;
      coasting = true;
      seen = horizontal ? view.getScrollX() : view.getScrollY();
      // a second smoothScrollTo can jump directly without scheduling a frame
      scrollSteps.goesOn(view);
    }

    void step(View view) {
      if (!coasting) return;
      boolean snapping = glide != null && glide.computeScrollOffset();
      if (snapping) view.scrollTo(horizontal ? glide.getCurrX() : 0, horizontal ? 0 : glide.getCurrX());
      int position = horizontal ? view.getScrollX() : view.getScrollY();
      // ScrollView can request another animation step without moving a whole pixel.
      if (!scrollSteps.scheduled(view)) {
        if (snapping || position != seen) view.postInvalidateOnAnimation();
        else endCoast();
      }
      seen = position;
    }

    void endCoast() {
      if (!coasting) return;
      coasting = false;
      glide = null;
      report(PeachActivity.SCROLL_MOMENTUM_ENDED);
    }

    private int snap(int position) {
      return pixels(((PeachActivity) root.getContext()).cssScrollRest(
          handle, horizontal, position / metrics.density, start / metrics.density));
    }

    private void glide(View view, int from, int to, int velocity) {
      // decelerating over this long starts at the finger's own speed
      long time = velocity == 0 ? 250 : Math.max(150, Math.min(1000, 2000L * Math.abs(to - from) / Math.abs(velocity)));
      glide = new OverScroller(view.getContext(), new DecelerateInterpolator());
      glide.startScroll(from, 0, to - from, 0, (int) time);
      coasting = true;
      view.postInvalidateOnAnimation();
    }

    private void report(int phase) {
      Node node = nodes.get(handle);
      if (node == null) return;
      if (phase == PeachActivity.SCROLL_MOMENTUM_ENDED && node.coasting()) return;
      int speed = (phase == PeachActivity.SCROLL_DRAG_ENDED || phase == PeachActivity.SCROLL_MOMENTUM_BEGAN)
          ? releaseVelocity : 0;
      // a phase at a new offset would reach the page after that movement
      ((PeachActivity) root.getContext()).publishNativeScroll(
          handle, phase, node.reportedX, node.reportedY, horizontal ? speed : 0, horizontal ? 0 : speed);
    }

    boolean fling(FrameLayout view, int position, int velocity) {
      releaseVelocity = velocity;
      if (css || velocity > 0) {
        int end = css ? (horizontal ? view.getChildAt(0).getWidth() - view.getWidth()
            : view.getChildAt(0).getHeight() - view.getHeight()) : scrollEnd(handle);
        OverScroller projection = new OverScroller(view.getContext());
        projection.fling(position, 0, velocity, 0, 0, Math.max(0, end), 0, 0);
        int rest = projection.getFinalX();
        if (!css) {
          joined = joinScrollEnd(handle, rest, velocity, velocity);
          if (joined) return true;
        } else {
          int snapped = snap(rest);
          if (snapped != rest) {
            glide(view, position, snapped, velocity);
            return true;
          }
        }
      }
      seen = position;
      coasting = true;
      return false;
    }
  }

  private static final class KeyboardGesture {
    final boolean show;
    final boolean dismiss;
    final boolean followsFinger;
    final boolean boxNone;
    final double offset;

    KeyboardGesture(boolean show, boolean dismiss, boolean followsFinger, boolean boxNone, double offset) {
      this.show = show;
      this.dismiss = dismiss;
      this.followsFinger = followsFinger;
      this.boxNone = boxNone;
      this.offset = offset;
    }

    void apply(PeachKeyboardGestureArea view) {
      view.configure(show, dismiss, followsFinger, boxNone, offset);
    }
  }

  private final FrameLayout root;
  private final IntFunction<PeachImageLoader.Picture> images;
  private final PeachImageLoader imageLoader;
  private final Runnable takeNativeTouch;
  private final LongPredicate canStartNativeInput;
  private final BiConsumer<View, MotionEvent> takeLongPress;
  private final PeachMenu.ContextPress contextPress;
  private final ScrollListener scrollListener;
  private final PeachEditText.EventListener inputEvents;
  private final PeachEditText.EventListener containerEvents;
  private final MutableLongObjectMap<Node> nodes = new MutableLongObjectMap<>();
  private final MutableLongList staleHandles = new MutableLongList();
  private final LongSparseArray<Boolean> gpuCanvases = new LongSparseArray<>();
  private final LongSparseArray<Boolean> drawings = new LongSparseArray<>();
  private final LongSparseArray<JSONObject> inputProps = new LongSparseArray<>();
  private final LongSparseArray<Integer> placeholderColors = new LongSparseArray<>();
  private final LongSparseArray<ArrayList<InputCommand>> inputCommands = new LongSparseArray<>();
  private PeachEditText domFocusTarget;
  private PeachEditText domBlurTarget;
  // the field with selected text, which a restyle can give another ::selection
  private PeachEditText selectedField;
  private boolean applyingDOMFocus;
  private final Runnable applyDOMFocus = this::applyDOMFocus;
  private final LongSparseArray<KeyboardGesture> keyboardGestures = new LongSparseArray<>();
  private final LongSparseArray<ScrollOptions> scrollOptions = new LongSparseArray<>();
  private final LongSparseArray<PeachRefreshLayout.Props> refreshProps = new LongSparseArray<>();
  private final LongSparseArray<Integer> menuTriggers = new LongSparseArray<>();
  private final LongSparseArray<Long> contextMenus = new LongSparseArray<>();
  private final LongSparseArray<PeachProgressBar.Props> progressProps = new LongSparseArray<>();
  private final LongSparseArray<PeachDOMDateInput.Props> dateInputProps = new LongSparseArray<>();
  private final LongSparseArray<PeachDOMRangeInput.Props> rangeInputProps = new LongSparseArray<>();
  private final LongSparseArray<PeachDOMCheckable.Props> checkableProps = new LongSparseArray<>();
  private static final int SYSTEM_BUTTON_PRESSED = 2, SYSTEM_BUTTON_DISABLED = 4;
  private final LongSparseArray<Integer> systemButtons = new LongSparseArray<>();
  private int appearanceRevision;
  private float pressX, pressY;
  private final LongSparseArray<PeachDOMSelect.Props> selectProps = new LongSparseArray<>();
  private final LongSparseArray<JSONObject> switchProps = new LongSparseArray<>();
  private final LongSparseArray<PeachPager.Props> pagerProps = new LongSparseArray<>();
  private final LongSparseArray<ArrayList<Consumer<PeachPager>>> pagerCommands = new LongSparseArray<>();
  private final LongSparseArray<PeachTabs.Props> tabsProps = new LongSparseArray<>();
  private final LongSparseArray<Boolean> dirtyTabs = new LongSparseArray<>();
  private final LongSparseArray<Boolean> scrollMarkers = new LongSparseArray<>();
  private final LongSparseArray<Boolean> reservedRegions = new LongSparseArray<>();
  private final LongSparseArray<PeachBottomSheet.Props> sheetProps = new LongSparseArray<>();
  private final LongSparseArray<PeachDOMPresentation.Props> domPresentationProps = new LongSparseArray<>();
  private final LongSparseArray<PeachSwipeRow.Props> swipeRows = new LongSparseArray<>();
  private PeachSwipeRow activeSwipeRow;
  private final LongSparseArray<String> tooltipText = new LongSparseArray<>();
  private final LongSparseArray<StackScreens> stacks = new LongSparseArray<>();
  private final LongSparseArray<Boolean> dirtyStacks = new LongSparseArray<>();
  private final LongSparseArray<PeachStackToolbar.Props> toolbarProps = new LongSparseArray<>();
  private final LongSparseArray<ViewFeedback> feedback = new LongSparseArray<>();
  private final LongSparseArray<Map<String, Object>> composeProps = new LongSparseArray<>();
  private final LongSparseArray<KotlinSourceProps> kotlinSourceProps = new LongSparseArray<>();
  private final LongSparseArray<CameraProps> cameraProps = new LongSparseArray<>();
  private final LongSparseArray<VideoProps> videoProps = new LongSparseArray<>();
  private final LongSparseArray<MapProps> mapProps = new LongSparseArray<>();
  private final LongSparseArray<EffectProps> effects = new LongSparseArray<>();
  private final LongSparseArray<PeachWebView.Props> webViewProps = new LongSparseArray<>();
  private final LongSparseArray<Boolean> dirtySheets = new LongSparseArray<>();
  private final LongSparseArray<Boolean> dirtyDOMPresentations = new LongSparseArray<>();
  private final LongSparseArray<Node> scrollAnchors = new LongSparseArray<>();
  private final ArrayList<ScrollCommand> scrollCommands = new ArrayList<>();
  private Node followedScroll;
  private final ArrayList<ScrollSeek> scrollSeeks = new ArrayList<>();
  final PeachScrollSteps scrollSteps;
  private final ViewTreeObserver.OnPreDrawListener applyScrollCommands = this::applyScrollCommands;
  private boolean heldDraw;
  private boolean viewTypesChanged = true;
  private boolean pinnedDirty = true;
  private boolean checkViewTypes;
  private boolean publishedAccessibilityClient;

  private <T> void putViewProperties(LongSparseArray<T> registry, long handle, T value) {
    registry.put(handle, value);
    viewTypesChanged = true;
    pinnedDirty = true;
    touched.add(handle);
  }

  private void removeViewProperties(LongSparseArray<?> registry, long handle) {
    if (registry.get(handle) != null) {
      viewTypesChanged = true;
      pinnedDirty = true;
      touched.add(handle);
    }
    registry.remove(handle);
  }

  private static final int MOUNT_UNCHANGED = -1;
  private static final int MOUNT_PARTIAL = -2;
  // where the published state counts the elements that went too far to keep a view, or came back
  private static final int FAR_REVISION = 3;
  // the native side keeps what each node last published and sends only changed nodes
  private long published = createPublished();
  private final MutableLongList touched = new MutableLongList();
  private boolean needsFullPublish;
  private final long[] publishedState = new long[9];
  private Context darkContext, lightContext;
  private boolean publishedStateValid;
  private int publishedSurface;
  private float publishedDensity, publishedFontScale;
  private boolean publishedDrawnScopes;
  private int revision;
  private long core;
  private boolean accessibilityEnabled;
  private PeachText.ParagraphRenderer paragraphRenderer;
  private DisplayMetrics metrics;
  private final PeachText.TypefaceResolver typefaces;
  private final Matrix transformMatrix = new Matrix();

  PeachMount(FrameLayout root, IntFunction<PeachImageLoader.Picture> images,
                    PeachImageLoader imageLoader,
                    Runnable takeNativeTouch, LongPredicate canStartNativeInput,
                    BiConsumer<View, MotionEvent> takeLongPress,
                    ScrollListener scrollListener,
                    PeachEditText.EventListener inputEvents,
                    PeachEditText.EventListener containerEvents) {
    this.root = root;
    typefaces = ((PeachActivity) root.getContext()).typefaceResolver();
    scrollSteps = new PeachScrollSteps(((PeachActivity) root.getContext())::requestFrame);
    this.images = images;
    this.imageLoader = imageLoader;
    this.takeNativeTouch = takeNativeTouch;
    this.canStartNativeInput = canStartNativeInput;
    this.takeLongPress = takeLongPress;
    contextPress = new PeachMenu.ContextPress(root.getContext());
    this.scrollListener = scrollListener;
    this.inputEvents = (node, name, payload) -> {
      if (applyingDOMFocus && ("focus".equals(name) || "blur".equals(name))) {
        View target = view(node);
        if (target instanceof PeachEditText && ((PeachEditText) target).isDOMInput()) return;
      }
      inputEvents.send(node, name, payload);
    };
    this.containerEvents = containerEvents;
  }

  public int update(long core, int surface, boolean accessibility, long[] retired, boolean drawnScopes) {
    metrics = root.getResources().getDisplayMetrics();
    float density = metrics.density;
    float fontScale = root.getResources().getConfiguration().fontScale;
    // a service asks for what an element says and does by itself, and only gives a text another view
    boolean canDiff = publishedStateValid && this.core == core && publishedSurface == surface
        && accessibilityEnabled == accessibility && publishedDrawnScopes == drawnScopes
        && scrollAnchors.size() == 0
        && publishedDensity == density && publishedFontScale == fontScale;
    boolean propertiesChanged = touched.getSize() != 0;
    long[] forced = canDiff ? forcedHandles() : null;
    touched.clear();
    publishedStateValid = false;
    this.core = core;
    accessibilityEnabled = accessibility;
    revision++;
    // clear retired siblings from the placement indices. descendants leave with their parent.
    if (retired != null) {
      for (long handle : retired) {
        Node node = nodes.get(handle);
        if (node != null) node.retired = true;
      }
      for (int index = retired.length - 1; index >= 0; index--) {
        Node node = nodes.get(retired[index]);
        if (node == null) continue;
        Node parent = nodes.get(node.parentHandle);
        if (parent == null || !parent.retired) detach(node);
      }
    }
    // recheck registered overrides when their configuration changes.
    checkViewTypes = viewTypesChanged;
    viewTypesChanged = false;
    publishedSurface = surface;
    staleHandles.clear();
    needsFullPublish = false;
    long[] pinned = pinnedDirty ? collectKeys(pinnedRegistries()) : null;
    long[] directParents = pinnedDirty ? collectKeys(directChildParentRegistries()) : null;
    pinnedDirty = false;
    int status = publish(core, surface, accessibility, publishedState, canDiff, propertiesChanged,
        forced, pinned, directParents, drawnScopes, published);
    if (status == MOUNT_PARTIAL && needsFullPublish) {
      // a replaced view lost the children this pass did not send
      revision++;
      staleHandles.clear();
      status = publish(core, surface, accessibility, publishedState, false, true, null,
          null, null, drawnScopes, published);
    }
    if (status == MOUNT_UNCHANGED) {
      revision--;
    } else if (status == MOUNT_PARTIAL) {
      removeStaleNodes();
    } else {
      if (status != 0) {
        viewTypesChanged |= checkViewTypes;
        return status;
      }
      staleHandles.clear();
      nodes.forEachValue(node -> {
        if (node.revision != revision) staleHandles.add(node.handle);
        return Unit.INSTANCE;
      });
      removeStaleNodes();
    }
    for (int i = 0; i < effects.size(); i++) {
      String kind = effects.valueAt(i).kind;
      if (!"edgeFade".equals(kind) && !"mask".equals(kind)) continue;
      Node node = nodes.get(effects.keyAt(i));
      if (node == null) continue;
      layoutEffectChildren(node.children);
      if (node.effect != null) node.effect.mounted.run();
    }
    if (status != MOUNT_UNCHANGED) {
      for (int i = 0; i < kotlinSourceProps.size(); i++) {
        Node node = nodes.get(kotlinSourceProps.keyAt(i));
        if (node != null && node.view instanceof KotlinSourceView) ((KotlinSourceView) node.view).finishChildren();
      }
    }
    for (int i = 0; i < pagerProps.size(); i++) {
      long handle = pagerProps.keyAt(i);
      Node node = nodes.get(handle);
      if (node == null || !(node.view instanceof PeachPager)) continue;
      PeachPager pager = (PeachPager) node.view;
      if (status != MOUNT_UNCHANGED) pager.finishPages();
      ArrayList<Consumer<PeachPager>> commands = pagerCommands.get(handle);
      pagerCommands.remove(handle);
      if (commands != null)
        for (Consumer<PeachPager> command : commands) command.accept(pager);
    }
    for (int i = 0; i < dirtyStacks.size(); i++) {
      View stack = view(dirtyStacks.keyAt(i));
      if (stack instanceof PeachStack) ((PeachStack) stack).sync();
    }
    dirtyStacks.clear();
    for (int i = 0; i < dirtyTabs.size(); i++) {
      long handle = dirtyTabs.keyAt(i);
      View view = view(handle);
      if (view instanceof PeachTabs)
        ((PeachTabs) view).apply(tabsProps.get(handle));
      else if (view instanceof PeachTabs.Inline)
        ((PeachTabs.Inline) view).apply(tabsProps.get(handle));
    }
    dirtyTabs.clear();
    for (int i = 0; i < dirtySheets.size(); i++) {
      long handle = dirtySheets.keyAt(i);
      View view = view(handle);
      if (view instanceof PeachBottomSheet) ((PeachBottomSheet) view).apply(sheetProps.get(handle));
    }
    dirtySheets.clear();
    for (int i = 0; i < dirtyDOMPresentations.size(); i++) {
      long handle = dirtyDOMPresentations.keyAt(i);
      View view = view(handle);
      if (view instanceof PeachDOMPresentation)
        ((PeachDOMPresentation) view).apply(domPresentationProps.get(handle));
    }
    dirtyDOMPresentations.clear();
    if (selectedField != null) {
      if (selectedField.isAttachedToWindow() && selectedField.hasSelection()) selectedField.styleSelection();
      else selectedField = null;
    }
    if (!scrollCommands.isEmpty() || scrollAnchors.size() != 0) {
      ViewTreeObserver observer = root.getViewTreeObserver();
      observer.removeOnPreDrawListener(applyScrollCommands);
      observer.addOnPreDrawListener(applyScrollCommands);
      root.requestLayout();
    } else heldDraw = false;
    publishedDensity = density;
    publishedFontScale = fontScale;
    publishedDrawnScopes = drawnScopes;
    publishedStateValid = true;
    return 0;
  }

  // nodes the native side no longer visits, each after the one that held it
  private void removed(long[] handles) {
    for (long handle : handles) {
      staleHandles.add(handle);
      Node node = nodes.get(handle);
      if (node == null || node.retired) continue;
      Node parent = nodes.get(node.parentHandle);
      if (parent != null && parent.retired) node.retired = true;
      // the ones placed after a view that was still there went one place too far
      else needsFullPublish = true;
    }
  }

  // an element the native side goes on without a view for. its siblings are placed as if it were gone
  private void leave(long handle) {
    Node node = nodes.get(handle);
    if (node == null) return;
    node.retired = true;
    detach(node);
  }

  // java also reads these nodes from the core or places their children by call order
  private long[] forcedHandles() {
    LongSparseArray<?>[] registries = {inputProps, selectProps, dateInputProps, rangeInputProps, checkableProps,
        pagerProps, composeProps};
    int count = touched.getSize();
    for (LongSparseArray<?> registry : registries) count += registry.size();
    if (count == 0) return null;
    long[] handles = new long[count];
    int next = 0;
    for (int index = 0; index < touched.getSize(); index++) handles[next++] = touched.get(index);
    for (LongSparseArray<?> registry : registries)
      for (int index = 0; index < registry.size(); index++) handles[next++] = registry.keyAt(index);
    return handles;
  }

  void releasePublished() {
    releasePublished(published);
    published = 0;
  }

  private void removeStaleNodes() {
    if (staleHandles.getSize() != 0) pinnedDirty = true;
    staleHandles.sortDescending();
    for (int s = 0; s < staleHandles.getSize(); s++) {
      long handle = staleHandles.get(s);
      Node node = nodes.get(handle);
      if (node == null) continue;
      unmount(node);
      releaseInput(handle);
      keyboardGestures.remove(handle);
      refreshProps.remove(handle);
      menuTriggers.remove(handle);
      progressProps.remove(handle);
      dateInputProps.remove(handle);
      rangeInputProps.remove(handle);
      checkableProps.remove(handle);
      selectProps.remove(handle);
      switchProps.remove(handle);
      tabsProps.remove(handle);
      pagerProps.remove(handle);
      pagerCommands.remove(handle);
      scrollMarkers.remove(handle);
      reservedRegions.remove(handle);
      sheetProps.remove(handle);
      domPresentationProps.remove(handle);
      tooltipText.remove(handle);
      swipeRows.remove(handle);
      stacks.remove(handle);
      toolbarProps.remove(handle);
      webViewProps.remove(handle);
      composeProps.remove(handle);
      kotlinSourceProps.remove(handle);
      cameraProps.remove(handle);
      videoProps.remove(handle);
      mapProps.remove(handle);
      gpuCanvases.remove(handle);
      effects.remove(handle);
      feedback.remove(handle);
      nodes.remove(handle);
    }
  }

  static final class Location {
    final View host;
    final boolean elided;
    final double x, y, width, height;

    Location(View host, boolean elided, double x, double y, double width, double height) {
      this.host = host;
      this.elided = elided;
      this.x = x;
      this.y = y;
      this.width = width;
      this.height = height;
    }
  }

  Location locate(long handle) {
    Node node = nodes.get(handle);
    if (node != null) return new Location(node.view, false, 0, 0, 0, 0);
    if (published == 0) return null;
    double[] rect = new double[4];
    long hostHandle = elidedBox(published, handle, rect);
    if (hostHandle < 0) return null;
    View host = hostHandle == 0 ? root : view(hostHandle);
    return host == null ? null : new Location(host, true, rect[0], rect[1], rect[2], rect[3]);
  }

  private LongSparseArray<?>[] pinnedRegistries() {
    return new LongSparseArray<?>[] {inputProps, keyboardGestures, refreshProps, menuTriggers,
        contextMenus, progressProps, dateInputProps, rangeInputProps, checkableProps, selectProps, switchProps, pagerProps,
        tabsProps, scrollMarkers, reservedRegions, sheetProps, domPresentationProps, swipeRows,
        tooltipText, stacks, toolbarProps, feedback, systemButtons, composeProps, kotlinSourceProps, cameraProps,
        videoProps, mapProps, effects, webViewProps, gpuCanvases, drawings};
  }

  private LongSparseArray<?>[] directChildParentRegistries() {
    return new LongSparseArray<?>[] {composeProps, pagerProps, stacks, kotlinSourceProps,
        domPresentationProps, tabsProps, refreshProps, swipeRows, effects, sheetProps,
        reservedRegions, toolbarProps};
  }

  private static long[] collectKeys(LongSparseArray<?>[] registries) {
    LongSparseArray<Boolean> handles = new LongSparseArray<>();
    for (LongSparseArray<?> registry : registries)
      for (int index = 0; index < registry.size(); index++) handles.put(registry.keyAt(index), true);
    long[] keys = new long[handles.size()];
    for (int index = 0; index < handles.size(); index++) keys[index] = handles.keyAt(index);
    return keys;
  }

  private native int publish(long core, int surface, boolean accessibility, long[] publishedState,
                             boolean canDiff, boolean propertiesChanged, long[] forced,
                             long[] pinned, long[] directParents,
                             boolean drawnScopes, long published);
  private static native long elidedBox(long published, long handle, double[] rect);
  private static native boolean scrollNeedsRefill(long core, long handle);
  private static native long createPublished();
  private static native void releasePublished(long published);

  long[] platformAttachments(boolean first, boolean accessibilityClient) {
    if (!first && !viewTypesChanged && accessibilityClient == publishedAccessibilityClient) return null;
    publishedAccessibilityClient = accessibilityClient;
    long[] keys = collectKeys(pinnedRegistries());
    long[] attachments = new long[keys.length + 1];
    attachments[0] = accessibilityClient ? 1 : 0;
    System.arraycopy(keys, 0, attachments, 1, keys.length);
    return attachments;
  }

  private static void layoutEffectChildren(FrameLayout container) {
    // one's fabric effect views leave child layout to the host.
    for (int i = 0; i < container.getChildCount(); i++) {
      View child = container.getChildAt(i);
      FrameLayout.LayoutParams frame = (FrameLayout.LayoutParams) child.getLayoutParams();
      int right = frame.leftMargin + frame.width;
      int bottom = frame.topMargin + frame.height;
      if (!child.isLayoutRequested() && child.getLeft() == frame.leftMargin
          && child.getTop() == frame.topMargin && child.getRight() == right
          && child.getBottom() == bottom) continue;
      child.measure(View.MeasureSpec.makeMeasureSpec(frame.width, View.MeasureSpec.EXACTLY),
          View.MeasureSpec.makeMeasureSpec(frame.height, View.MeasureSpec.EXACTLY));
      child.layout(frame.leftMargin, frame.topMargin, right, bottom);
    }
  }

  Context appearanceContext(int interfaceStyle) {
    Context activity = root.getContext();
    if (interfaceStyle == INTERFACE_INHERIT) return activity;
    // a fixed scheme must outlive changes to the activity's night mode
    boolean dark = interfaceStyle == INTERFACE_DARK;
    Context existing = dark ? darkContext : lightContext;
    if (existing != null) return existing;
    ContextThemeWrapper context = new ContextThemeWrapper(activity, 0) {
      @Override protected void onApplyThemeResource(Resources.Theme theme, int resource, boolean first) {
        // the framework already copied the activity's theme and its overlays
        theme.rebase();
      }
    };
    Configuration override = new Configuration();
    override.uiMode = dark ? Configuration.UI_MODE_NIGHT_YES : Configuration.UI_MODE_NIGHT_NO;
    context.applyOverrideConfiguration(override);
    if (dark) darkContext = context;
    else lightContext = context;
    return context;
  }

  void resetAppearanceContexts() {
    lightContext = null;
    darkContext = null;
    appearanceRevision++;
    for (int index = 0; index < systemButtons.size(); index++) touched.add(systemButtons.keyAt(index));
  }

  private Node create(long handle, int kind, boolean horizontal, int cssScroll, boolean inline, Context context) {
    PeachActivity activity = (PeachActivity) root.getContext();
    if (drawings.get(handle) != null) return new Node(new PeachDrawing(context, handle), null);
    if (inputProps.get(handle) != null)
      return new Node(new PeachEditText(context, handle, inputEvents,
          canStartNativeInput, takeNativeTouch, field -> selectedField = field), null);
    switch (kind) {
      case TEXT:
        if (inline) return new Node(new PeachText.InlineLabel(context), null);
        if (accessibilityEnabled) return new Node(new PeachText.Label(context), null);
        if (paragraphRenderer == null) paragraphRenderer = new PeachText.ParagraphRenderer(context);
        return new Node(new PeachText.ParagraphLabel(context, paragraphRenderer), null);
      case IMAGE:
        if (gpuCanvases.get(handle) != null) {
          GPUCanvasHost canvas = createGPUCanvas(handle, context);
          return new Node(canvas, canvas);
        }
        return new Node(new PictureView(context), null);
      case VECTOR:
        return new Node(new PeachVector(context), null);
      case SCROLL:
        ViewGroup nativeScroll = cssScroll != 0 ? null : activity.createNativeScrollView(context, handle, horizontal);
        if (nativeScroll != null) {
          // peach dispatches js touches at the root while the native scroll view intercepts.
          OneNativeBackdropGroup touchContent = new OneNativeBackdropGroup(context) {
            @Override public boolean onTouchEvent(MotionEvent event) { return true; }
          };
          nativeScroll.addView(touchContent, new FrameLayout.LayoutParams(
              horizontal ? ViewGroup.LayoutParams.WRAP_CONTENT : ViewGroup.LayoutParams.MATCH_PARENT,
              horizontal ? ViewGroup.LayoutParams.MATCH_PARENT : ViewGroup.LayoutParams.WRAP_CONTENT));
          ScrollOptions options = scrollOptions.get(handle);
          if (options != null) applyScrollOptions((NativeScrollView) nativeScroll, options);
          return new Node(nativeScroll, touchContent);
        }
        OneNativeBackdropGroup content = cssScroll != 0 ? new PeachScrollContent(context) : new OneNativeBackdropGroup(context);
        class Horizontal extends HorizontalScrollView implements PlainScroll {
          final PlainScrollDrag drag = new PlainScrollDrag(handle, true, cssScroll != 0);
          @Override public PlainScrollDrag motion() { return drag; }
          final PeachContentClip clip = new PeachContentClip(this);

          float downX;

          Horizontal(Context context) { super(context); }

          @Override protected void dispatchDraw(Canvas canvas) {
            int saved = clip.apply(canvas);
            super.dispatchDraw(canvas);
            canvas.restoreToCount(saved);
          }

          @Override public void flash() { awakenScrollBars(); }

          @Override public boolean contained() { return !rests() && containsScroll(handle, CSS_SCROLL_CONTAINED_X); }

          @Override public boolean dispatchNestedScroll(int consumedX, int consumedY, int x, int y, int[] window) {
            return !contained() && super.dispatchNestedScroll(consumedX, consumedY, x, y, window);
          }

          @Override public boolean dispatchNestedFling(float x, float y, boolean consumed) {
            return !contained() && super.dispatchNestedFling(x, y, consumed);
          }

          // unlike ScrollView, HorizontalScrollView takes a drag along its axis with nothing to scroll
          private boolean rests() {
            return cssScroll != 0 && !canScrollHorizontally(-1) && !canScrollHorizontally(1);
          }

          @Override public boolean onInterceptTouchEvent(MotionEvent event) {
            if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
              drag.begin(getScrollX());
              downX = event.getX();
            }
            if (scrollDisabled(handle)) return false;
            if (event.getActionMasked() == MotionEvent.ACTION_MOVE && (rests()
                || innerScrolls(this, event.getX(), event.getY(), event.getX() < downX ? 1 : -1))) return false;
            if (event.getActionMasked() == MotionEvent.ACTION_MOVE
                && !activity.allowsNativeScrollPan(handle, this, true)) return false;
            boolean intercepted = super.onInterceptTouchEvent(event);
            if (intercepted) {
              requestUnbufferedDispatch(event);
              activity.takeNativeScrollTouch(handle);
            }
            return intercepted;
          }

          @Override public boolean onTouchEvent(MotionEvent event) {
            int action = event.getActionMasked();
            if (scrollDisabled(handle) || (action == MotionEvent.ACTION_DOWN && rests())
                || (action == MotionEvent.ACTION_MOVE && !activity.allowsNativeScrollPan(handle, this, true)))
              return false;
            boolean handled = super.onTouchEvent(event);
            if (handled && action == MotionEvent.ACTION_UP) drag.end(getScrollX());
            return handled;
          }

          @Override public void scrollTo(int x, int y) {
            super.scrollTo(activity.heldScrollX(this, x), activity.heldScrollY(this, y));
          }

          @Override protected boolean overScrollBy(int deltaX, int deltaY, int scrollX, int scrollY,
              int scrollRangeX, int scrollRangeY, int maxOverScrollX, int maxOverScrollY,
              boolean isTouchEvent) {
            if (activity.isScrollHeldX(this)) {
              deltaX = 0;
              scrollX = activity.heldScrollX(this, scrollX);
            }
            if (activity.isScrollHeldY(this)) {
              deltaY = 0;
              scrollY = activity.heldScrollY(this, scrollY);
            }
            // clamp overfling distance to 0 so Android's ScrollView uses EdgeEffect stretch
            // instead of translating content by -6dp into empty background void
            return super.overScrollBy(deltaX, deltaY, scrollX, scrollY,
                scrollRangeX, scrollRangeY, 0, 0, isTouchEvent);
          }

          @Override public void fling(int velocity) {
            if (activity.isScrollHeldAxis(this, true)) return;
            if (!drag.fling(this, getScrollX(), velocity)) super.fling(velocity);
          }

          @Override public boolean dispatchTouchEvent(MotionEvent event) {
            int action = event.getActionMasked();
            drag.touching(action);
            boolean handled = super.dispatchTouchEvent(event);
            drag.touched(this, action);
            return handled;
          }

          @Override public void computeScroll() {
            if (!scrollSteps.due(this, drag.once)) return;
            super.computeScroll();
            drag.step(this);
          }

          // a stretched edge asks to be drawn again for as long as it is held, and goes nowhere
          @Override public void draw(Canvas canvas) {
            drag.drawing = true;
            try {
              PeachBackground.drawView(this, canvas);
            } finally {
              drag.drawing = false;
            }
          }
          @Override public void drawContent(Canvas canvas) { super.draw(canvas); }

          @Override public void postInvalidateOnAnimation() {
            super.postInvalidateOnAnimation();
            if (!drag.drawing) scrollSteps.goesOn(this);
          }

          // a scroll by nothing ends the view's own fling
          @Override public void stopCoast() {
            smoothScrollBy(0, 0);
            drag.endCoast();
          }

          @Override protected void onScrollChanged(int x, int y, int oldX, int oldY) {
            super.onScrollChanged(x, y, oldX, oldY);
            if (followedScroll == null) drag.moved();
            scrollChanged(handle, x, y);
          }
        }
        if (horizontal) {
          Horizontal scroll = new Horizontal(context);
          scroll.addView(content, new FrameLayout.LayoutParams(
              ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT));
          Node node = new Node(scroll, content);
          node.clip = scroll.clip;
          return node;
        }
        class Vertical extends ScrollView implements PlainScroll {
          final PlainScrollDrag drag = new PlainScrollDrag(handle, false, cssScroll != 0);
          @Override public PlainScrollDrag motion() { return drag; }
          final PeachContentClip clip = new PeachContentClip(this);

          Vertical(Context context) { super(context); }

          @Override protected void dispatchDraw(Canvas canvas) {
            int saved = clip.apply(canvas);
            super.dispatchDraw(canvas);
            canvas.restoreToCount(saved);
          }

          @Override public boolean contained() { return containsScroll(handle, CSS_SCROLL_CONTAINED_Y); }

          @Override public boolean dispatchNestedScroll(int consumedX, int consumedY, int x, int y, int[] window) {
            return !contained() && super.dispatchNestedScroll(consumedX, consumedY, x, y, window);
          }

          @Override public boolean dispatchNestedFling(float x, float y, boolean consumed) {
            return !contained() && super.dispatchNestedFling(x, y, consumed);
          }

          @Override public void flash() { awakenScrollBars(); }

          @Override public boolean onInterceptTouchEvent(MotionEvent event) {
            if (event.getActionMasked() == MotionEvent.ACTION_DOWN) drag.begin(getScrollY());
            if (scrollDisabled(handle)) return false;
            if (event.getActionMasked() == MotionEvent.ACTION_MOVE
                && !activity.allowsNativeScrollPan(handle, this, false)) return false;
            boolean intercepted = super.onInterceptTouchEvent(event);
            if (intercepted) {
              requestUnbufferedDispatch(event);
              activity.takeNativeScrollTouch(handle);
            }
            return intercepted;
          }

          @Override public boolean onTouchEvent(MotionEvent event) {
            int action = event.getActionMasked();
            if (scrollDisabled(handle) || (action == MotionEvent.ACTION_MOVE
                && !activity.allowsNativeScrollPan(handle, this, false))) return false;
            boolean handled = super.onTouchEvent(event);
            if (handled && action == MotionEvent.ACTION_UP) drag.end(getScrollY());
            return handled;
          }

          @Override public void scrollTo(int x, int y) {
            super.scrollTo(activity.heldScrollX(this, x), activity.heldScrollY(this, y));
          }

          @Override protected boolean overScrollBy(int deltaX, int deltaY, int scrollX, int scrollY,
              int scrollRangeX, int scrollRangeY, int maxOverScrollX, int maxOverScrollY,
              boolean isTouchEvent) {
            if (activity.isScrollHeldX(this)) {
              deltaX = 0;
              scrollX = activity.heldScrollX(this, scrollX);
            }
            if (activity.isScrollHeldY(this)) {
              deltaY = 0;
              scrollY = activity.heldScrollY(this, scrollY);
            }
            // clamp overfling distance to 0 so Android's ScrollView uses EdgeEffect stretch
            // instead of translating content by -6dp into empty background void
            return super.overScrollBy(deltaX, deltaY, scrollX, scrollY,
                scrollRangeX, scrollRangeY, 0, 0, isTouchEvent);
          }

          @Override public void fling(int velocity) {
            if (activity.isScrollHeldAxis(this, false)) return;
            if (!drag.fling(this, getScrollY(), velocity)) super.fling(velocity);
          }

          @Override public boolean dispatchTouchEvent(MotionEvent event) {
            int action = event.getActionMasked();
            drag.touching(action);
            boolean handled = super.dispatchTouchEvent(event);
            drag.touched(this, action);
            return handled;
          }

          @Override public void computeScroll() {
            if (!scrollSteps.due(this, drag.once)) return;
            super.computeScroll();
            drag.step(this);
          }

          // a stretched edge asks to be drawn again for as long as it is held, and goes nowhere
          @Override public void draw(Canvas canvas) {
            drag.drawing = true;
            try {
              PeachBackground.drawView(this, canvas);
            } finally {
              drag.drawing = false;
            }
          }
          @Override public void drawContent(Canvas canvas) { super.draw(canvas); }

          @Override public void postInvalidateOnAnimation() {
            super.postInvalidateOnAnimation();
            if (!drag.drawing) scrollSteps.goesOn(this);
          }

          // a scroll by nothing ends the view's own fling
          @Override public void stopCoast() {
            smoothScrollBy(0, 0);
            drag.endCoast();
          }

          @Override protected void onScrollChanged(int x, int y, int oldX, int oldY) {
            super.onScrollChanged(x, y, oldX, oldY);
            if (followedScroll == null) drag.moved();
            scrollChanged(handle, x, y);
          }
        }
        Vertical scroll = new Vertical(context);
        Node vertical = new Node(scroll, content);
        vertical.clip = scroll.clip;
        FrameLayout inside = content;
        if ((cssScroll & CSS_SCROLL_BOTH) != 0) {
          // android has no view that scrolls both ways, so a sideways one fills the vertical one
          vertical.sideways = new Horizontal(context);
          vertical.sideways.addView(content, new FrameLayout.LayoutParams(
              ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
          inside = vertical.sideways;
        }
        scroll.addView(inside, new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return vertical;
      default:
        PeachDOMSelect.Props select = selectProps.get(handle);
        if (select != null) {
          PeachDOMSelect view = new PeachDOMSelect(context, () -> canStartNativeInput.test(handle),
              (event, payload) -> containerEvents.send(handle, event, payload));
          view.configure(select);
          return new Node(view, null);
        }
        PeachDOMRangeInput.Props rangeInput = rangeInputProps.get(handle);
        if (rangeInput != null) {
          PeachDOMRangeInput view = new PeachDOMRangeInput(context, () -> canStartNativeInput.test(handle),
              (event, payload) -> containerEvents.send(handle, event, payload));
          view.configure(rangeInput);
          return new Node(view, null);
        }
        PeachDOMCheckable.Props checkable = checkableProps.get(handle);
        if (checkable != null) return new Node(PeachDOMCheckable.create(context, checkable), null);
        PeachDOMDateInput.Props dateInput = dateInputProps.get(handle);
        if (dateInput != null) {
          PeachDOMDateInput view = new PeachDOMDateInput(context, () -> canStartNativeInput.test(handle),
              (event, payload) -> containerEvents.send(handle, event, payload));
          view.configure(dateInput);
          return new Node(view, null);
        }
        Map<String, Object> compose = composeProps.get(handle);
        if (compose != null) {
          ComposeView view = PeachAppNativeSources.compose(context, takeNativeTouch, imageLoader,
              (event, payload) -> containerEvents.send(handle, event, payload));
          ((TouchHost) view).canStartTouch = () -> canStartNativeInput.test(handle);
          view.configure(compose);
          return new Node(view, null);
        }
        KotlinSourceProps kotlinSource = kotlinSourceProps.get(handle);
        if (kotlinSource != null) {
          KotlinSourceView view = activity.createKotlinSourceView(context, handle, takeNativeTouch,
              (event, payload) -> containerEvents.send(handle, event, payload));
          ((TouchHost) view).canStartTouch = () -> canStartNativeInput.test(handle);
          view.configure(kotlinSource);
          return new Node(view, view.childContainer());
        }
        EffectProps effect = effects.get(handle);
        if (effect != null) {
          EffectView view = activity.createEffectView(context, effect.kind);
          view.update.accept(effect.props);
          return new Node(view.view, view.view, view);
        }
        PeachWebView.Props webView = webViewProps.get(handle);
        if (webView != null) {
          WebViewHost host = new WebViewHost(activity, context,
              () -> activity.takeNativeScrollTouch(handle),
              () -> canStartNativeInput.test(handle),
              (event, payload) -> containerEvents.send(handle, event, payload));
          host.content.configure(webView);
          return new Node(host, null);
        }
        VideoProps video = videoProps.get(handle);
        if (video != null) {
          VideoView view = PeachAppNativeSources.video(context, takeNativeTouch,
              () -> canStartNativeInput.test(handle),
              (event, payload) -> containerEvents.send(handle, event, payload));
          view.configure(video);
          return new Node(view, null);
        }
        MapProps mapModel = mapProps.get(handle);
        if (mapModel != null) {
          MapHost view = new PeachMap(context, takeNativeTouch, () -> canStartNativeInput.test(handle),
              (event, payload) -> containerEvents.send(handle, event, payload));
          view.configure(mapModel);
          return new Node(view, null);
        }
        PeachStackToolbar.Props toolbar = toolbarProps.get(handle);
        if (toolbar != null) {
          PeachStackToolbar view = new PeachStackToolbar(context, () -> canStartNativeInput.test(handle),
              (event, payload) -> containerEvents.send(handle, event, payload));
          view.configure(toolbar);
          return new Node(view, null);
        }
        if (sheetProps.get(handle) != null) {
          PeachBottomSheet sheet = new PeachBottomSheet(activity, context, handle,
              (event, payload) -> containerEvents.send(handle, event, payload));
          return new Node(sheet, sheet.content);
        }
        PeachDOMPresentation.Props presentation = domPresentationProps.get(handle);
        if (presentation != null) {
          BiConsumer<String, String> emit =
              (event, payload) -> containerEvents.send(handle, event, payload);
          PeachDOMPresentation host;
          if (presentation.kind == PeachDOMPresentation.Props.DIALOG) host = new PeachDOMDialog(activity, context, handle, emit);
          else if (presentation.kind == PeachDOMPresentation.Props.MATERIAL_ALERT ||
              presentation.kind == PeachDOMPresentation.Props.MATERIAL_CARD)
            host = new PeachMaterialDialog(activity, context, handle, emit);
          else host = new PeachPopup(activity, context, handle, emit);
          return new Node(host, host.content);
        }
        if (scrollMarkers.get(handle) != null) {
          ScrollMarker view = new ScrollMarker(context);
          return new Node(view, view);
        }
        if (reservedRegions.get(handle) != null) {
          ReservedRegionsView view = activity.createReservedRegionsView(context,
              (event, payload) -> containerEvents.send(handle, event, payload));
          return new Node(view, view.content);
        }
        CameraProps camera = cameraProps.get(handle);
        if (camera != null) {
          CameraView view = activity.createCameraView(context, handle,
              (event, payload) -> containerEvents.send(handle, event, payload));
          view.configure(camera);
          return new Node(view, null);
        }
        StackScreens stackSpec = stacks.get(handle);
        if (stackSpec != null) {
          PeachStack stack = new PeachStack(context, new PeachStack.Events() {
            @Override public void retired(long screen) {
              containerEvents.send(handle, "retired", "{\"screen\":" + screen + "}");
            }

            @Override public void popped(long from, long to) {
              containerEvents.send(handle, "popped", "{\"from\":" + from + ",\"to\":" + to + "}");
            }

            @Override public void restacked() { activity.raisePageBack(); }
          });
          stack.configure(stackSpec.screens, stackSpec.leaving, stackSpec.active, stackSpec.animations);
          return new Node(stack, null);
        }
        PeachPager.Props pagerSpec = pagerProps.get(handle);
        if (pagerSpec != null) {
          PeachPager pager = new PeachPager(activity, context, handle,
              () -> activity.takeNativeScrollTouch(handle),
              (event, payload) -> containerEvents.send(handle, event, payload));
          pager.configure(pagerSpec);
          return new Node(pager, null);
        }
        PeachTabs.Props tabsSpec = tabsProps.get(handle);
        if (tabsSpec != null && tabsSpec.items != null) {
          PeachTabs.Inline tabs = new PeachTabs.Inline(context, takeNativeTouch, () -> canStartNativeInput.test(handle),
              (event, payload) -> containerEvents.send(handle, event, payload));
          return new Node(tabs, null);
        }
        if (tabsSpec != null) {
          PeachTabs tabs = new PeachTabs(context, takeNativeTouch, imageLoader, this::view, this::typeface,
              (event, payload) -> containerEvents.send(handle, event, payload));
          return new Node(tabs, tabs.content);
        }
        PeachProgressBar.Props progress = progressProps.get(handle);
        if (progress != null) {
          PeachProgressBar view = new PeachProgressBar(context);
          view.configure(progress);
          return new Node(view, null);
        }
        JSONObject switchSpec = switchProps.get(handle);
        if (switchSpec != null) {
          PeachSwitch view = new PeachSwitch(context, takeNativeTouch, () -> canStartNativeInput.test(handle),
              checked -> containerEvents.send(handle, "switchChange", "{\"value\":" + checked + "}"));
          view.configure(switchSpec);
          return new Node(view, null);
        }
        PeachRefreshLayout.Props refresh = refreshProps.get(handle);
        if (refresh != null) {
          PeachRefreshLayout view = new PeachRefreshLayout(activity, context, handle, takeNativeTouch,
              () -> containerEvents.send(handle, "refresh", "{}"));
          view.configure(refresh);
          return new Node(view, view.content);
        }
        PeachSwipeRow.Props swipe = swipeRows.get(handle);
        if (swipe != null) {
          PeachSwipeRow row = new PeachSwipeRow(context, takeNativeTouch, this::activateSwipeRow,
              (event, payload) -> containerEvents.send(handle, event, payload));
          row.configure(swipe);
          return new Node(row, row.content);
        }
        Integer activation = menuTriggers.get(handle);
        if (activation != null) {
          PeachMenu.Trigger view = new PeachMenu.Trigger(context, takeLongPress, () -> canStartNativeInput.test(handle),
              () -> containerEvents.send(handle, "open", "{}"));
          view.configure(activation);
          return new Node(view, view);
        }
        KeyboardGesture gesture = keyboardGestures.get(handle);
        if (gesture != null) {
          PeachKeyboardGestureArea area = new PeachKeyboardGestureArea(context,
              ((PeachActivity) root.getContext())::keyboardSettles);
          gesture.apply(area);
          return new Node(area, area);
        }
        Box group = new Box(context);
        Node box = new Node(group, group);
        box.clip = group.clip;
        return box;
    }
  }

  void configureGPU(long handle) {
    putViewProperties(gpuCanvases, handle, true);
  }

  void configureDrawing(long handle, boolean attach) {
    if (attach) putViewProperties(drawings, handle, true);
    else removeViewProperties(drawings, handle);
    invalidateDrawing(handle);
  }

  void invalidateDrawing(long handle) {
    View view = view(handle);
    if (view instanceof PeachDrawing) ((PeachDrawing) view).pictureChanged();
  }

  private GPUCanvasHost createGPUCanvas(long handle, Context context) {
    PeachActivity activity = (PeachActivity) root.getContext();
    PeachTextureView view = new PeachTextureView(context);
    GPUCanvasHost host = new GPUCanvasHost(context, view, () -> core, handle);
    view.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
    view.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
      @Override public void onSurfaceTextureAvailable(SurfaceTexture texture, int width, int height) {
        Surface surface = new Surface(texture);
        try {
          activity.updateGPUSurface(handle, surface);
        } finally {
          surface.release();
        }
      }

      @Override public void onSurfaceTextureSizeChanged(SurfaceTexture texture, int width, int height) {}

      @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture texture) {
        return !activity.retireGPUSurface(handle, texture);
      }

      @Override public void onSurfaceTextureUpdated(SurfaceTexture texture) {}
    });
    host.addView(view, new FrameLayout.LayoutParams(
        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    return host;
  }

  // the GPU queued a frame for the node's TextureView
  void frameQueued(long handle) {
    Node node = nodes.get(handle);
    if (node == null) return;
    if (node.drawn != null) node.drawn.frameQueued();
    else if (node.view instanceof GPUCanvasHost) ((GPUCanvasHost) node.view).surface.frameQueued();
  }

  private int scrollFlags(long handle) {
    ScrollOptions options = scrollOptions.get(handle);
    return options == null ? 0 : options.flags;
  }

  private static int overScroll(boolean bounces) {
    return bounces ? View.OVER_SCROLL_IF_CONTENT_SCROLLS : View.OVER_SCROLL_NEVER;
  }

  private static int scrollX(Node node) {
    return node.sideways == null ? node.view.getScrollX() : node.sideways.getScrollX();
  }

  private boolean containsScroll(long handle, int axis) {
    Node node = nodes.get(handle);
    return node != null && (node.cssScroll & axis) != 0;
  }

  // HorizontalScrollView takes a drag from a sideways scroller inside it. as ViewPager does, leave
  // the drag to the one under the finger while that can move
  private boolean innerScrolls(ViewGroup view, float x, float y, int direction) {
    for (int i = view.getChildCount() - 1; i >= 0; i--) {
      View child = view.getChildAt(i);
      float childX = x + view.getScrollX() - child.getLeft(), childY = y + view.getScrollY() - child.getTop();
      if (child.getVisibility() != View.VISIBLE || childX < 0 || childY < 0
          || childX >= child.getWidth() || childY >= child.getHeight()) continue;
      if (child instanceof HorizontalScrollView && (child.canScrollHorizontally(direction)
          || (child instanceof ScrollIndicators && ((ScrollIndicators) child).contained()))) return true;
      if (child instanceof ViewGroup && innerScrolls((ViewGroup) child, childX, childY, direction)) return true;
    }
    return false;
  }

  private boolean scrollDisabled(long handle) {
    return (scrollFlags(handle) & SCROLL_DISABLED) != 0;
  }

  boolean isScrollDisabled(View view) {
    for (int i = 0; i < scrollOptions.size(); i++) {
      long handle = scrollOptions.keyAt(i);
      Node node = nodes.get(handle);
      if (node != null && node.view == view) return scrollDisabled(handle);
    }
    return false;
  }

  void stopScrollSeekForView(View view) {
    for (int i = 0, count = scrollSeeks.size(); i < count; i++) {
      ScrollSeek seek = scrollSeeks.get(i);
      if (seek.node.view == view && seek.node.seek == seek) {
        seek.stop(true);
        return;
      }
    }
  }

  private void activateSwipeRow(PeachSwipeRow row) {
    if (activeSwipeRow != null && activeSwipeRow != row) activeSwipeRow.close();
    activeSwipeRow = row;
  }

  private void scrollChanged(long node, int x, int y) {
    if (followedScroll != null && followedScroll.handle == node) return;
    Node mounted = nodes.get(node);
    if (mounted == null) return;
    // pre-draw puts the view at the page's new offset, so one it passes on the way is never the page's
    if (mounted.cssScroll != 0 && mounted.pendingInitialScroll) return;
    if (mounted.sideways != null) {
      x = mounted.sideways.getScrollX();
      y = mounted.view.getScrollY();
    }
    // Android can call onScrollChanged twice for the same step of a fling.
    if (mounted.reportedX == x && mounted.reportedY == y) return;
    mounted.reportedX = x;
    mounted.reportedY = y;
    if (activeSwipeRow != null) {
      activeSwipeRow.close();
      activeSwipeRow = null;
    }
    scrollListener.moved(node, x, y);
  }

  void configureScroll(long handle, int flags, double decelerationRate,
      double snapInterval, double[] snapOffsets) {
    touched.add(handle);
    if (snapOffsets == null) {
      scrollOptions.remove(handle);
      return;
    }
    ScrollOptions options = new ScrollOptions(flags, decelerationRate, snapInterval, snapOffsets);
    scrollOptions.put(handle, options);
    Node node = nodes.get(handle);
    if (node != null && node.view instanceof NativeScrollView)
      applyScrollOptions((NativeScrollView) node.view, options);
  }

  private void applyScrollOptions(NativeScrollView view, ScrollOptions options) {
    ArrayList<Integer> offsets = null;
    if (options.snapOffsets.length != 0) {
      offsets = new ArrayList<>(options.snapOffsets.length);
      for (double dp : options.snapOffsets) offsets.add((int) (dp * metrics.density));
    }
    view.setScrollEnabled((options.flags & SCROLL_DISABLED) == 0);
    view.setPagingEnabled((options.flags & SCROLL_PAGING) != 0 || options.snapInterval > 0 || offsets != null);
    view.setDecelerationRate(options.decelerationRate);
    view.setSnapInterval((int) (options.snapInterval * metrics.density));
    view.setSnapOffsets(offsets);
    view.setSnapToStart((options.flags & SCROLL_NO_SNAP_TO_START) == 0);
    view.setSnapToEnd((options.flags & SCROLL_NO_SNAP_TO_END) == 0);
    view.setDisableIntervalMomentum((options.flags & SCROLL_DISABLE_INTERVAL_MOMENTUM) != 0);
  }

  void commandScroll(long handle, int command, double x, double y, boolean animated) {
    // the origin is independent of the new content size. let a replacement list lay out there,
    // then check the destination again after any anchors have moved the scroll view.
    if (command == 0 && !animated && x == 0 && y == 0 && scrollCommands.isEmpty()) {
      Node node = nodes.get(handle);
      if (node != null && node.view instanceof PlainScroll && node.cssScroll == 0) {
        beginScrollCommand(node);
        jump(node.view, 0, 0);
      }
    }
    scrollCommands.add(new ScrollCommand(handle, command, x, y, animated));
  }

  private void beginScrollCommand(Node node) {
    stopScrollSeek(node.handle);
    node.scrollUserActive = false;
    node.scrollSampleTime = 0;
    node.scrollMountTravelX = 0;
    node.scrollMountTravelY = 0;
  }

  private static void jump(View view, int x, int y) {
    view.scrollTo(x, y);
    if (view instanceof PlainScroll && ((PlainScroll) view).motion().coasting)
      ((PlainScroll) view).stopCoast();
  }

  int recordScrollPhase(long handle, int phase, int x, int y, long time, float[] outVelocity) {
    Node node = nodes.get(handle);
    if (node == null) return PeachActivity.SCROLL_SOURCE_PROGRAMMATIC;
    if (node.drawn != null && phase == PeachActivity.SCROLL_MOVED) node.drawn.position(x, y);
    int source = PeachActivity.SCROLL_SOURCE_PROGRAMMATIC;
    if (node.applyingScrollAnchor) {
      source = PeachActivity.SCROLL_SOURCE_LAYOUT;
    } else if (phase == PeachActivity.SCROLL_DRAG_BEGAN || phase == PeachActivity.SCROLL_MOMENTUM_BEGAN) {
      node.scrollUserActive = true;
      node.scrollSampleTime = time;
      node.scrollSampleX = x;
      node.scrollSampleY = y;
      node.scrollMountTravelX = 0;
      node.scrollMountTravelY = 0;
      source = PeachActivity.SCROLL_SOURCE_USER;
    } else if (phase == PeachActivity.SCROLL_DRAG_ENDED || phase == PeachActivity.SCROLL_MOMENTUM_ENDED) {
      if (node.scrollUserActive) source = PeachActivity.SCROLL_SOURCE_USER;
      node.scrollUserActive = false;
      node.scrollSampleTime = 0;
      node.scrollMountTravelX = 0;
      node.scrollMountTravelY = 0;
    } else if (phase == PeachActivity.SCROLL_MOVED && node.scrollUserActive) {
      int dx = x - node.scrollSampleX - node.scrollMountTravelX;
      int dy = y - node.scrollSampleY - node.scrollMountTravelY;
      node.scrollMountTravelX = 0;
      node.scrollMountTravelY = 0;
      if (outVelocity != null && node.scrollSampleTime > 0) {
        float dt = Math.max(8L, time - node.scrollSampleTime) / 1000f;
        int vw = Math.max(1, node.view.getWidth());
        int vh = Math.max(1, node.view.getHeight());
        outVelocity[0] = Math.max(-vw, Math.min(vw, dx)) / dt;
        outVelocity[1] = Math.max(-vh, Math.min(vh, dy)) / dt;
      }
      node.scrollSampleTime = time;
      node.scrollSampleX = x;
      node.scrollSampleY = y;
      source = PeachActivity.SCROLL_SOURCE_USER;
    } else if (phase == PeachActivity.SCROLL_MOVED && node.cssScroll != 0 && !node.coasting()) {
      // keyboard and accessibility scrolls have no touch phase
      source = PeachActivity.SCROLL_SOURCE_USER;
    }
    if (phase == PeachActivity.SCROLL_MOMENTUM_BEGAN) {
      node.coastTime = time;
      node.coastPosition = node.view instanceof HorizontalScrollView ? x : y;
      node.coastVelocity = 0;
    } else if (phase == PeachActivity.SCROLL_MOMENTUM_ENDED || phase == PeachActivity.SCROLL_DRAG_BEGAN) {
      node.coastTime = 0;
      node.coastVelocity = 0;
    } else if (phase == PeachActivity.SCROLL_MOVED && node.coastTime > 0 && time > node.coastTime) {
      int position = node.view instanceof HorizontalScrollView ? x : y;
      node.coastVelocity = 1000.0 * (position - node.coastPosition) / Math.max(8, time - node.coastTime);
      node.coastTime = time;
      node.coastPosition = position;
    }
    return source;
  }

  int scrollEnd(long handle) {
    Node node = nodes.get(handle);
    return node == null ? 0 : scrollEnd(node);
  }

  private static int scrollEnd(Node node) {
    View view = node.view;
    return Math.max(0, view instanceof HorizontalScrollView
        ? node.children.getWidth() - view.getWidth() + view.getPaddingLeft() + view.getPaddingRight()
        : node.children.getHeight() - view.getHeight() + view.getPaddingTop() + view.getPaddingBottom());
  }

  private static int scrollPosition(Node node) {
    return node.view instanceof HorizontalScrollView ? node.view.getScrollX() : node.view.getScrollY();
  }

  boolean joinScrollEnd(long handle, double rest, double travel, double velocity) {
    Node node = nodes.get(handle);
    if (node == null) return false;
    ScrollOptions options = scrollOptions.get(handle);
    if (options != null && ((options.flags & SCROLL_PAGING) != 0
        || options.snapInterval > 0 || options.snapOffsets.length != 0)) return false;
    PeachActivity activity = (PeachActivity) root.getContext();
    if (!activity.scrollJoinsEnd(handle, rest / metrics.density, travel)) return false;
    startScrollSeek(handle, node, velocity);
    return true;
  }

  private void startScrollSeek(long handle, Node node, double velocity) {
    if (node.seek != null) return;
    PeachActivity activity = (PeachActivity) root.getContext();
    ScrollSeek seek = new ScrollSeek(handle, node, activity);
    node.seek = seek;
    if (node.view instanceof NativeScrollView)
      ((NativeScrollView) node.view).stopScrollAnimation();
    activity.scrollSeek(handle, velocity / metrics.density);
    scrollSeeks.add(seek);
    activity.requestFrame();
  }

  boolean stepScrollSeeks() {
    // scroll reports can synchronously mount views and cancel or start seeks.
    for (int i = 0, count = scrollSeeks.size(); i < count; i++) {
      ScrollSeek seek = scrollSeeks.get(i);
      if (seek.node.seek == seek) seek.step();
    }
    scrollSeeks.removeIf(seek -> seek.node.seek != seek);
    return !scrollSeeks.isEmpty();
  }

  void stopScrollSeek(long handle) {
    Node node = nodes.get(handle);
    if (node != null && node.seek != null) node.seek.stop(true);
  }

  private boolean applyScrollCommands() {
    root.getViewTreeObserver().removeOnPreDrawListener(applyScrollCommands);
    for (int i = 0; i < scrollAnchors.size(); i++) {
      Node node = scrollAnchors.valueAt(i);
      if (nodes.get(scrollAnchors.keyAt(i)) == node) applyScrollAnchor(node);
    }
    scrollAnchors.clear();
    boolean jumps = false, missingRows = false;
    for (ScrollCommand command : scrollCommands) {
      Node node = nodes.get(command.handle);
      if (node == null || !(node.view instanceof ScrollIndicators)) continue;
      if (command.command == FLASH_SCROLL_INDICATORS) {
        ((ScrollIndicators) node.view).flash();
        continue;
      }
      if (command.command == SEEK_SCROLL_END && node.cssScroll == 0) {
        startScrollSeek(command.handle, node, node.coastVelocity);
        continue;
      }
      boolean end = command.command == SCROLL_TO_END || command.command == SEEK_SCROLL_END;
      beginScrollCommand(node);
      if (command.animated && node.view instanceof PlainScroll) {
        ((PlainScroll) node.view).motion().animate(node.view);
        if (node.sideways != null) ((PlainScroll) node.sideways).motion().animate(node.sideways);
      }
      HorizontalScrollView horizontal = node.view instanceof HorizontalScrollView
          ? (HorizontalScrollView) node.view : node.sideways;
      if (horizontal != null) {
        int x = end ? node.children.getWidth() : pixels(command.x);
        jumps |= !command.animated && Math.abs(x - horizontal.getScrollX()) > horizontal.getWidth() / 2;
        if (command.animated) horizontal.smoothScrollTo(x, 0);
        else jump(horizontal, x, 0);
      }
      if (node.view instanceof ScrollView) {
        ScrollView scroll = (ScrollView) node.view;
        int y = end ? node.children.getHeight() : pixels(command.y);
        jumps |= !command.animated && Math.abs(y - scroll.getScrollY()) > scroll.getHeight() / 2;
        if (command.animated) scroll.smoothScrollTo(0, y);
        else jump(scroll, 0, y);
      }
      if (!command.animated) missingRows |= scrollNeedsRefill(core, command.handle);
    }
    scrollCommands.clear();
    // what a jump lands on may have no views yet, so the next frame makes them and is drawn in place of
    // this one. the second of two jumps is drawn, or a page that jumps at every frame would stand still
    heldDraw = !heldDraw && (missingRows || (jumps && publishedState[FAR_REVISION] != 0));
    return !heldDraw;
  }

  private void applyScrollAnchor(Node node) {
    int delta = node.scrollShift - node.appliedScrollShift;
    node.appliedScrollShift = node.scrollShift;
    boolean initial = node.pendingInitialScroll;
    node.pendingInitialScroll = false;
    if (!initial && delta == 0) return;
    View view = node.view;
    boolean horizontal = view instanceof HorizontalScrollView;
    if (node.cssScroll != 0) {
      // the core already holds this offset, and reporting it back would round it
      int beforeX = scrollX(node);
      int beforeY = view.getScrollY();
      followedScroll = node;
      node.reportedX = node.initialScrollX;
      node.reportedY = node.initialScrollY;
      if (node.sideways != null) {
        node.sideways.scrollTo(node.initialScrollX, 0);
        ((ScrollIndicators) node.sideways).stopCoast();
      }
      view.scrollTo(node.sideways == null ? node.initialScrollX : 0, node.initialScrollY);
      ((ScrollIndicators) view).stopCoast();
      followedScroll = null;
      node.scrollMountTravelX += scrollX(node) - beforeX;
      node.scrollMountTravelY += view.getScrollY() - beforeY;
      if (node.drawn != null) node.drawn.position(scrollX(node), view.getScrollY());
      return;
    }
    int x = initial ? node.initialScrollX : view.getScrollX();
    int y = initial ? node.initialScrollY : view.getScrollY();
    int adjustedX = horizontal ? node.scrollAnchorOffset + delta : x;
    int adjustedY = horizontal ? y : node.scrollAnchorOffset + delta;
    boolean toStart = !initial && node.scrollAnchorThreshold >= 0
        && node.scrollAnchorOffset <= node.scrollAnchorThreshold;
    int beforeX = view.getScrollX();
    int beforeY = view.getScrollY();
    node.applyingScrollAnchor = true;
    try {
      if (view instanceof NativeScrollView) {
        NativeScrollView scroll = (NativeScrollView) view;
        scroll.scrollToPreservingMomentum(adjustedX, adjustedY);
        if (toStart) scroll.reactSmoothScrollTo(0, 0);
      } else {
        view.scrollTo(adjustedX, adjustedY);
        if (toStart) {
          if (horizontal) ((HorizontalScrollView) view).smoothScrollTo(0, 0);
          else ((ScrollView) view).smoothScrollTo(0, 0);
        }
      }
    } finally {
      node.applyingScrollAnchor = false;
    }
    node.scrollMountTravelX += view.getScrollX() - beforeX;
    node.scrollMountTravelY += view.getScrollY() - beforeY;
  }

  void configureInput(long handle, String json) {
    try {
      JSONObject props = new JSONObject(json);
      putViewProperties(inputProps, handle, props);
      Node node = nodes.get(handle);
      if (node != null && node.view instanceof PeachEditText)
        ((PeachEditText) node.view).configure(props);
    } catch (JSONException exception) {
      throw new IllegalArgumentException("Invalid Android text input props", exception);
    }
  }

  void configureDateInput(long handle, byte[] bytes) {
    PeachContainerRecord record = new PeachContainerRecord(bytes);
    View view = view(handle);
    if (record.flag()) {
      PeachDOMDateInput.Props props = new PeachDOMDateInput.Props(record);
      putViewProperties(dateInputProps, handle, props);
      if (view instanceof PeachDOMDateInput) ((PeachDOMDateInput) view).configure(props);
    } else {
      removeViewProperties(dateInputProps, handle);
      if (view instanceof PeachDOMDateInput) ((PeachDOMDateInput) view).close();
    }
  }

  void configureRangeInput(long handle, byte[] bytes) {
    PeachContainerRecord record = new PeachContainerRecord(bytes);
    View view = view(handle);
    if (record.flag()) {
      PeachDOMRangeInput.Props props = new PeachDOMRangeInput.Props(record);
      putViewProperties(rangeInputProps, handle, props);
      if (view instanceof PeachDOMRangeInput) ((PeachDOMRangeInput) view).configure(props);
    } else removeViewProperties(rangeInputProps, handle);
  }

  void configureCheckable(long handle, byte[] bytes) {
    PeachContainerRecord record = new PeachContainerRecord(bytes);
    if (record.flag()) {
      PeachDOMCheckable.Props props = new PeachDOMCheckable.Props(record);
      putViewProperties(checkableProps, handle, props);
      View view = view(handle);
      if (view instanceof CompoundButton && PeachDOMCheckable.shows(view, props))
        PeachDOMCheckable.configure((CompoundButton) view, props);
    } else removeViewProperties(checkableProps, handle);
  }

  void configureSelect(long handle, byte[] bytes) {
    PeachContainerRecord record = new PeachContainerRecord(bytes);
    View view = view(handle);
    if (record.flag()) {
      PeachDOMSelect.Props props = new PeachDOMSelect.Props(record);
      putViewProperties(selectProps, handle, props);
      if (view instanceof PeachDOMSelect) ((PeachDOMSelect) view).configure(props);
    } else {
      removeViewProperties(selectProps, handle);
      if (view instanceof PeachDOMSelect) ((PeachDOMSelect) view).close();
    }
  }

  void commandInput(long handle, String name, String json) {
    try {
      JSONArray arguments = new JSONArray(json);
      Node node = nodes.get(handle);
      if (node != null && node.view instanceof PeachEditText) {
        applyInputCommand((PeachEditText) node.view, name, arguments);
      } else {
        ArrayList<InputCommand> pending = inputCommands.get(handle);
        if (pending == null) {
          pending = new ArrayList<>();
          inputCommands.put(handle, pending);
        }
        pending.add(new InputCommand(name, arguments));
      }
    } catch (JSONException exception) {
      throw new IllegalArgumentException("Invalid Android text input command", exception);
    }
  }

  private void applyInputCommand(PeachEditText field, String name, JSONArray arguments) {
    if (!field.isDOMInput() || (!"focus".equals(name) && !"blur".equals(name))) {
      field.command(name, arguments);
      return;
    }
    if ("focus".equals(name)) domFocusTarget = field;
    else {
      if (domFocusTarget == field) domFocusTarget = null;
      if (field.hasFocus()) domBlurTarget = field;
    }
    root.removeCallbacks(applyDOMFocus);
    root.post(applyDOMFocus);
  }

  private void applyDOMFocus() {
    PeachEditText focus = domFocusTarget;
    PeachEditText blur = domBlurTarget;
    domFocusTarget = null;
    domBlurTarget = null;
    applyingDOMFocus = true;
    try {
      if (focus != null && focus.isAttachedToWindow() && focus.isEnabled()) {
        if (!focus.hasFocus()) focus.focusInput();
      } else if (blur != null && blur.hasFocus()) {
        root.setFocusableInTouchMode(true);
        root.requestFocus();
        blur.blurInput();
      }
    } finally {
      applyingDOMFocus = false;
    }
  }

  // the page's ::placeholder color, null while no rule of it applies
  void showPlaceholderColor(long handle, Integer color) {
    if (color == null) placeholderColors.remove(handle);
    else placeholderColors.put(handle, color);
    View view = view(handle);
    if (view instanceof PeachEditText && ((PeachEditText) view).isDOMInput())
      ((PeachEditText) view).setPlaceholderColor(color);
  }

  void releaseInput(long handle) {
    removeViewProperties(inputProps, handle);
    placeholderColors.remove(handle);
    inputCommands.remove(handle);
  }

  void configureKeyboardGesture(long handle, boolean show, boolean dismiss,
      boolean followsFinger, boolean boxNone, double offset) {
    KeyboardGesture props = new KeyboardGesture(show, dismiss, followsFinger, boxNone, offset);
    putViewProperties(keyboardGestures, handle, props);
    Node node = nodes.get(handle);
    if (node != null && node.view instanceof PeachKeyboardGestureArea)
      props.apply((PeachKeyboardGestureArea) node.view);
  }

  void configureRefresh(long handle, byte[] bytes) {
    PeachRefreshLayout.Props props = new PeachRefreshLayout.Props(bytes);
    putViewProperties(refreshProps, handle, props);
    Node node = nodes.get(handle);
    if (node != null && node.view instanceof PeachRefreshLayout)
      ((PeachRefreshLayout) node.view).configure(props);
  }

  void configureMenuTrigger(long handle, int activation) {
    putViewProperties(menuTriggers, handle, activation);
    View view = view(handle);
    if (view instanceof PeachMenu.Trigger) ((PeachMenu.Trigger) view).configure(activation);
  }

  void configureContextMenu(long owner, long trigger, boolean enabled) {
    if (enabled) putViewProperties(contextMenus, trigger, owner);
    else {
      if (contextMenus.get(trigger, 0L) != owner) return;
      removeViewProperties(contextMenus, trigger);
    }
    View anchor = view(trigger);
    if (anchor != null) setContextMenuAction(anchor, trigger, enabled ? owner : 0);
  }

  boolean hasContextMenus() { return contextMenus.size() != 0; }

  private void setContextMenuAction(View anchor, long trigger, long owner) {
    AccessibilityActionCompat action = AccessibilityActionCompat.ACTION_LONG_CLICK;
    if (owner == 0) ViewCompat.removeAccessibilityAction(anchor, action.getId());
    else ViewCompat.replaceAccessibilityAction(anchor, action, null, (view, args) -> {
      openContextMenu(owner, trigger);
      return true;
    });
  }

  private void openContextMenu(long owner, long trigger) {
    containerEvents.send(owner, "open", "{\"trigger\":" + trigger + "}");
  }

  void beginContextPress(long[] path, MotionEvent event) {
    for (long trigger : path) {
      // a long press in a field selects its text
      if (view(trigger) instanceof PeachEditText) return;
      long owner = contextMenus.get(trigger, 0L);
      if (owner == 0) continue;
      View anchor = view(trigger);
      if (anchor == null) continue;
      contextPress.begin(anchor, down -> {
        if (contextMenus.get(trigger, 0L) == owner && view(trigger) == anchor) {
          takeLongPress.accept(root, down);
          openContextMenu(owner, trigger);
        }
      }, event);
      return;
    }
  }

  void updateContextPress(MotionEvent event) { contextPress.touch(event); }

  void cancelContextPress() { contextPress.cancel(); }

  void configureProgress(long handle, byte[] bytes) {
    PeachProgressBar.Props props = new PeachProgressBar.Props(bytes);
    putViewProperties(progressProps, handle, props);
    View view = view(handle);
    if (view instanceof PeachProgressBar) ((PeachProgressBar) view).configure(props);
  }

  void configureSwitch(long handle, String json) {
    if (json == null) {
      removeViewProperties(switchProps, handle);
      return;
    }
    try {
      JSONObject props = new JSONObject(json);
      putViewProperties(switchProps, handle, props);
      View view = view(handle);
      if (view instanceof PeachSwitch) ((PeachSwitch) view).configure(props);
    } catch (JSONException exception) {
      throw new IllegalArgumentException("Invalid Android switch properties", exception);
    }
  }

  void configurePager(long handle, byte[] bytes) {
    PeachPager.Props props = new PeachPager.Props(bytes);
    putViewProperties(pagerProps, handle, props);
    View view = view(handle);
    if (view instanceof PeachPager) ((PeachPager) view).configure(props);
  }

  void commandPager(long handle, String name, String json) {
    if (pagerProps.get(handle) == null) return;
    try {
      JSONObject payload = new JSONObject(json);
      Consumer<PeachPager> command;
      if ("setScrollEnabledImperatively".equals(name)) {
        boolean enabled = payload.getBoolean("value");
        command = pager -> pager.setScrollEnabled(enabled);
      } else {
        int index = payload.getInt("value");
        command = pager -> pager.setPage(index, "setPage".equals(name));
      }
      ArrayList<Consumer<PeachPager>> commands = pagerCommands.get(handle);
      if (commands == null) {
        commands = new ArrayList<>();
        pagerCommands.put(handle, commands);
      }
      commands.add(command);
    } catch (JSONException exception) {
      throw new IllegalArgumentException("Invalid Android pager command", exception);
    }
  }

  void configureTabs(long handle, byte[] bytes) {
    putViewProperties(tabsProps, handle, new PeachTabs.Props(bytes));
    dirtyTabs.put(handle, true);
  }

  void configureScrollMarker(long handle) { putViewProperties(scrollMarkers, handle, true); }

  void configureReservedRegions(long handle) { putViewProperties(reservedRegions, handle, true); }

  void configureCamera(long handle, byte[] bytes) {
    CameraProps props = new CameraProps(bytes);
    putViewProperties(cameraProps, handle, props);
    View view = view(handle);
    if (view instanceof CameraView) ((CameraView) view).configure(props);
  }

  void cameraCommand(long handle, String command, String json) {
    try {
      JSONObject args = new JSONObject(json);
      int requestId = args.getInt("requestId");
      View view = view(handle);
      if (view instanceof CameraView) {
        CameraView camera = (CameraView) view;
        switch (command) {
          case "takePicture":
            camera.takePicture(requestId, args.getDouble("quality"), args.getBoolean("base64"));
            break;
          case "startRecording":
            camera.startRecording(requestId, args.getBoolean("audio"));
            break;
          case "stopRecording":
            camera.stopRecording(requestId);
            break;
          default:
            throw new IllegalArgumentException("Unknown camera command " + command);
        }
      } else {
        containerEvents.send(handle, command.equals("takePicture") ? "onNativeCameraPicture" : "onNativeCameraRecording",
            "{\"requestId\":" + requestId + ",\"error\":\"E_CAMERA_NOT_READY: Camera is not mounted\"}");
      }
    } catch (JSONException exception) {
      throw new IllegalArgumentException("Invalid Android camera capture arguments", exception);
    }
  }

  void configureToolbar(long handle, byte[] bytes) {
    PeachStackToolbar.Props props = new PeachStackToolbar.Props(bytes);
    putViewProperties(toolbarProps, handle, props);
    View view = view(handle);
    if (view instanceof PeachStackToolbar) ((PeachStackToolbar) view).configure(props);
  }

  void configureWebView(long handle, byte[] bytes) {
    PeachWebView.Props props = new PeachWebView.Props(bytes);
    putViewProperties(webViewProps, handle, props);
    View view = view(handle);
    if (view instanceof WebViewHost) ((WebViewHost) view).content.configure(props);
  }

  void commandWebView(long handle, String command, String json) {
    View view = view(handle);
    if (!(view instanceof WebViewHost)) return;
    try {
      ((WebViewHost) view).content.command(command, new JSONArray(json));
    } catch (JSONException exception) {
      throw new IllegalArgumentException("Invalid Android WebView command", exception);
    }
  }

  void closeWebViews() {
    for (int i = 0; i < webViewProps.size(); i++) {
      View view = view(webViewProps.keyAt(i));
      if (view instanceof WebViewHost) ((WebViewHost) view).content.close();
    }
  }

  void configureVideo(long handle, byte[] bytes) {
    VideoProps props = new VideoProps(bytes);
    putViewProperties(videoProps, handle, props);
    View view = view(handle);
    if (view instanceof VideoView) ((VideoView) view).configure(props);
  }

  void configureMap(long handle, byte[] bytes) {
    MapProps props = new MapProps(bytes);
    putViewProperties(mapProps, handle, props);
    View view = view(handle);
    if (view instanceof MapHost) ((MapHost) view).configure(props);
  }

  void closeMapViews() {
    for (int i = 0; i < mapProps.size(); i++) {
      View view = view(mapProps.keyAt(i));
      if (view instanceof MapHost) ((MapHost) view).close();
    }
  }

  void closeVideoViews() {
    for (int i = 0; i < videoProps.size(); i++) {
      View view = view(videoProps.keyAt(i));
      if (view instanceof VideoView) ((VideoView) view).close();
    }
  }

  void closeCameraViews() {
    for (int i = 0; i < cameraProps.size(); i++) {
      View view = view(cameraProps.keyAt(i));
      if (view instanceof CameraView) ((CameraView) view).close();
    }
  }

  // the state the core reports for a button element (peach_system_button), 0 once the page draws it
  void showSystemButton(long handle, int state, float x, float y) {
    if (state == 0) {
      removeViewProperties(systemButtons, handle);
      return;
    }
    putViewProperties(systemButtons, handle, state);
    pressX = x;
    pressY = y;
  }

  // android's button behind the element's content
  private ViewFeedback systemButton(Node node, int state) {
    View view = node.view;
    if (node.systemButton == null || node.systemButtonRevision != appearanceRevision) {
      node.systemButtonRevision = appearanceRevision;
      // tonal: a page that sets only its text color stays readable on it
      MaterialButton button = new MaterialButton(PeachTabs.materialContext(appearanceContext(node.interfaceStyle)), null,
          com.google.android.material.R.attr.materialButtonTonalStyle);
      button.setInsetTop(0);
      button.setInsetBottom(0);
      node.systemButton = new ViewFeedback(button.getBackground(), null);
    }
    boolean pressed = (state & SYSTEM_BUTTON_PRESSED) != 0;
    if (pressed && !view.isPressed()) {
      int[] origin = new int[2];
      view.getLocationOnScreen(origin);
      view.drawableHotspotChanged(pressX - origin[0], pressY - origin[1]);
    }
    view.setEnabled((state & SYSTEM_BUTTON_DISABLED) == 0);
    view.setPressed(pressed);
    return node.systemButton;
  }

  void configureViewFeedback(long handle, String json) {
    try {
      touched.add(handle);
      JSONObject props = new JSONObject(json);
      JSONObject background = props.optJSONObject("background");
      JSONObject foreground = props.optJSONObject("foreground");
      if (background == null && foreground == null) {
        removeViewProperties(feedback, handle);
        View view = view(handle);
        if (view != null) {
          view.setBackground(null);
          view.setForeground(null);
        }
      } else {
        PeachActivity activity = (PeachActivity) root.getContext();
        putViewProperties(feedback, handle, new ViewFeedback(
            activity.createViewDrawable(background), activity.createViewDrawable(foreground)));
      }
    } catch (JSONException exception) {
      throw new IllegalArgumentException("Invalid Android drawable properties", exception);
    }
  }

  void configureCompose(long handle, byte[] bytes) {
    Map<String, Object> props = new PeachContainerRecord(bytes).properties();
    putViewProperties(composeProps, handle, props);
    View view = view(handle);
    if (view instanceof ComposeView) ((ComposeView) view).configure(props);
  }

  void configureKotlinSource(long handle, byte[] bytes) {
    KotlinSourceProps props = new KotlinSourceProps(bytes);
    putViewProperties(kotlinSourceProps, handle, props);
    View view = view(handle);
    if (view instanceof KotlinSourceView) ((KotlinSourceView) view).configure(props);
  }

  void configureEffect(long handle, String kind, byte[] props) {
    putViewProperties(effects, handle, new EffectProps(kind, props));
    Node node = nodes.get(handle);
    if (node != null && node.effect != null) node.effect.update.accept(props);
  }

  void closeComposeViews() {
    for (int i = 0; i < composeProps.size(); i++) {
      Node node = nodes.get(composeProps.keyAt(i));
      if (node != null && node.view instanceof ComposeView) {
        detach(node);
        ((ComposeView) node.view).dispose();
      }
    }
  }

  void closeKotlinSourceViews() {
    for (int i = 0; i < kotlinSourceProps.size(); i++) {
      Node node = nodes.get(kotlinSourceProps.keyAt(i));
      if (node != null && node.view instanceof KotlinSourceView) {
        detach(node);
        ((KotlinSourceView) node.view).dispose();
      }
    }
  }

  void configureSheet(long handle, byte[] bytes) {
    putViewProperties(sheetProps, handle, new PeachBottomSheet.Props(bytes));
    dirtySheets.put(handle, true);
  }

  void configureSwipeRow(long handle, byte[] bytes) {
    PeachSwipeRow.Props props = new PeachSwipeRow.Props(bytes);
    putViewProperties(swipeRows, handle, props);
    View view = view(handle);
    if (view instanceof PeachSwipeRow) ((PeachSwipeRow) view).configure(props);
  }

  // tooltip_record.h: the text, or absent to remove it
  void configureTooltip(long handle, byte[] bytes) {
    String text = new PeachContainerRecord(bytes).string("");
    if (text.isEmpty()) removeViewProperties(tooltipText, handle);
    else putViewProperties(tooltipText, handle, text);
    View view = view(handle);
    if (view != null) TooltipCompat.setTooltipText(view, tooltipText.get(handle));
  }

  void configureDOMPresentation(long handle, byte[] bytes) {
    putViewProperties(domPresentationProps, handle, new PeachDOMPresentation.Props(bytes));
    dirtyDOMPresentations.put(handle, true);
  }

  void closePresentations() {
    for (int i = 0; i < sheetProps.size(); i++) {
      View view = view(sheetProps.keyAt(i));
      if (view instanceof PeachBottomSheet) ((PeachBottomSheet) view).close();
    }
    for (int i = 0; i < domPresentationProps.size(); i++) {
      View view = view(domPresentationProps.keyAt(i));
      if (view instanceof PeachDOMPresentation) ((PeachDOMPresentation) view).close();
    }
  }

  void configureStack(long handle, long[] screens, long[] leaving, boolean active, long[] animations) {
    putViewProperties(stacks, handle, new StackScreens(screens, leaving, active, animations));
    View stack = view(handle);
    if (stack instanceof PeachStack) {
      ((PeachStack) stack).configure(screens, leaving, active, animations);
      dirtyStacks.put(handle, true);
    }
  }

  View view(long handle) {
    Node node = nodes.get(handle);
    return node == null ? null : node.view;
  }

  double[] pagerPageOffset(long handle) {
    Node node = nodes.get(handle);
    return node == null || node.pagerParent == null ? null : node.pagerParent.pageOffset(node.view);
  }

  private void detach(Node node) {
    // a focused field leaving takes its keyboard with it, unless the update focused another field
    if (node.view.findFocus() instanceof PeachEditText) root.post(() -> {
      if (root.findFocus() instanceof PeachEditText) return;
      InputMethodManager ime = root.getContext().getSystemService(InputMethodManager.class);
      if (ime != null) ime.hideSoftInputFromWindow(root.getWindowToken(), 0);
    });
    if (node.seek != null) node.seek.stop(false);
    node.pagerParent = null;
    if (node.stackParent != null) node.stackParent.forget(node.view);
    node.stackParent = null;
    if (node.foreignParent != null) {
      node.foreignParent.removeChild(node.view);
      node.foreignParent = null;
    } else if (node.composeParent != null) {
      node.composeParent.remove((ComposeView) node.view);
      node.composeParent = null;
    } else if (node.view.getParent() instanceof ViewGroup) {
      ((ViewGroup) node.view.getParent()).removeView(node.view);
    }
  }

  private void unmount(Node node) {
    View view = node.view;
    if (view == activeSwipeRow) activeSwipeRow = null;
    if (view instanceof PeachStack) ((PeachStack) view).remove();
    if (view instanceof PeachBottomSheet) ((PeachBottomSheet) view).close();
    if (view instanceof PeachDOMPresentation) ((PeachDOMPresentation) view).close();
    if (view instanceof WebViewHost) ((WebViewHost) view).content.close();
    if (view instanceof VideoView) ((VideoView) view).close();
    if (node.image != 0 && view instanceof ImageView) {
      node.image = 0;
      clearImage((ImageView) view);
    }
    detach(node);
    if (view instanceof ComposeView) ((ComposeView) view).dispose();
    if (view instanceof KotlinSourceView) ((KotlinSourceView) view).dispose();
    if (view instanceof CameraView) ((CameraView) view).dispose();
    if (view instanceof ReservedRegionsView) ((ReservedRegionsView) view).dispose.run();
  }

  private void node(long handle, long parentHandle, int kind, boolean horizontal, int cssScroll,
                    int accessibility, boolean accessibilityChanged, int interfaceStyle,
                    double x, double y, double width, double height, float opacity, float[] ink,
                    int background, int foreground, float fontSize, int fontWeight, boolean clips,
                    int image, boolean pixelated, boolean imageRepeat, float[] imageRects,
                    float[] transform, long backgroundRevision,
                    double scrollShift, double scrollAnchorThreshold,
                    double scrollX, double scrollY, long inlineTextRevision, float[] radii,
                    float outlineWidth, float outlineOffset, int outlineColor, int outlineStyle,
                    boolean drawn, boolean hidden, double contentWidth, double contentHeight, int index,
                    boolean partialPublish) {
    // a replaced view has none of its unchanged children to place this one among, and a full pass follows
    if (partialPublish && needsFullPublish) return;
    boolean css = cssScroll != 0;
    Node parent = nodes.get(parentHandle);
    // a partial pass leaves unchanged parents at their earlier revision
    if (parentHandle != 0 && (parent == null || (!partialPublish && parent.revision != revision))) {
      if (partialPublish && nodes.get(handle) != null) needsFullPublish = true;
      return;
    }
    if (interfaceStyle == INTERFACE_INHERIT && parent != null) interfaceStyle = parent.interfaceStyle;
    ComposeView composeParent = parent != null && parent.view instanceof ComposeView
        ? (ComposeView) parent.view : null;
    PeachPager pagerParent = parent != null && parent.view instanceof PeachPager
        ? (PeachPager) parent.view : null;
    PeachStack stackParent = parent != null && parent.view instanceof PeachStack
        ? (PeachStack) parent.view : null;
    KotlinSourceView foreignParent = parent != null && parent.view instanceof KotlinSourceView
        && ((KotlinSourceView) parent.view).placesChildren() ? (KotlinSourceView) parent.view : null;
    FrameLayout container = parent == null ? root : parent.children;
    if (container == null && composeParent == null && pagerParent == null && stackParent == null
        && foreignParent == null) {
      if (partialPublish && nodes.get(handle) != null) needsFullPublish = true;
      return;
    }
    Node node = nodes.get(handle);
    JSONObject input = inputProps.get(handle);
    boolean wasInput = node != null && node.view instanceof PeachEditText;
    boolean newInput = input != null && !wasInput;
    boolean releasedInput = input == null && wasInput;
    int scroll = kind == SCROLL ? scrollFlags(handle) : 0;
    boolean changeAxis = node != null && (css != (node.cssScroll != 0)
        || ((cssScroll ^ node.cssScroll) & CSS_SCROLL_BOTH) != 0
        || (kind == SCROLL && horizontal != (node.view instanceof HorizontalScrollView)));
    boolean appearanceChanged = node != null && node.interfaceStyle != interfaceStyle;
    boolean replace = node == null || newInput || releasedInput || changeAxis || appearanceChanged;
    boolean inline = inlineTextRevision != 0 && !accessibilityEnabled;
    if (kind == TEXT && node != null) {
      if (!inline && node.view instanceof PeachText.InlineLabel) replace = true;
      if ((inline || accessibilityEnabled) && node.view instanceof PeachText.ParagraphLabel) replace = true;
    }
    if (!replace && (checkViewTypes || viewTypesChanged)) {
      boolean changedDateInput = (dateInputProps.get(handle) != null)
          != (node != null && node.view instanceof PeachDOMDateInput);
      boolean changedRangeInput = (rangeInputProps.get(handle) != null)
          != (node != null && node.view instanceof PeachDOMRangeInput);
      boolean changedCheckable = node != null && !PeachDOMCheckable.shows(node.view, checkableProps.get(handle));
      boolean changedSelect = (selectProps.get(handle) != null)
          != (node != null && node.view instanceof PeachDOMSelect);
      boolean newGesture = keyboardGestures.get(handle) != null
          && (node == null || !(node.view instanceof PeachKeyboardGestureArea));
      boolean newRefresh = refreshProps.get(handle) != null
          && (node == null || !(node.view instanceof PeachRefreshLayout));
      boolean newSwipe = swipeRows.get(handle) != null
          && (node == null || !(node.view instanceof PeachSwipeRow));
      boolean newMenu = menuTriggers.get(handle) != null
          && (node == null || !(node.view instanceof PeachMenu.Trigger));
      boolean newProgress = progressProps.get(handle) != null
          && (node == null || !(node.view instanceof PeachProgressBar));
      boolean newSwitch = switchProps.get(handle) != null
          && (node == null || !(node.view instanceof PeachSwitch));
      boolean newTabs = tabsProps.get(handle) != null &&
          (node == null || !(node.view instanceof PeachTabs || node.view instanceof PeachTabs.Inline));
      boolean newPager = pagerProps.get(handle) != null && (node == null || !(node.view instanceof PeachPager));
      boolean newStack = stacks.get(handle) != null && (node == null || !(node.view instanceof PeachStack));
      boolean newMarker = scrollMarkers.get(handle) != null
          && (node == null || !(node.view instanceof ScrollMarker));
      boolean newRegions = reservedRegions.get(handle) != null
          && (node == null || !(node.view instanceof ReservedRegionsView));
      boolean newSheet = sheetProps.get(handle) != null && (node == null || !(node.view instanceof PeachBottomSheet));
      boolean newDOMPresentation = domPresentationProps.get(handle) != null
          && (node == null || !(node.view instanceof PeachDOMPresentation));
      boolean newToolbar = toolbarProps.get(handle) != null
          && (node == null || !(node.view instanceof PeachStackToolbar));
      boolean newCompose = composeProps.get(handle) != null
          && (node == null || !(node.view instanceof ComposeView));
      boolean newKotlinSource = kotlinSourceProps.get(handle) != null
          && (node == null || !(node.view instanceof KotlinSourceView));
      boolean newCamera = cameraProps.get(handle) != null
          && (node == null || !(node.view instanceof CameraView));
      boolean newVideo = videoProps.get(handle) != null
          && (node == null || !(node.view instanceof VideoView));
      boolean newMap = mapProps.get(handle) != null
          && (node == null || !(node.view instanceof MapHost));
      boolean newEffect = effects.get(handle) != null && (node == null || node.effect == null);
      boolean newWebView = webViewProps.get(handle) != null
          && (node == null || !(node.view instanceof WebViewHost));
      boolean newGPUCanvas = node != null && kind == IMAGE && gpuCanvases.get(handle) != null
          && !(node.view instanceof GPUCanvasHost);
      boolean changedDrawing = node != null
          && (drawings.get(handle) != null) != (node.view instanceof PeachDrawing);
      replace = changedDateInput || changedRangeInput || changedCheckable || changedSelect || newGesture || newRefresh || newMenu || newSwipe
          || newProgress || newSwitch || newTabs || newMarker || newSheet || newDOMPresentation || newToolbar || newWebView
          || newCompose || newKotlinSource || newEffect || newPager || newStack || newRegions || newCamera || newVideo || newMap
          || newGPUCanvas || changedDrawing;
    }
    PeachEditText previousInput = null;
    boolean restoreFocus = false;
    if (replace) {
      if (node != null) {
        needsFullPublish |= partialPublish;
        if (wasInput && input != null) {
          previousInput = (PeachEditText) node.view;
          restoreFocus = previousInput.hasFocus();
          previousInput.setOnFocusChangeListener(null);
        }
        unmount(node);
      }
      node = create(handle, kind, horizontal, cssScroll, inline, appearanceContext(interfaceStyle));
      node.interfaceStyle = interfaceStyle;
      if (kind == SCROLL) {
        node.appliedScrollShift = pixels(scrollShift);
        if (scrollX != 0 || scrollY != 0) {
          node.pendingInitialScroll = true;
          node.initialScrollX = pixels(scrollX);
          node.initialScrollY = pixels(scrollY);
        }
      }
      if (!(node.view instanceof ComposeView) && !(node.view instanceof KotlinSourceView))
        node.view.setAccessibilityDelegate(new PeachAccessibility(() -> core, handle, target -> {
          Node mounted = nodes.get(target);
          return mounted == null ? null : mounted.view;
        }));
      node.handle = handle;
      nodes.put(handle, node);
      long contextMenu = contextMenus.get(handle, 0L);
      if (contextMenu != 0) setContextMenuAction(node.view, handle, contextMenu);
      String tooltip = tooltipText.get(handle);
      if (tooltip != null) TooltipCompat.setTooltipText(node.view, tooltip);
    }
    node.revision = revision;
    node.parentHandle = parentHandle;
    node.cssScroll = cssScroll;

    View view = node.view;
    // stacks and tabs hide their own screens, so only a change of display touches it
    if (node.hidden != hidden) view.setVisibility(hidden ? View.GONE : View.VISIBLE);
    node.hidden = hidden;
    if (kind != SCROLL && node.children != null)
      node.children.scrollTo(pixels(scrollX), pixels(scrollY));
    if (composeParent != null) {
      if (!(view instanceof ComposeView))
        throw new IllegalArgumentException("Compose nodes can only contain Compose children");
      if (node.composeParent != composeParent) detach(node);
      composeParent.place((ComposeView) view, index);
      node.composeParent = composeParent;
      return;
    }
    if (pagerParent != null) {
      if (node.pagerParent != pagerParent) detach(node);
      pagerParent.placePage(view);
      node.pagerParent = pagerParent;
    } else if (stackParent != null) {
      if (node.stackParent != stackParent) detach(node);
      stackParent.place(handle, view);
      node.stackParent = stackParent;
    } else if (foreignParent != null) {
      if (node.foreignParent != foreignParent) detach(node);
      foreignParent.placeChild(view, index);
      node.foreignParent = foreignParent;
    } else {
      if (node.composeParent != null || node.pagerParent != null || node.stackParent != null
          || node.foreignParent != null) detach(node);
      ViewGroup previous = (ViewGroup) view.getParent();
      if (previous != container || container.getChildAt(index) != view) {
        if (previous != null) previous.removeView(view);
        container.addView(view, index);
      }
    }

    int left = pixels(x);
    int top = pixels(y);
    int pixelWidth = Math.max(0, pixels(x + width) - left);
    int pixelHeight = Math.max(0, pixels(y + height) - top);
    if (parent != null && parent.view instanceof PeachPopup) {
      left = 0;
      top = 0;
    }
    FrameLayout.LayoutParams frame = foreignParent == null ? (FrameLayout.LayoutParams) view.getLayoutParams() : null;
    if (foreignParent != null) {
      foreignParent.layoutChild(view, left, top, pixelWidth, pixelHeight);
    } else if (frame == null || frame.width != pixelWidth || frame.height != pixelHeight
        || frame.leftMargin != left || frame.topMargin != top) {
      boolean move = frame != null && frame.width == pixelWidth && frame.height == pixelHeight
          && movesWithoutLayout(view) && placesByMargins(container) && view.getParent() == container
          && view.isLaidOut() && !view.isLayoutRequested()
          && view.getLeft() == frame.leftMargin && view.getTop() == frame.topMargin
          && view.getWidth() == frame.width && view.getHeight() == frame.height;
      if (frame == null) frame = new FrameLayout.LayoutParams(pixelWidth, pixelHeight);
      frame.width = pixelWidth;
      frame.height = pixelHeight;
      frame.gravity = Gravity.TOP | Gravity.LEFT;
      frame.leftMargin = left;
      frame.topMargin = top;
      if (move) {
        view.offsetLeftAndRight(left - view.getLeft());
        view.offsetTopAndBottom(top - view.getTop());
      } else view.setLayoutParams(frame);
      if (parent != null && parent.view instanceof PeachPopup)
        ((PeachPopup) parent.view).scheduleLayout();
    }
    applyTransform(node, transform);
    // android fades a view through a layer the size of its box, so one that paints past it fades itself
    RectF faded = null;
    if (ink != null && view instanceof PeachBackground.Content
        && (ink[0] < 0 || ink[1] < 0 || ink[2] > width || ink[3] > height))
      faded = new RectF((float) Math.floor(ink[0] * metrics.density) - 1, (float) Math.floor(ink[1] * metrics.density) - 1,
          (float) Math.ceil(ink[2] * metrics.density) + 1, (float) Math.ceil(ink[3] * metrics.density) + 1);
    view.setAlpha(faded == null ? opacity : 1);
    if (view instanceof OneNativeBackdropGroup)
      ((OneNativeBackdropGroup) view).fadedAway = faded != null && opacity <= 0;
    boolean styledBackground = faded != null || radii != null || backgroundRevision != 0
        || (outlineWidth > 0 && Color.alpha(outlineColor) > 0);
    if (publishedDensity != metrics.density) node.background = null;
    boolean revChanged = backgroundRevision != node.backgroundRevision;
    boolean sizeChanged = backgroundRevision != 0
        && (width != node.backgroundWidth || height != node.backgroundHeight);
    if (!styledBackground) {
      node.background = null;
      if (node.blurSigma != 0) {
        node.blurSigma = 0;
        view.setRenderEffect(null);
      }
      node.backgroundRevision = 0;
    } else if (node.background == null || revChanged || (sizeChanged && node.background.hasTileLayers())) {
      node.background = PeachBackground.updateOrCreate(
          node.background, core, handle, backgroundRevision != 0, metrics.density, images);
      float sigma = view instanceof PeachBackground.Content && node.background.clipsContent()
          ? 0 : node.background.blurSigma;
      if (sigma != node.blurSigma) {
        node.blurSigma = sigma;
        view.setRenderEffect(PeachBackground.blurEffect(sigma));
      }
      node.backgroundRevision = backgroundRevision;
      node.backgroundWidth = width;
      node.backgroundHeight = height;
    }
    if (node.background != null && node.background.backdropEffect != null) {
      if (node.backdrop == null) node.backdrop = new OneNativeBackdrop(view);
      node.backdrop.setEffect(node.background.backdropEffect);
      node.background.backdrop = node.backdrop;
    } else if (node.backdrop != null) {
      node.backdrop.close();
      node.backdrop = null;
      if (node.background != null) node.background.backdrop = null;
    }
    if (node.background != null) {
      node.background.setColor(background);
      node.background.setFade(faded, opacity);
      if (node.background.setRadii(radii, metrics.density) && (clips || view instanceof PictureView))
        view.invalidateOutline();
      node.background.setOutline(outlineWidth * metrics.density, outlineOffset * metrics.density,
          outlineColor, outlineStyle);
    }
    Integer button = systemButtons.get(handle);
    if (button == null && node.systemButton != null) {
      node.systemButton = null;
      view.setEnabled(true);
      view.setPressed(false);
    }
    ViewFeedback viewFeedback = button != null ? systemButton(node, button) : feedback.get(handle);
    if (viewFeedback != null) viewFeedback.apply(view, node.background, background);
    else if (node.background == null) {
      if (background != Color.TRANSPARENT || view.getBackground() != null)
        view.setBackgroundColor(background);
    } else if (view.getBackground() != node.background) view.setBackground(node.background);
    updateDrawnSurface(node, pixelWidth, pixelHeight, drawn);
    int across = css && (horizontal || node.sideways != null) ? Math.max(0, pixels(contentWidth - width)) : 0;
    int down = css && !horizontal ? Math.max(0, pixels(contentHeight - height)) : 0;
    if (css) ((PeachScrollContent) node.children).setHidden(across, down);
    else if (kind == SCROLL) {
      int extentWidth = pixels(contentWidth), extentHeight = pixels(contentHeight);
      if (node.children.getMinimumWidth() != extentWidth) node.children.setMinimumWidth(extentWidth);
      if (node.children.getMinimumHeight() != extentHeight) node.children.setMinimumHeight(extentHeight);
    }
    if (kind == SCROLL) {
      node.scrollShift = pixels(scrollShift);
      node.scrollAnchorThreshold = scrollAnchorThreshold < 0 ? -1 : pixels(scrollAnchorThreshold);
      if ((node.pendingInitialScroll || node.scrollShift != node.appliedScrollShift)
          && scrollAnchors.get(handle) != node) {
        // android can clamp the offset when it lays out the new content extent.
        node.scrollAnchorOffset = node.pendingInitialScroll
            ? (view instanceof HorizontalScrollView ? node.initialScrollX : node.initialScrollY)
            : (view instanceof HorizontalScrollView ? view.getScrollX() : view.getScrollY());
        scrollAnchors.put(handle, node);
      }
      view.setOverScrollMode(overScroll((scroll & SCROLL_NO_BOUNCE) == 0
          && (cssScroll & (horizontal ? CSS_SCROLL_NO_BOUNCE_X : CSS_SCROLL_NO_BOUNCE_Y)) == 0));
      view.setNestedScrollingEnabled(css || (scroll & SCROLL_NESTED) != 0);
      if (css) {
        boolean bars = (cssScroll & CSS_SCROLL_NO_BARS) == 0;
        view.setVerticalScrollBarEnabled(bars && !horizontal);
        view.setHorizontalScrollBarEnabled(bars && horizontal);
        if (node.sideways != null) {
          node.sideways.setOverScrollMode(overScroll((cssScroll & CSS_SCROLL_NO_BOUNCE_X) == 0));
          // it is as tall as the content, so its bar would sit below a box that also scrolls down
          node.sideways.setHorizontalScrollBarEnabled(bars && down == 0);
          // a keyboard and a screen reader stop at a view that scrolls, or once at a box with nothing to
          node.sideways.setFocusable(across > 0);
          view.setFocusable(down > 0 || across == 0);
        }
      }
      // only the page's own scroll gives the core an offset this view never reported; while a fling
      // runs, the core can still hold the one before
      if (css && (pixels(scrollX) != node.reportedX || pixels(scrollY) != node.reportedY)) {
        node.pendingInitialScroll = true;
        node.initialScrollX = pixels(scrollX);
        node.initialScrollY = pixels(scrollY);
        scrollAnchors.put(handle, node);
      }
    }
    PeachAccessibility.setImportance(view, accessibility);
    if (accessibilityChanged) view.sendAccessibilityEvent(AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
    // a box with a clip of its own takes over where its outline can't clip
    boolean clipsView = clips && (node.clip == null || drawn || node.background == null || node.background.clipsView());
    if (kind == SCROLL) view.setClipToOutline(clipsView);
    // css rounds replaced content with its box, whatever its overflow
    else if (view instanceof PictureView) {
      boolean whole = radii == null || node.background.clipsView();
      view.setClipToOutline(radii != null && whole);
      ((PictureView) view).round(whole ? null : node.background);
    }
    if (node.children != null) {
      // android clips each child to its own bounds; css clips to the box, which its outline does
      node.children.setClipChildren(false);
      if (kind != SCROLL) node.children.setClipToOutline(clipsView);
      // a drawn scroller's surface paints its border and clips to it
      if (node.clip != null) node.clip.follow(clips && !drawn ? node.background : null);
    }

    if (kind == TEXT && view instanceof PeachText.InlineLabel) {
      ((PeachText.InlineLabel) view).update(core, handle, inlineTextRevision, foreground);
    } else if (view instanceof PeachText.ParagraphLabel) {
      readParagraph(node, handle);
      ((PeachText.ParagraphLabel) view).update(core, handle, node.paragraph, metrics.density);
    } else if (view instanceof TextView && !(view instanceof PeachSwitch)) {
      TextView label = (TextView) view;
      if (label instanceof PeachText.Label && ((PeachText.Label) label).updateInline(core,
          handle, inlineTextRevision, foreground, accessibilityEnabled)) {
        node.paragraph = null;
        return;
      }
      if (label instanceof PeachText.Label)
        ((PeachText.Label) label).updateSelection(core, handle, metrics.density);
      if (replace && input != null) {
        PeachEditText field = (PeachEditText) label;
        field.configure(input);
        if (field.isDOMInput()) field.setPlaceholderColor(placeholderColors.get(handle));
        if (previousInput != null) field.restoreEditor(previousInput, restoreFocus);
        else if (input.optBoolean("autoFocus")) field.focusInput();
        ArrayList<InputCommand> pending = inputCommands.get(handle);
        inputCommands.remove(handle);
        if (pending != null)
          for (InputCommand command : pending)
            applyInputCommand(field, command.name, command.arguments);
      }
      PeachText.Paragraph paragraph = readParagraph(node, handle);
      if (label instanceof PeachEditText) {
        PeachEditText field = (PeachEditText) label;
        label.setTextColor(foreground);
        float fontPixels = TypedValue.applyDimension(
            field.isDOMInput() ? TypedValue.COMPLEX_UNIT_DIP : TypedValue.COMPLEX_UNIT_SP, fontSize, metrics);
        label.setTextSize(TypedValue.COMPLEX_UNIT_PX, (float) Math.ceil(fontPixels));
        if (!field.isDOMInput() || !applyDOMField(field, handle)) {
          label.setTypeface(fieldTypeface(paragraph, fontWeight));
          if (node.paragraph != null) field.applyParagraph(node.paragraph, metrics.density);
        }
      } else if (label instanceof PeachDOMPicker) {
        label.setTextColor(foreground);
        label.setTextSize(TypedValue.COMPLEX_UNIT_DIP, fontSize);
        label.setLayoutDirection(rightToLeft(core, handle) ? View.LAYOUT_DIRECTION_RTL : View.LAYOUT_DIRECTION_LTR);
        if (!applyDOMField(label, handle)) label.setTypeface(fieldTypeface(paragraph, fontWeight));
      } else if (paragraph != null) paragraph.apply(label, metrics.density, true);
    } else if (view instanceof PeachDOMRangeInput) {
      view.setLayoutDirection(rightToLeft(core, handle) ? View.LAYOUT_DIRECTION_RTL : View.LAYOUT_DIRECTION_LTR);
    } else if (view instanceof PeachVector) {
      ((PeachVector) view).update(core, handle, pixelWidth, pixelHeight, metrics.density);
    } else if (view instanceof PictureView) {
      PictureView picture = (PictureView) view;
      picture.setRepeat(imageRepeat);
      PeachImageLoader.Picture drawable = image == 0 ? null : images.apply(image);
      if (node.pixelated != pixelated) {
        node.pixelated = pixelated;
        if (picture.getDrawable() instanceof BitmapDrawable)
          picture.getDrawable().setFilterBitmap(!pixelated && node.imageFilter);
        picture.invalidate();
      }
      float density = metrics.density;
      if (drawable != null) picture.place(imageRects, density, pixelWidth, pixelHeight);
      float imageWidth = image == 0 ? 0 : imageRects[2], imageHeight = image == 0 ? 0 : imageRects[3];
      boolean placed = drawable != null && imageWidth > 0 && imageHeight > 0 && !imageRepeat
          && (Math.ceil(imageWidth * density) != drawable.width || Math.ceil(imageHeight * density) != drawable.height);
      long svg = placed ? PeachVector.resourceSvg(core, image) : 0;
      float svgWidth = svg == 0 ? 0 : imageWidth, svgHeight = svg == 0 ? 0 : imageHeight;
      if (node.image == image && node.svgWidth == svgWidth && node.svgHeight == svgHeight) {
        if (svg != 0) PeachVector.releaseSvg(svg);
      } else {
        // a resized svg shows its last drawing until the next is ready
        if (node.image != image || svg == 0) clearImage(picture);
        node.image = image;
        node.svgWidth = svgWidth;
        node.svgHeight = svgHeight;
        Node mounted = node;
        Consumer<Drawable> show = decoded -> {
          if (mounted.image != image || mounted.svgWidth != svgWidth || mounted.svgHeight != svgHeight
              || (svg == 0 && picture.getDrawable() != null)) return;
          if (decoded instanceof BitmapDrawable) {
            mounted.imageFilter = ((BitmapDrawable) decoded).isFilterBitmap();
            if (mounted.pixelated) decoded.setFilterBitmap(false);
          }
          picture.setImageDrawable(decoded);
          if (decoded instanceof Animatable) ((Animatable) decoded).start();
        };
        if (svg != 0) imageLoader.drawSvg(drawable, svg, svgWidth, svgHeight, show);
        else if (drawable != null) imageLoader.draw(drawable, show);
      }
    }
  }

  void applyTextFades(long handle, int[] fades) {
    Node node = nodes.get(handle);
    if (node == null) return;
    if (node.view instanceof PeachText.ParagraphLabel)
      ((PeachText.ParagraphLabel) node.view).applyFades(fades);
    else if (node.view instanceof PeachText.Label)
      ((PeachText.Label) node.view).applyFades(fades);
  }

  // a field's text takes its font-family through its paragraph's resolved paint
  private static Typeface fieldTypeface(PeachText.Paragraph paragraph, int fontWeight) {
    return paragraph != null && paragraph.singlePaint != null
        ? paragraph.singlePaint.getTypeface() : Typeface.create(Typeface.DEFAULT, fontWeight, false);
  }

  private void updateDrawnSurface(Node node, int width, int height, boolean drawn) {
    if (!drawn) {
      if (node.drawn != null) {
        node.children.removeView(node.drawn);
        node.drawn = null;
      }
      return;
    }
    if (node.drawn == null) {
      node.drawn = new PeachDrawnSurface((PeachActivity) root.getContext(), core,
          publishedSurface, node.handle, this::view);
      node.children.addView(node.drawn, new FrameLayout.LayoutParams(width, height));
    } else {
      ViewGroup.LayoutParams frame = node.drawn.getLayoutParams();
      if (frame.width != width || frame.height != height) {
        frame.width = width;
        frame.height = height;
        node.drawn.setLayoutParams(frame);
      }
    }
    node.drawn.position(scrollX(node), node.view.getScrollY());
  }

  private static native boolean rightToLeft(long core, long node);
  private final int[] domField = new int[6];
  private final float[] domFont = new float[3];
  private static native String[] readDOMField(long core, long node, float density, int[] field, float[] font);

  private static native Font pageFont(long core, String family, int weight, boolean italic);
  private final HashMap<Font, Typeface> pageFonts = new HashMap<>();

  // null when the page brings no such family
  private Typeface pageTypeface(String family, int weight, boolean italic) {
    Font font = pageFont(core, family, weight, italic);
    if (font == null) return null;
    Typeface face = pageFonts.computeIfAbsent(font, key ->
        new Typeface.CustomFallbackBuilder(new FontFamily.Builder(key).build()).setSystemFallback("sans-serif").build());
    return PeachText.styledTypeface(face, weight, italic);
  }

  private Typeface typeface(String family, int weight, boolean italic) {
    Typeface face = family == null ? null : pageTypeface(family, weight, italic);
    return face == null ? typefaces.resolve(family, weight, italic) : face;
  }

  private boolean applyDOMField(TextView view, long handle) {
    String[] families = readDOMField(core, handle, metrics.density, domField, domFont);
    if (families == null) return false;
    int weight = Math.round(domFont[0]);
    boolean italic = domFont[1] != 0;
    Typeface fallback = typefaces.resolve(null, weight, italic);
    Typeface face = fallback;
    for (String family : families) {
      if ("system-ui".equals(family) || "sans-serif".equals(family)) break;
      face = typeface(family, weight, italic);
      if (!fallback.equals(face)) break;
    }
    if (view.getTypeface() != face) view.setTypeface(face);
    if (view.getLetterSpacing() != domFont[2]) view.setLetterSpacing(domFont[2]);
    if (view.getPaddingLeft() != domField[0] || view.getPaddingTop() != domField[1]
        || view.getPaddingRight() != domField[2] || view.getPaddingBottom() != domField[3])
      view.setPadding(domField[0], domField[1], domField[2], domField[3]);
    int gravity = (view.getGravity() & Gravity.VERTICAL_GRAVITY_MASK) | domField[4];
    if (view.getGravity() != gravity) view.setGravity(gravity);
    int justify = domField[5] != 0 ? Layout.JUSTIFICATION_MODE_INTER_WORD : Layout.JUSTIFICATION_MODE_NONE;
    if (view.getJustificationMode() != justify) view.setJustificationMode(justify);
    return true;
  }

  private PeachText.Paragraph readParagraph(Node node, long handle) {
    PeachText.Paragraph previous = node.paragraph;
    PeachText.Paragraph paragraph = PeachText.read(core, handle,
        previous == null ? -1 : previous.revision, previous == null ? -1 : previous.paintRevision);
    if (paragraph != null) node.paragraph = paragraph;
    return paragraph;
  }

  private static final float[] IDENTITY = {1, 0, 0, 0, 1, 0, 0, 0, 1};

  // a rotation of a scale around the view's corner, false for any other matrix
  private static boolean setProperties(View view, float[] values) {
    float a = values[Matrix.MSCALE_X], b = values[Matrix.MSKEW_Y];
    float c = values[Matrix.MSKEW_X], d = values[Matrix.MSCALE_Y];
    double x = Math.hypot(a, b), y = Math.hypot(c, d);
    if (values[Matrix.MPERSP_0] != 0 || values[Matrix.MPERSP_1] != 0 || values[Matrix.MPERSP_2] != 1
        || Math.abs(a * c + b * d) > 1e-4 * x * y) return false;
    boolean flipped = a * d < b * c;
    double turn = x > 0 ? Math.atan2(b, a) : Math.atan2(-c, d);
    view.setPivotX(0);
    view.setPivotY(0);
    view.setScaleX((float) x);
    view.setScaleY((float) (flipped ? -y : y));
    view.setRotation((float) Math.toDegrees(turn));
    view.setTranslationX(values[Matrix.MTRANS_X]);
    view.setTranslationY(values[Matrix.MTRANS_Y]);
    return true;
  }

  private void applyTransform(Node node, float[] values) {
    if (values != null) {
      float density = metrics.density;
      values[Matrix.MTRANS_X] *= density;
      values[Matrix.MTRANS_Y] *= density;
      values[Matrix.MPERSP_0] /= density;
      values[Matrix.MPERSP_1] /= density;
    }
    if (Arrays.equals(node.transform, values)) return;
    node.transform = values;
    // android finds the touched and the accessible view through a view's own properties and never through its
    // animation matrix, so only what those cannot hold, a skew or a perspective, goes in the matrix
    boolean matrix = !setProperties(node.view, values == null ? IDENTITY : values);
    if (matrix) {
      setProperties(node.view, IDENTITY);
      transformMatrix.setValues(values);
      node.view.setAnimationMatrix(transformMatrix);
    } else if (node.animationMatrix) node.view.setAnimationMatrix(null);
    node.animationMatrix = matrix;
  }

  private void clearImage(ImageView image) {
    if (image.getDrawable() instanceof Animatable) ((Animatable) image.getDrawable()).stop();
    image.setImageDrawable(null);
  }

  private int pixels(double dp) {
    return (int) Math.round(dp * metrics.density);
  }
}
