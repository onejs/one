package dev.peach.core;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.DashPathEffect;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Region;
import android.graphics.RegionIterator;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.fonts.Font;
import android.text.Layout;
import android.text.Spannable;
import android.text.SpannableString;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.StaticLayout;
import android.text.TextDirectionHeuristic;
import android.text.TextDirectionHeuristics;
import android.text.TextPaint;
import android.text.TextUtils;
import android.text.style.LineHeightSpan;
import android.text.style.CharacterStyle;
import android.text.style.MetricAffectingSpan;
import android.text.style.ReplacementSpan;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup.LayoutParams;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.TextView;

import androidx.graphics.path.PathIterator;
import androidx.graphics.path.PathUtilities;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;

final class PeachText {
  static native void applyFades(long core, int surface, PeachMount mount);
  static boolean reducedMotion() { return !ValueAnimator.areAnimatorsEnabled(); }

  interface TypefaceResolver {
    Typeface resolve(String family, int weight, boolean italic);
  }

  private final Context appContext;
  private TextView measuring;
  private TextPaint basePaint;
  private int breakStrategy;
  private int hyphenationFrequency;
  private final TypefaceResolver typefaces;
  private Paragraph measured;

  PeachText(PeachActivity activity) {
    appContext = activity.getApplicationContext();
    typefaces = activity.typefaceResolver();
  }

  private TextView ensureMeasuring() {
    if (measuring == null) {
      measuring = new TextView(appContext);
      measuring.setLayoutParams(new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT));
      basePaint = new TextPaint(measuring.getPaint());
      breakStrategy = measuring.getBreakStrategy();
      hyphenationFrequency = measuring.getHyphenationFrequency();
    }
    return measuring;
  }

  static Typeface systemTypeface(String family, int weight, boolean italic) {
    return styledTypeface(Typeface.create(family, Typeface.NORMAL), weight, italic);
  }

  static Typeface styledTypeface(Typeface base, int weight, boolean italic) {
    return Typeface.create(base, weight, italic);
  }

  float[] outline(byte[] utf8, float x, float y, float size, int weight, byte[] familyUtf8,
                  boolean italic, float spacing, float anchor) {
    String text = new String(utf8, StandardCharsets.UTF_8);
    String family = new String(familyUtf8, StandardCharsets.UTF_8);
    Paint paint = new Paint(Paint.SUBPIXEL_TEXT_FLAG);
    paint.setTypeface(typefaces.resolve(family.isEmpty() ? null : family, weight, italic));
    paint.setTextSize(size);
    paint.setLetterSpacing(spacing / size);
    Path path = new Path();
    paint.getTextPath(text, 0, text.length(), x - anchor * paint.measureText(text), y, path);
    PathIterator segments = PathUtilities.iterator(path, PathIterator.ConicEvaluation.AsQuadratics, 0.25f);
    // each record has a verb followed by up to three points.
    float[] words = new float[segments.calculateSize(true) * 7];
    float[] points = new float[8];
    for (int offset = 0; segments.hasNext(); offset += 7) {
      switch (segments.next(points, 0)) {
        case Move:
          words[offset] = 'M';
          System.arraycopy(points, 0, words, offset + 1, 2);
          break;
        case Line:
          words[offset] = 'L';
          System.arraycopy(points, 2, words, offset + 1, 2);
          break;
        case Quadratic:
          words[offset] = 'Q';
          System.arraycopy(points, 2, words, offset + 1, 4);
          break;
        case Cubic:
          words[offset] = 'C';
          System.arraycopy(points, 2, words, offset + 1, 6);
          break;
        case Close:
          words[offset] = 'Z';
          break;
        default:
          throw new IllegalStateException("Unexpected text outline segment");
      }
    }
    return words;
  }

  static native Paragraph read(long core, long node, long revision, long paintRevision);
  private static native Ink inlineInk(long core, long node);
  private static native float[] selection(long core, long node, float density);

  // the typeface the core shaped a glyph run with, as a platform font
  static Font font(ByteBuffer data, int index, String variations) throws IOException {
    return new Font.Builder(data).setTtcIndex(index).setFontVariationSettings(variations).build();
  }

  // the glyphs the core placed for text in a block formatting context, in
  // density-independent pixels; each run is size, scale x, skew x, embolden, count
  static final class Ink {
    final Font[] fonts;
    final float[] runs;
    final int[] glyphs;
    final float[] positions;
    // left, top, right, bottom, style, strike per decoration stroke
    final float[] strokes;
    final int[] strokeColors;
    final float[] selection;
    final int selectionBackground;
    final int selectionColor;
    final int shadowColor;
    // offset x, offset y, blur sigma
    final float[] shadow;
    final boolean filled;
    final int fill;
    final String label;

    Ink(Font[] fonts, float[] runs, int[] glyphs, float[] positions, float[] strokes,
        int[] strokeColors, float[] selection, int selectionBackground, int selectionColor,
        int shadowColor, float[] shadow, boolean filled, int fill, byte[] label) {
      this.fonts = fonts;
      this.runs = runs;
      this.glyphs = glyphs;
      this.positions = positions;
      this.strokes = strokes;
      this.strokeColors = strokeColors;
      this.selection = selection;
      this.selectionBackground = selectionBackground;
      this.selectionColor = selectionColor;
      this.shadowColor = shadowColor;
      this.shadow = shadow;
      this.filled = filled;
      this.fill = fill;
      this.label = new String(label, StandardCharsets.UTF_8);
    }

    void draw(Canvas canvas, float density, int foreground, Paint paint) {
      canvas.save();
      canvas.scale(density, density);
      paint.setStyle(Paint.Style.FILL);
      if (Color.alpha(selectionBackground) != 0) {
        paint.setColor(selectionBackground);
        for (int i = 0; i < selection.length; i += 4)
          canvas.drawRect(selection[i], selection[i + 1], selection[i + 2], selection[i + 3], paint);
      }
      if (Color.alpha(shadowColor) != 0) {
        paint.setColor(shadowColor);
        // android blurs with sigma 0.57735 * radius + 0.5
        if (shadow[2] > 0)
          paint.setMaskFilter(new BlurMaskFilter(Math.max(0.01f, (shadow[2] - 0.5f) / 0.57735f),
              BlurMaskFilter.Blur.NORMAL));
        canvas.translate(shadow[0], shadow[1]);
        drawGlyphs(canvas, paint);
        canvas.translate(-shadow[0], -shadow[1]);
        paint.setMaskFilter(null);
      }
      drawStrokes(canvas, paint, false);
      paint.setColor(filled ? fill : foreground);
      drawGlyphs(canvas, paint);
      if (Color.alpha(selectionColor) != 0 && selection.length > 0) {
        Path clip = new Path();
        for (int i = 0; i < selection.length; i += 4)
          clip.addRect(selection[i], selection[i + 1], selection[i + 2], selection[i + 3], Path.Direction.CW);
        canvas.save();
        canvas.clipPath(clip);
        paint.setColor(selectionColor);
        drawGlyphs(canvas, paint);
        canvas.restore();
      }
      drawStrokes(canvas, paint, true);
      canvas.restore();
    }

    private void drawGlyphs(Canvas canvas, Paint paint) {
      int first = 0;
      for (int run = 0; run < fonts.length; run++) {
        int count = (int) runs[run * 5 + 4];
        paint.setTextSize(runs[run * 5]);
        paint.setTextScaleX(runs[run * 5 + 1]);
        paint.setTextSkewX(runs[run * 5 + 2]);
        paint.setFakeBoldText(runs[run * 5 + 3] != 0);
        canvas.drawGlyphs(glyphs, first, positions, first * 2, count, fonts[run], paint);
        first += count;
      }
    }

    private void drawStrokes(Canvas canvas, Paint paint, boolean strike) {
      for (int i = 0; i < strokeColors.length; i++) {
        int at = i * 6;
        if ((strokes[at + 5] != 0) != strike) continue;
        float left = strokes[at], top = strokes[at + 1], right = strokes[at + 2], bottom = strokes[at + 3];
        int style = (int) strokes[at + 4];
        paint.setColor(strokeColors[i]);
        if (style == 2 || style == 3) {
          float thickness = bottom - top;
          paint.setStyle(Paint.Style.STROKE);
          paint.setStrokeWidth(thickness);
          paint.setPathEffect(new DashPathEffect(new float[] {
              thickness * (style == 2 ? 1 : 3), thickness * (style == 2 ? 1 : 2)}, 0));
          canvas.drawLine(left, (top + bottom) / 2, right, (top + bottom) / 2, paint);
          paint.setPathEffect(null);
          paint.setStyle(Paint.Style.FILL);
        } else {
          canvas.drawRect(left, top, right, bottom, paint);
          if (style == 1) {
            float offset = (float) Math.floor(bottom - top) + 1;
            canvas.drawRect(left, top + offset, right, bottom + offset, paint);
          }
        }
      }
    }
  }

  private static final class InlineInk {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private Ink ink;
    private long revision;
    private int foreground;

    boolean update(View view, long core, long node, long nextRevision, int color) {
      boolean changed = revision != nextRevision;
      if (changed) {
        ink = inlineInk(core, node);
        revision = nextRevision;
      }
      if (changed || foreground != color) view.invalidate();
      foreground = color;
      return changed;
    }

    void draw(Canvas canvas, float density) {
      if (ink != null) ink.draw(canvas, density, foreground, paint);
    }
  }

  static final class InlineLabel extends View implements PeachBackground.Cut {
    private final InlineInk inline = new InlineInk();

    InlineLabel(Context context) { super(context); }

    void update(long core, long node, long revision, int color) {
      inline.update(this, core, node, revision, color);
    }

    @Override public CharSequence getAccessibilityClassName() { return TextView.class.getName(); }

    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      if (inline.ink != null) info.setText(inline.ink.label);
    }

    @Override public void draw(Canvas canvas) {
      PeachBackground cut = PeachBackground.beginDraw(this, canvas);
      try {
        super.draw(cut == null ? canvas : cut.content);
      } finally {
        if (cut != null) cut.endDraw(this, canvas);
      }
    }

    @Override protected void onDraw(Canvas canvas) {
      inline.draw(canvas, getResources().getDisplayMetrics().density);
    }
  }

  static final class ParagraphRenderer {
    private final Context context;
    private Label label;
    private Paragraph applied;
    private float density;

    ParagraphRenderer(Context context) { this.context = context; }

    void draw(Canvas canvas, Paragraph paragraph, float density, int direction,
        int width, int height, float[] selectionRects, int[] fades) {
      if (label == null) {
        label = new Label(context);
        // span changes consult layout params even for this unattached label.
        label.setLayoutParams(new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        label.setBackground(null);
      }
      if (applied != paragraph || this.density != density) {
        paragraph.apply(label, density, true);
        applied = paragraph;
        this.density = density;
      }
      if (label.getLayoutDirection() != direction) label.setLayoutDirection(direction);
      label.applyFades(fades);
      label.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
          View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
      label.layout(0, 0, width, height);
      label.onPreDraw();
      int save = canvas.save();
      canvas.translate(-label.getScrollX(), -label.getScrollY());
      label.selectionRects = selectionRects;
      label.draw(canvas);
      label.selectionRects = null;
      canvas.restoreToCount(save);
    }
  }

  static final class ParagraphLabel extends View implements PeachBackground.Cut {
    private final ParagraphRenderer renderer;
    private Paragraph paragraph;
    private float[] selectionRects;
    private int[] fades;
    private float density;

    ParagraphLabel(Context context, ParagraphRenderer renderer) {
      super(context);
      this.renderer = renderer;
    }

    void update(long core, long node, Paragraph paragraph, float density) {
      float[] next = selection(core, node, density);
      if (this.paragraph != paragraph || this.density != density || next != null || selectionRects != null)
        invalidate();
      this.paragraph = paragraph;
      this.selectionRects = next;
      this.density = density;
    }

    void applyFades(int[] fades) {
      this.fades = fades;
      invalidate();
    }

    @Override public CharSequence getAccessibilityClassName() { return TextView.class.getName(); }

    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      if (paragraph != null) info.setText(paragraph.plainText());
    }

    @Override public void onRtlPropertiesChanged(int direction) {
      super.onRtlPropertiesChanged(direction);
      invalidate();
    }

    @Override public void draw(Canvas canvas) {
      PeachBackground cut = PeachBackground.beginDraw(this, canvas);
      try {
        super.draw(cut == null ? canvas : cut.content);
      } finally {
        if (cut != null) cut.endDraw(this, canvas);
      }
    }

    @Override protected void onDraw(Canvas canvas) {
      if (paragraph == null) return;
      if (selectionRects == null && fades == null
          && paragraph.drawDirect(canvas, density, getLayoutDirection(), getWidth(), getHeight())) {
        return;
      }
      renderer.draw(canvas, paragraph, density, getLayoutDirection(), getWidth(), getHeight(),
          selectionRects, fades);
    }
  }

  private static final class FadeStyle extends CharacterStyle {
    int alpha;

    @Override public void updateDrawState(TextPaint paint) {
      paint.setAlpha(paint.getAlpha() * alpha / 255);
      paint.bgColor = (paint.bgColor & 0x00ffffff) | (Color.alpha(paint.bgColor) * alpha / 255 << 24);
    }
  }

  static final class Label extends TextView implements PeachBackground.Cut {
    private InlineInk inline;
    private boolean measureTextLayout = true;
    private float[] selectionRects;
    private final Paint selectionPaint = new Paint();
    private final ArrayList<FadeStyle> wordFades = new ArrayList<>();

    Label(Context context) {
      super(context);
      setGravity(Gravity.TOP | Gravity.START);
    }

    @Override public void draw(Canvas canvas) {
      PeachBackground cut = PeachBackground.beginDraw(this, canvas);
      try {
        super.draw(cut == null ? canvas : cut.content);
      } finally {
        if (cut != null) cut.endDraw(this, canvas);
      }
    }

    @Override protected void onMeasure(int width, int height) {
      // inline ink has layout from the core. accessibility still uses Android text geometry.
      if (!measureTextLayout && inline != null && inline.ink != null
          && MeasureSpec.getMode(width) == MeasureSpec.EXACTLY
          && MeasureSpec.getMode(height) == MeasureSpec.EXACTLY) {
        setMeasuredDimension(MeasureSpec.getSize(width), MeasureSpec.getSize(height));
      } else super.onMeasure(width, height);
    }

    boolean updateInline(long core, long node, long revision, int foreground, boolean accessibility) {
      boolean needsTextLayout = revision == 0 || accessibility;
      if (needsTextLayout && !measureTextLayout) requestLayout();
      measureTextLayout = needsTextLayout;
      if (revision == 0) {
        if (inline != null) {
          inline = null;
          invalidate();
        }
        return false;
      }
      if (inline == null) inline = new InlineInk();
      if (inline.update(this, core, node, revision, foreground) && inline.ink != null
          && !TextUtils.equals(getText(), inline.ink.label)) setText(inline.ink.label);
      return true;
    }

    @Override protected void onDraw(Canvas canvas) {
      if (inline != null) inline.draw(canvas, getResources().getDisplayMetrics().density);
      else {
        if (selectionRects != null) {
          selectionPaint.setColor(getHighlightColor());
          for (int i = 0; i < selectionRects.length; i += 4)
            canvas.drawRect(selectionRects[i], selectionRects[i + 1],
                selectionRects[i + 2], selectionRects[i + 3], selectionPaint);
        }
        super.onDraw(canvas);
      }
    }

    void updateSelection(long core, long node, float density) {
      float[] next = selection(core, node, density);
      if (next != null || selectionRects != null) invalidate();
      selectionRects = next;
    }

    void applyFades(int[] fades) {
      if (fades == null && wordFades.isEmpty()) return;
      if (fades != null && !(getText() instanceof Spannable))
        setText(getText(), BufferType.SPANNABLE);
      if (!(getText() instanceof Spannable)) {
        wordFades.clear();
        return;
      }
      Spannable text = (Spannable) getText();
      int count = fades == null ? 0 : fades.length / 3;
      while (wordFades.size() > count) text.removeSpan(wordFades.remove(wordFades.size() - 1));
      for (int i = 0; i < count; i++) {
        int start = fades[i * 3], end = fades[i * 3 + 1];
        if (i == wordFades.size()) wordFades.add(new FadeStyle());
        FadeStyle span = wordFades.get(i);
        span.alpha = fades[i * 3 + 2];
        if (end > text.length()) {
          text.removeSpan(span);
        } else if (text.getSpanStart(span) != start || text.getSpanEnd(span) != end) {
          text.setSpan(span, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        }
      }
      invalidate();
    }
  }

  static final class LineHeight implements LineHeightSpan {
    final int pixels;

    LineHeight(int pixels) { this.pixels = pixels; }

    @Override public void chooseHeight(CharSequence text, int start, int end, int top,
        int vertical, Paint.FontMetricsInt metrics) {
      int delta = pixels - (metrics.descent - metrics.ascent);
      metrics.ascent -= delta / 2;
      metrics.descent += delta - delta / 2;
      metrics.top = Math.min(metrics.top, metrics.ascent);
      metrics.bottom = Math.max(metrics.bottom, metrics.descent);
    }
  }

  static final class Paragraph {
    private static final double[] ZERO_INSETS = {0, 0, 0, 0};

    SpannableStringBuilder text;
    final String rawText;
    final int maxLines;
    final TextUtils.TruncateAt ellipsis;
    final int gravity;
    final int direction;
    final boolean justify;
    final boolean includePadding;
    final long revision;
    final long paintRevision;
    final double[] insets;
    LineHeight lineHeight;
    final ArrayList<Integer> attachments = new ArrayList<>();
    final ArrayList<Double> attachmentWidths = new ArrayList<>();

    // single-run fast path (avoids SpannableStringBuilder + TextView.setText/measure/layout)
    TextPaint singlePaint;
    CharSequence singleSource;
    int singleFlags;
    int singleBreakStrategy;
    int singleHyphenationFrequency;
    boolean simpleAscii;
    boolean simpleSingleLine;
    float simpleAdvance;
    int simpleHeight;
    int simpleBaseline;
    int simpleAscent;
    StaticLayout cachedLayout;
    int cachedLayoutWidth = -1;
    int cachedLayoutDirection = -1;
    int cachedMeasuredWidth = -1;
    boolean cachedSingleLine;

    Paragraph(byte[] utf8, int maxLines, int ellipsis, int gravity, int direction, boolean justify,
        boolean includePadding, long revision, long paintRevision, double[] insets) {
      rawText = new String(utf8, StandardCharsets.UTF_8);
      text = new SpannableStringBuilder(rawText);
      this.maxLines = maxLines == 0 ? Integer.MAX_VALUE : maxLines;
      this.ellipsis = truncateAt(ellipsis);
      this.gravity = gravity;
      this.direction = direction;
      this.justify = justify;
      this.includePadding = includePadding;
      this.revision = revision;
      this.paintRevision = paintRevision;
      this.insets = insets;
    }

    Paragraph(PeachText host, DisplayMetrics metrics, byte[] utf8, int maxLines, int ellipsis,
        int gravity, int direction, boolean justify, boolean includePadding, long revision,
        long paintRevision, double insetTop, double insetRight, double insetBottom, double insetLeft,
        String family, int weight, int flags, int color, int shadow, float size, float spacing,
        float lineHeight, float cap, float shadowX, float shadowY, float shadowRadius) {
      rawText = new String(utf8, StandardCharsets.UTF_8);
      this.maxLines = maxLines == 0 ? Integer.MAX_VALUE : maxLines;
      this.ellipsis = truncateAt(ellipsis);
      this.gravity = gravity;
      this.direction = direction;
      this.justify = justify;
      this.includePadding = includePadding;
      this.revision = revision;
      this.paintRevision = paintRevision;
      this.insets = (insetTop == 0 && insetRight == 0 && insetBottom == 0 && insetLeft == 0)
          ? ZERO_INSETS : new double[] {insetTop, insetRight, insetBottom, insetLeft};
      float sizePx = TypedValue.applyDimension(
          (flags & 1) != 0 ? TypedValue.COMPLEX_UNIT_SP : TypedValue.COMPLEX_UNIT_DIP, size, metrics);
      if (cap >= 1) sizePx = Math.min(sizePx, size * metrics.density * cap);
      float pixels = (float) Math.ceil(sizePx);
      Typeface font = host.typefaces.resolve(family, weight, (flags & 2) != 0);
      host.ensureMeasuring();
      TextPaint paint = new TextPaint(host.basePaint);
      paint.density = metrics.density;
      paint.setTypeface(font);
      paint.setTextSize(pixels);
      if (Float.isFinite(spacing) && pixels > 0)
        paint.setLetterSpacing(spacing * metrics.density / pixels);
      paint.setColor(color);
      paint.bgColor = 0;
      paint.setUnderlineText((flags & 4) != 0);
      paint.setStrikeThruText((flags & 8) != 0);
      if (shadow != 0)
        paint.setShadowLayer(shadowRadius * metrics.density, shadowX * metrics.density,
            shadowY * metrics.density, shadow);
      this.singlePaint = paint;
      this.singleFlags = flags;
      this.singleBreakStrategy = host.breakStrategy;
      this.singleHyphenationFrequency = host.hyphenationFrequency;
      if (Float.isFinite(lineHeight) && lineHeight > 0) {
        LineHeight height = new LineHeight((int) Math.ceil(lineHeight * sizePx / size));
        this.lineHeight = height;
        if (!rawText.isEmpty()) {
          SpannableString spanned = new SpannableString(rawText);
          spanned.setSpan(height, 0, rawText.length(), Spanned.SPAN_INCLUSIVE_EXCLUSIVE);
          this.singleSource = spanned;
        } else {
          this.singleSource = rawText;
        }
      } else {
        this.singleSource = rawText;
      }
      this.simpleAscii = isSimpleAscii(rawText);
    }

    private static TextUtils.TruncateAt truncateAt(int ellipsis) {
      switch (ellipsis) {
        case 0: return TextUtils.TruncateAt.END;
        case 1: return TextUtils.TruncateAt.START;
        case 2: return TextUtils.TruncateAt.MIDDLE;
        default: return null;
      }
    }

    private static boolean isSimpleAscii(String s) {
      int len = s.length();
      for (int i = 0; i < len; i++) {
        char c = s.charAt(i);
        if (c < 0x20 || c >= 0x7f) return false;
      }
      return true;
    }

    String plainText() {
      return rawText != null ? rawText : text.toString();
    }

    SpannableStringBuilder ensureSpannable() {
      if (text != null) return text;
      SpannableStringBuilder sb = new SpannableStringBuilder(rawText);
      if (singlePaint != null) {
        final TextPaint src = singlePaint;
        final boolean underline = (singleFlags & 4) != 0;
        final boolean strike = (singleFlags & 8) != 0;
        final float shadowRadius = src.getShadowLayerRadius();
        final float shadowDx = src.getShadowLayerDx();
        final float shadowDy = src.getShadowLayerDy();
        final int shadowColor = src.getShadowLayerColor();
        sb.setSpan(new MetricAffectingSpan() {
          @Override public void updateMeasureState(TextPaint paint) {
            paint.setTypeface(src.getTypeface());
            paint.setTextSize(src.getTextSize());
            paint.setLetterSpacing(src.getLetterSpacing());
          }

          @Override public void updateDrawState(TextPaint paint) {
            updateMeasureState(paint);
            paint.setColor(src.getColor());
            paint.bgColor = src.bgColor;
            paint.setUnderlineText(underline);
            paint.setStrikeThruText(strike);
            if (shadowColor != 0)
              paint.setShadowLayer(shadowRadius, shadowDx, shadowDy, shadowColor);
          }
        }, 0, rawText.length(), Spanned.SPAN_INCLUSIVE_EXCLUSIVE);
        if (lineHeight != null)
          sb.setSpan(lineHeight, 0, rawText.length(), Spanned.SPAN_INCLUSIVE_EXCLUSIVE);
      }
      text = sb;
      return sb;
    }

    private Layout.Alignment baseAlignment(int viewLayoutDirection, boolean flipForRtl) {
      boolean viewRtl = viewLayoutDirection == View.LAYOUT_DIRECTION_RTL;
      switch (gravity) {
        case Gravity.CENTER_HORIZONTAL:
          return Layout.Alignment.ALIGN_CENTER;
        case Gravity.END:
          return Layout.Alignment.ALIGN_OPPOSITE;
        case Gravity.LEFT:
          return flipForRtl ? Layout.Alignment.ALIGN_OPPOSITE : Layout.Alignment.ALIGN_NORMAL;
        case Gravity.RIGHT:
          return flipForRtl ? Layout.Alignment.ALIGN_NORMAL : Layout.Alignment.ALIGN_OPPOSITE;
        default:
          return viewRtl && direction == View.TEXT_DIRECTION_LTR
              ? Layout.Alignment.ALIGN_OPPOSITE : Layout.Alignment.ALIGN_NORMAL;
      }
    }

    private TextDirectionHeuristic textDirection(int viewLayoutDirection) {
      if (direction == View.TEXT_DIRECTION_RTL) return TextDirectionHeuristics.RTL;
      if (direction == View.TEXT_DIRECTION_LTR) return TextDirectionHeuristics.LTR;
      return viewLayoutDirection == View.LAYOUT_DIRECTION_RTL
          ? TextDirectionHeuristics.FIRSTSTRONG_RTL : TextDirectionHeuristics.FIRSTSTRONG_LTR;
    }

    private StaticLayout buildStaticLayout(int outerWidth, int viewLayoutDirection) {
      int width = Math.max(0, outerWidth);
      Layout.Alignment align = baseAlignment(viewLayoutDirection, false);
      TextDirectionHeuristic dir = textDirection(viewLayoutDirection);
      StaticLayout layout = buildWithAlignment(width, align, dir);
      if ((gravity == Gravity.LEFT || gravity == Gravity.RIGHT)
          && layout.getLineCount() > 0
          && layout.getParagraphDirection(0) == Layout.DIR_RIGHT_TO_LEFT) {
        layout = buildWithAlignment(width, baseAlignment(viewLayoutDirection, true), dir);
      }
      return layout;
    }

    private StaticLayout buildWithAlignment(int width, Layout.Alignment align, TextDirectionHeuristic dir) {
      StaticLayout.Builder builder = StaticLayout.Builder
          .obtain(singleSource, 0, singleSource.length(), singlePaint, width)
          .setAlignment(align)
          .setIncludePad(includePadding)
          .setMaxLines(maxLines)
          .setBreakStrategy(singleBreakStrategy)
          .setHyphenationFrequency(singleHyphenationFrequency)
          .setTextDirection(dir);
      if (ellipsis != null) builder.setEllipsize(ellipsis).setEllipsizedWidth(width);
      if (justify) builder.setJustificationMode(Layout.JUSTIFICATION_MODE_INTER_WORD);
      return builder.build();
    }

    private StaticLayout layoutForWidth(int contentWidth, int viewLayoutDirection) {
      if (cachedLayout != null && cachedLayoutDirection == viewLayoutDirection) {
        if (cachedLayoutWidth == contentWidth) return cachedLayout;
        if (cachedSingleLine && cachedLayout.getAlignment() == Layout.Alignment.ALIGN_NORMAL
            && cachedLayout.getParagraphDirection(0) == Layout.DIR_LEFT_TO_RIGHT
            && contentWidth >= cachedMeasuredWidth) {
          return cachedLayout;
        }
      }
      StaticLayout layout = buildStaticLayout(contentWidth, viewLayoutDirection);
      cachedLayout = layout;
      cachedLayoutWidth = contentWidth;
      cachedLayoutDirection = viewLayoutDirection;
      cachedSingleLine = layout.getLineCount() == 1 && layout.getEllipsisCount(0) == 0
          && rawText.indexOf('\n') < 0;
      cachedMeasuredWidth = cachedSingleLine
          ? Math.min(contentWidth, (int) Math.ceil(layout.getLineWidth(0))) : contentWidth;
      return layout;
    }

    boolean drawDirect(Canvas canvas, float density, int viewLayoutDirection, int width, int height) {
      if (singlePaint == null || width <= 0 || height <= 0) return false;
      int left = (int) Math.round(insets[3] * density);
      int top = (int) Math.round(insets[0] * density);
      int right = (int) Math.round(insets[1] * density);
      int bottom = (int) Math.round(insets[2] * density);
      int contentWidth = Math.max(0, width - left - right);
      int contentHeight = Math.max(0, height - top - bottom);
      if (contentWidth == 0 || contentHeight == 0) return true;
      if (simpleSingleLine && (singleFlags & 12) == 0 && lineHeight == null && ellipsis == null
          && (gravity == Gravity.START || gravity == Gravity.LEFT)
          && viewLayoutDirection == View.LAYOUT_DIRECTION_LTR
          && simpleAdvance <= contentWidth && maxLines >= 1) {
        boolean needsClip = simpleHeight > contentHeight || left > 0 || top > 0 || right > 0 || bottom > 0;
        int save = needsClip ? canvas.save() : -1;
        if (needsClip) canvas.clipRect(left, top, width - right, height - bottom);
        canvas.drawText(rawText, left, top + simpleBaseline, singlePaint);
        if (needsClip) canvas.restoreToCount(save);
        return true;
      }
      StaticLayout layout = layoutForWidth(contentWidth, viewLayoutDirection);
      boolean needsClip = layout.getHeight() > contentHeight || left > 0 || top > 0 || right > 0 || bottom > 0;
      int save = canvas.save();
      if (needsClip) canvas.clipRect(left, top, width - right, height - bottom);
      canvas.translate(left, top);
      layout.draw(canvas);
      canvas.restoreToCount(save);
      return true;
    }

    void measureIntrinsicFast(double maximum, double density, double[] out) {
      boolean unbounded = !Double.isFinite(maximum) || maximum >= 1e9;
      int maxWidthPx = unbounded ? Integer.MAX_VALUE : Math.max(0, (int) Math.floor(maximum * density + 1e-4));
      // fast single-line ASCII path without constructing StaticLayout
      if (simpleAscii && !rawText.isEmpty() && maxLines >= 1
          && (unbounded || rawText.length() * singlePaint.getTextSize() * 0.35f <= maxWidthPx)) {
        float advance = simpleSingleLine ? simpleAdvance
            : singlePaint.getRunAdvance(rawText, 0, rawText.length(), 0, rawText.length(), false, rawText.length());
        int ceilAdvance = (int) Math.ceil(advance);
        if (unbounded || ceilAdvance <= maxWidthPx) {
          if (!simpleSingleLine) {
            Paint.FontMetricsInt fm = singlePaint.getFontMetricsInt();
            if (lineHeight != null)
              lineHeight.chooseHeight(rawText, 0, rawText.length(), 0, 0, fm);
            int top = includePadding ? fm.top : fm.ascent;
            int bottom = includePadding ? fm.bottom : fm.descent;
            simpleAdvance = advance;
            simpleHeight = bottom - top;
            simpleBaseline = -top;
            simpleAscent = -top;
            simpleSingleLine = true;
          }
          int measuredWidth = unbounded ? ceilAdvance : Math.min(maxWidthPx, ceilAdvance);
          out[0] = measuredWidth / density;
          out[1] = simpleHeight / density;
          out[2] = simpleBaseline / density;
          out[3] = simpleBaseline / density;
          out[4] = simpleAscent / density;
          out[5] = 1;
          out[6] = (unbounded || ceilAdvance < maxWidthPx) ? 1.0 : 0.0;
          return;
        }
      }
      int outerWidth;
      if (unbounded) {
        if (rawText.isEmpty()) {
          outerWidth = 0;
        } else if (simpleAscii) {
          outerWidth = (int) Math.ceil(singlePaint.getRunAdvance(
              rawText, 0, rawText.length(), 0, rawText.length(), false, rawText.length()));
        } else {
          outerWidth = (int) Math.ceil(Layout.getDesiredWidth(singleSource, singlePaint));
        }
      } else {
        outerWidth = maxWidthPx;
      }
      StaticLayout layout;
      if (cachedLayout != null && cachedLayoutWidth == outerWidth
          && cachedLayoutDirection == View.LAYOUT_DIRECTION_LTR) {
        layout = cachedLayout;
      } else {
        layout = buildStaticLayout(outerWidth, View.LAYOUT_DIRECTION_LTR);
        if (unbounded && simpleAscii && layout.getLineCount() > 1) {
          outerWidth = (int) Math.ceil(Layout.getDesiredWidth(singleSource, singlePaint));
          layout = buildStaticLayout(outerWidth, View.LAYOUT_DIRECTION_LTR);
        }
        cachedLayout = layout;
        cachedLayoutWidth = outerWidth;
        cachedLayoutDirection = View.LAYOUT_DIRECTION_LTR;
      }
      int lines = Math.min(layout.getLineCount(), maxLines);
      boolean singleLine = lines == 1 && layout.getEllipsisCount(0) == 0 && rawText.indexOf('\n') < 0;
      int measuredWidth;
      if (unbounded) {
        measuredWidth = outerWidth;
      } else if (singleLine) {
        measuredWidth = Math.min(outerWidth, (int) Math.ceil(layout.getLineWidth(0)));
      } else if (rawText.indexOf('\n') < 0) {
        measuredWidth = outerWidth;
      } else {
        boolean wrapped = false;
        int widest = 0;
        for (int i = 0; i < lines; i++) {
          if (layout.getEllipsisCount(i) > 0) {
            wrapped = true;
            break;
          }
          int end = layout.getLineEnd(i);
          if (end < rawText.length() && rawText.charAt(end - 1) != '\n') {
            wrapped = true;
            break;
          }
          int w = (int) Math.ceil(layout.getLineWidth(i));
          if (w > widest) widest = w;
        }
        measuredWidth = wrapped ? outerWidth : Math.min(outerWidth, widest);
      }
      cachedSingleLine = singleLine;
      cachedMeasuredWidth = measuredWidth;
      out[0] = measuredWidth / density;
      out[1] = layout.getHeight() / density;
      if (lines > 0) {
        out[2] = layout.getLineBaseline(0) / density;
        out[3] = layout.getLineBaseline(lines - 1) / density;
        out[4] = -layout.getLineAscent(0) / density;
        out[5] = lines;
      } else {
        out[2] = out[3] = out[4] = out[5] = 0;
      }
      out[6] = (singleLine && (unbounded || measuredWidth < outerWidth)) ? 1.0 : 0.0;
    }

    void run(PeachText host, DisplayMetrics metrics, int start, int end, String family, int weight, int flags,
        int color, int background, int shadow, float size, float spacing, float lineHeight,
        float cap, float shadowX, float shadowY, float shadowRadius, String features) {
      float sizePx = TypedValue.applyDimension(
          (flags & 1) != 0 ? TypedValue.COMPLEX_UNIT_SP : TypedValue.COMPLEX_UNIT_DIP, size, metrics);
      if (cap >= 1) sizePx = Math.min(sizePx, size * metrics.density * cap);
      final float pixels = (float) Math.ceil(sizePx);
      Typeface font = host.typefaces.resolve(family, weight, (flags & 2) != 0);
      ensureSpannable().setSpan(new MetricAffectingSpan() {
        @Override public void updateMeasureState(TextPaint paint) {
          paint.setTypeface(font);
          paint.setTextSize(pixels);
          if (Float.isFinite(spacing) && pixels > 0)
            paint.setLetterSpacing(spacing * metrics.density / pixels);
          if (features != null) paint.setFontFeatureSettings(features);
        }

        @Override public void updateDrawState(TextPaint paint) {
          updateMeasureState(paint);
          paint.setColor(color);
          paint.bgColor = background;
          paint.setUnderlineText((flags & 4) != 0);
          paint.setStrikeThruText((flags & 8) != 0);
          if (shadow != 0)
            paint.setShadowLayer(shadowRadius * metrics.density, shadowX * metrics.density,
                shadowY * metrics.density, shadow);
        }
      }, start, end, Spanned.SPAN_INCLUSIVE_EXCLUSIVE);
      if (Float.isFinite(lineHeight) && lineHeight > 0) {
        LineHeight height = new LineHeight((int) Math.ceil(lineHeight * sizePx / size));
        if (start == 0) this.lineHeight = height;
        text.setSpan(height, start, end, Spanned.SPAN_INCLUSIVE_EXCLUSIVE);
      }
    }

    void attachment(int start, int end, int width, int height) {
      attachments.add(start);
      attachmentWidths.add((double) width);
      ensureSpannable().setSpan(new ReplacementSpan() {
        @Override public int getSize(Paint paint, CharSequence content, int from, int to,
            Paint.FontMetricsInt metrics) {
          if (metrics != null) {
            metrics.ascent = metrics.top = -height;
            metrics.descent = metrics.bottom = 0;
          }
          return width;
        }

        @Override public void draw(Canvas canvas, CharSequence content, int from, int to,
            float x, int top, int baseline, int bottom, Paint paint) {}
      }, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    }

    void apply(TextView view, float density, boolean mounted) {
      view.setIncludeFontPadding(includePadding);
      view.setMaxLines(maxLines);
      view.setEllipsize(ellipsis);
      view.setGravity(gravity | Gravity.TOP);
      view.setTextDirection(direction);
      view.setJustificationMode(justify ? Layout.JUSTIFICATION_MODE_INTER_WORD : Layout.JUSTIFICATION_MODE_NONE);
      applyInsets(view, mounted ? density : 0);
      view.setText(ensureSpannable());
    }

    void applyInsets(TextView view, float density) {
      int left = (int) Math.round(insets[3] * density);
      int top = (int) Math.round(insets[0] * density);
      int right = (int) Math.round(insets[1] * density);
      int bottom = (int) Math.round(insets[2] * density);
      if (left != view.getPaddingLeft() || top != view.getPaddingTop()
          || right != view.getPaddingRight() || bottom != view.getPaddingBottom())
        view.setPadding(left, top, right, bottom);
    }
  }

  Paragraph makeSingle(DisplayMetrics metrics, byte[] utf8, int maxLines, int ellipsis,
      int gravity, int direction, boolean justify, boolean includePadding, long revision,
      long paintRevision, double insetTop, double insetRight, double insetBottom, double insetLeft,
      String family, int weight, int flags, int color, int shadow, float size, float spacing,
      float lineHeight, float cap, float shadowX, float shadowY, float shadowRadius) {
    return new Paragraph(this, metrics, utf8, maxLines, ellipsis, gravity, direction, justify,
        includePadding, revision, paintRevision, insetTop, insetRight, insetBottom, insetLeft,
        family, weight, flags, color, shadow, size, spacing, lineHeight, cap, shadowX, shadowY, shadowRadius);
  }

  Paragraph makeAndMeasureSingle(DisplayMetrics metrics, byte[] utf8, int maxLines, int ellipsis,
      int gravity, int direction, boolean justify, boolean includePadding, long revision,
      long paintRevision, double insetTop, double insetRight, double insetBottom, double insetLeft,
      String family, int weight, int flags, int color, int shadow, float size, float spacing,
      float lineHeight, float cap, float shadowX, float shadowY, float shadowRadius,
      double maximum, double[] out) {
    Paragraph paragraph = new Paragraph(this, metrics, utf8, maxLines, ellipsis, gravity, direction, justify,
        includePadding, revision, paintRevision, insetTop, insetRight, insetBottom, insetLeft,
        family, weight, flags, color, shadow, size, spacing, lineHeight, cap, shadowX, shadowY, shadowRadius);
    paragraph.measureIntrinsicFast(maximum, metrics.density, out);
    return paragraph;
  }

  void measureIntrinsic(Paragraph paragraph, DisplayMetrics metrics, double maximum, double[] out) {
    if (paragraph.singlePaint != null) {
      paragraph.measureIntrinsicFast(maximum, metrics.density, out);
      return;
    }
    boolean unbounded = !Double.isFinite(maximum) || maximum >= 1e9;
    Layout layout = layout(paragraph, unbounded ? 0 : maximum, unbounded ? 0 : 2, 0, 0);
    double density = metrics.density;
    int lines = Math.min(layout.getLineCount(), paragraph.maxLines);
    out[0] = measuring.getMeasuredWidth() / density;
    out[1] = measuring.getMeasuredHeight() / density;
    if (lines > 0) {
      out[2] = layout.getLineBaseline(0) / density;
      out[3] = layout.getLineBaseline(lines - 1) / density;
      out[4] = -layout.getLineAscent(0) / density;
      out[5] = lines;
    } else {
      out[2] = out[3] = out[4] = out[5] = 0;
    }
    boolean singleLine = lines == 1 && layout.getEllipsisCount(0) == 0
        && paragraph.plainText().indexOf('\n') < 0
        && (unbounded || measuring.getMeasuredWidth() < Math.floor(maximum * density));
    out[6] = singleLine ? 1.0 : 0.0;
  }

  private Layout layout(Paragraph paragraph, double width, int widthMode, double height, int heightMode) {
    TextView view = ensureMeasuring();
    float density = view.getResources().getDisplayMetrics().density;
    if (measured != paragraph) {
      measured = paragraph;
      paragraph.apply(view, density, false);
    }
    view.measure(spec(width * density, widthMode), spec(height * density, heightMode));
    return view.getLayout();
  }

  private static int spec(double pixels, int mode) {
    if (mode == 0) return View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED);
    int size = (int) (mode == 1 ? Math.ceil(pixels) : Math.floor(pixels));
    return View.MeasureSpec.makeMeasureSpec(Math.max(0, size),
        mode == 1 ? View.MeasureSpec.EXACTLY : View.MeasureSpec.AT_MOST);
  }

  double[] measure(Paragraph paragraph, double width, int widthMode, double height, int heightMode) {
    Layout layout = layout(paragraph, width, widthMode, height, heightMode);
    double density = measuring.getResources().getDisplayMetrics().density;
    int lines = Math.min(layout.getLineCount(), paragraph.maxLines);
    double[] answer = new double[6 + 4 * paragraph.attachments.size()];
    answer[0] = measuring.getMeasuredWidth() / density;
    answer[1] = measuring.getMeasuredHeight() / density;
    if (lines > 0) {
      answer[2] = layout.getLineBaseline(0) / density;
      answer[3] = layout.getLineBaseline(lines - 1) / density;
      answer[4] = -layout.getLineAscent(0) / density;
      answer[5] = lines;
    }
    for (int i = 0; i < paragraph.attachments.size(); i++) {
      int offset = paragraph.attachments.get(i);
      int line = layout.getLineForOffset(offset);
      if (line >= lines) continue;
      int index = 6 + 4 * i;
      double advance = paragraph.attachmentWidths.get(i);
      ReplacementSpan span = paragraph.text.getSpans(offset, offset + 1, ReplacementSpan.class)[0];
      Paint.FontMetricsInt metrics = new Paint.FontMetricsInt();
      span.getSize(layout.getPaint(), paragraph.text, offset, offset + 1, metrics);
      answer[index] = (layout.getPrimaryHorizontal(offset) - (layout.isRtlCharAt(offset) ? advance : 0)) / density;
      answer[index + 1] = (layout.getLineBaseline(line) + metrics.ascent) / density;
      answer[index + 2] = advance / density;
      answer[index + 3] = -metrics.ascent / density;
    }
    return answer;
  }

  int hit(Paragraph paragraph, double width, double height, double x, double y) {
    Layout layout = layout(paragraph, width, 1, height, 1);
    double density = measuring.getResources().getDisplayMetrics().density;
    float px = (float) (x * density);
    int py = (int) (y * density);
    if (py < 0 || py >= layout.getHeight()) return -1;
    int line = layout.getLineForVertical(py);
    if (line >= paragraph.maxLines || px < layout.getLineLeft(line) || px >= layout.getLineRight(line)) return -1;
    return layout.getOffsetForHorizontal(line, px);
  }

  double[] rects(Paragraph paragraph, double width, double height, int start, int end) {
    Layout layout = layout(paragraph, width, 1, height, 1);
    double density = measuring.getResources().getDisplayMetrics().density;
    Path selection = new Path();
    layout.getSelectionPath(start, end, selection);
    Region region = new Region();
    region.setPath(selection, new Region(0, 0, measuring.getMeasuredWidth(), measuring.getMeasuredHeight()));
    RegionIterator iterator = new RegionIterator(region);
    ArrayList<Rect> boxes = new ArrayList<>();
    Rect box = new Rect();
    while (iterator.next(box)) boxes.add(new Rect(box));
    double[] result = new double[boxes.size() * 4];
    for (int i = 0; i < boxes.size(); i++) {
      Rect bounds = boxes.get(i);
      result[i * 4] = bounds.left / density;
      result[i * 4 + 1] = bounds.top / density;
      result[i * 4 + 2] = bounds.width() / density;
      result[i * 4 + 3] = bounds.height() / density;
    }
    return result;
  }

  DisplayMetrics metrics() { return appContext.getResources().getDisplayMetrics(); }
}
