package dev.peach.core;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.drawable.Drawable;
import android.os.Build;
import android.text.Editable;
import android.text.InputFilter;
import android.text.InputType;
import android.text.Layout;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.TextPaint;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.text.method.KeyListener;
import android.text.method.QwertyKeyListener;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputConnectionWrapper;
import android.view.inputmethod.InputMethodManager;
import android.view.inputmethod.TextAttribute;
import android.widget.EditText;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.Arrays;
import java.util.Objects;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;
import java.util.function.LongPredicate;

final class PeachEditText extends EditText {
  private boolean themeHint = true;
  interface EventListener {
    void send(long node, String name, String payload);
  }

  private final long node;
  private final EventListener events;
  private final LongPredicate canStartTouch;
  private final Runnable takeTouch;
  private final Consumer<PeachEditText> selected;
  private final int touchSlop;
  private float pressX, pressY;
  private boolean dragged;
  private int eventCount;
  private int nativeTag = -1;
  private int domRevision = -1;
  private boolean applying;
  private boolean watchContentSize;
  private int contentWidth, contentHeight;
  private String submitBehavior;
  private PeachText.LineHeight lineHeight;
  private final int[] domPadding = new int[4];
  private boolean themeHighlight = true;
  private long selectionRevision = -1;
  // the color the page's ::selection gives the selected text, null for the field's own
  private Integer selectedTextColor;
  // peach_dom_edit_kind, as the core and the iOS editor report edits
  private static final int EDIT_INSERT = 0, EDIT_NEWLINE = 1, EDIT_BACKSPACE = 2,
      EDIT_DELETE = 3, EDIT_PASTE = 4, EDIT_COMPOSITION = 5, COMPOSITION_START = 6,
      COMPOSITION_UPDATE = 7, COMPOSITION_END = 8;
  private boolean inspectPaste;
  private boolean multiline, pasting, composing, refused, textChanged;
  private boolean selectionChanged;
  private String marked;
  private int editKind = -1;
  private String editData;
  private int editDepth, connectionDepth;
  private long domEditGeneration;
  private JSONObject deferredProps;
  private long deferredGeneration;
  private boolean deferredPosted;
  private JSONObject pendingCompositionProps;
  private long pendingCompositionGeneration;
  private int appliedSelectionRevision = -1;
  private final Runnable applyDeferred = () -> {
    deferredPosted = false;
    flushDeferredConfigure();
  };
  private InputFilter.LengthFilter lengthFilter;
  private UnfilteredKeyListener unfilteredKeyListener;
  private final Path selectionPath = new Path();

  private static final KeyListener FULL_KEYBOARD_LISTENER =
      QwertyKeyListener.getInstanceForFullKeyboard();

  // preserves numeric/phone soft keyboard inputType without DigitsKeyListener/DialerKeyListener stripping text
  private static final class UnfilteredKeyListener implements KeyListener {
    private int inputType;

    void setInputType(int inputType) { this.inputType = inputType; }
    @Override public int getInputType() { return inputType; }
    @Override public boolean onKeyDown(View view, Editable text, int keyCode, KeyEvent event) {
      return FULL_KEYBOARD_LISTENER.onKeyDown(view, text, keyCode, event);
    }
    @Override public boolean onKeyUp(View view, Editable text, int keyCode, KeyEvent event) {
      return FULL_KEYBOARD_LISTENER.onKeyUp(view, text, keyCode, event);
    }
    @Override public boolean onKeyOther(View view, Editable text, KeyEvent event) {
      return FULL_KEYBOARD_LISTENER.onKeyOther(view, text, event);
    }
    @Override public void clearMetaKeyState(View view, Editable content, int states) {
      FULL_KEYBOARD_LISTENER.clearMetaKeyState(view, content, states);
    }
  }

  private static boolean isRestrictedClass(int type) {
    int cls = type & InputType.TYPE_MASK_CLASS;
    return cls == InputType.TYPE_CLASS_NUMBER || cls == InputType.TYPE_CLASS_PHONE;
  }

  private CharSequence filterLength(CharSequence source, int start, int end, Spanned dest, int dstart,
      int dend) {
    // html maxlength limits user edits, including paste, but not values written by the page.
    if (lengthFilter == null || (applying && isDOMInput())) return null;
    return lengthFilter.filter(source, start, end, dest, dstart, dend);
  }

  // the dom editor asks the core before each edit, as a browser fires beforeinput
  private CharSequence filterDOMEdit(CharSequence source, int start, int end, Spanned dest, int dstart,
      int dend) {
    if (applying || !isDOMInput()) return null;
    String data = source.subSequence(start, end).toString();
    if (!composing && data.isEmpty() && dstart == dend) return null;
    int kind = EDIT_INSERT;
    if (composing) kind = EDIT_COMPOSITION;
    else if (pasting) kind = EDIT_PASTE;
    else if (data.isEmpty()) kind = dstart >= getSelectionEnd() ? EDIT_DELETE : EDIT_BACKSPACE;
    else if (multiline && "\n".equals(data)) kind = EDIT_NEWLINE;
    editDepth++;
    boolean allowed;
    try {
      allowed = domWillEdit(node, dstart, dend, kind, data);
    } finally {
      editDepth--;
    }
    if (!allowed) {
      refused = true;
      return dest.subSequence(dstart, dend);
    }
    editKind = kind;
    editData = kind == EDIT_BACKSPACE || kind == EDIT_DELETE ? null : data;
    return null;
  }

  // the placeholder's color, null for the theme's
  void setPlaceholderColor(Integer color) {
    if (color != null) setHintTextColor(color);
    else if (themeHint) return;
    themeHint = color == null;
    if (themeHint) applyThemeColors();
  }

  // the color of the band behind selected text, null for the theme's
  private void setSelectionColor(Integer color) {
    if (color != null) setHighlightColor(color);
    else if (themeHighlight) return;
    themeHighlight = color == null;
    if (themeHighlight) applyThemeColors();
  }

  // the activity handles uiMode in place, so the theme's hint and highlight colors resolve again
  private void applyThemeColors() {
    Resources.Theme theme = getResources().newTheme();
    theme.setTo(getContext().getTheme());
    theme.rebase();
    TypedArray values = theme.obtainStyledAttributes(
        new int[] {android.R.attr.textColorHint, android.R.attr.textColorHighlight});
    if (themeHint) setHintTextColor(values.getColorStateList(0));
    if (themeHighlight) setHighlightColor(values.getColor(1, 0));
    values.recycle();
  }

  @Override protected void onConfigurationChanged(Configuration configuration) {
    super.onConfigurationChanged(configuration);
    selectionRevision = -1;
    if (!themeHint && !themeHighlight) return;
    applyThemeColors();
  }

  PeachEditText(Context context, long node, EventListener events, LongPredicate canStartTouch,
      Runnable takeTouch, Consumer<PeachEditText> selected) {
    super(context);
    this.node = node;
    this.events = events;
    this.canStartTouch = canStartTouch;
    this.takeTouch = takeTouch;
    this.selected = selected;
    touchSlop = ViewConfiguration.get(context).getScaledTouchSlop();
    setFilters(new InputFilter[] {this::filterLength, this::filterDOMEdit});
    addTextChangedListener(new TextWatcher() {
      @Override public void beforeTextChanged(CharSequence text, int start, int count, int after) {}
      @Override public void onTextChanged(CharSequence text, int start, int before, int count) {
        if (applying) return;
        if (isDOMInput()) {
          ++domEditGeneration;
          textChanged = true;
          return;
        }
        eventCount++;
        emit("change", textPayload());
      }
      @Override public void afterTextChanged(Editable text) {
        applyLineHeight(text);
        reportContentSize();
        if (textChanged && connectionDepth == 0) didEdit(-1);
      }
    });
    setOnFocusChangeListener((view, focused) -> {
      if (applying) return;
      emit(focused ? "focus" : "blur", textPayload());
      if (!focused) emit("endEditing", textPayload());
    });
    setOnEditorActionListener((view, action, event) -> {
      if ("newline".equals(submitBehavior)) return false;
      if (event != null && event.getKeyCode() == KeyEvent.KEYCODE_ENTER
          && event.getAction() != KeyEvent.ACTION_DOWN) return true;
      emit("submitEditing", textPayload());
      if ("blurAndSubmit".equals(submitBehavior)) blurInput();
      return true;
    });
  }

  private static native boolean domWillEdit(long node, int start, int end, int kind, String data);
  private static native void domDidEdit(long node, String value, int start, int end, int kind,
      String data);
  private static native boolean domComposition(long node, int phase, String data);

  private void didEdit(int kind) {
    if (kind < 0) kind = editKind < 0 ? EDIT_INSERT : editKind;
    String data = editData;
    editKind = -1;
    editData = null;
    textChanged = false;
    editDepth++;
    try {
      String value = getText().toString();
      int anchor = getSelectionStart(), caret = getSelectionEnd();
      int start = Math.min(anchor, caret), end = Math.max(anchor, caret);
      if (start < 0) start = end = value.length();
      domDidEdit(node, value, start, end, kind, data);
    } finally {
      editDepth--;
    }
  }

  private void endComposition(String data) {
    marked = null;
    dispatchComposition(COMPOSITION_END, data);
    flushDeferredConfigure();
    if (pendingCompositionProps != null) {
      JSONObject pending = pendingCompositionProps;
      long generation = pendingCompositionGeneration;
      pendingCompositionProps = null;
      if (generation == domEditGeneration) applyProps(pending, true);
    }
    reportSelection();
  }

  private boolean dispatchComposition(int phase, String data) {
    editDepth++;
    try {
      return domComposition(node, phase, data);
    } finally {
      editDepth--;
    }
  }

  @Override public InputConnection onCreateInputConnection(EditorInfo info) {
    InputConnection target = super.onCreateInputConnection(info);
    return target == null || !isDOMInput() ? target : new DOMInputConnection(target);
  }

  @Override public boolean dispatchKeyEvent(KeyEvent event) {
    if (!isDOMInput()) return super.dispatchKeyEvent(event);
    return performDOMEdit(() -> super.dispatchKeyEvent(event));
  }

  private boolean performDOMEdit(BooleanSupplier operation) {
    connectionDepth++;
    boolean result;
    try {
      result = operation.getAsBoolean();
    } finally {
      connectionDepth--;
    }
    if (connectionDepth == 0) {
      boolean report = selectionChanged;
      selectionChanged = false;
      if (textChanged) didEdit(-1);
      boolean reconfigured = flushDeferredConfigure();
      if (report && !reconfigured && marked == null) reportSelection();
    }
    return result;
  }

  private static native boolean preventPaste(long node, String payload);

  private boolean preventPaste() {
    try {
      ClipData clip = getContext().getSystemService(ClipboardManager.class).getPrimaryClip();
      JSONArray items = new JSONArray();
      for (int i = 0; clip != null && i < clip.getItemCount(); i++) {
        ClipData.Item item = clip.getItemAt(i);
        if (item.getUri() != null) {
          // javascript reads files, not content uris, so the paste copies each one into the cache
          android.content.ContentResolver resolver = getContext().getContentResolver();
          String type = resolver.getType(item.getUri());
          java.io.File dir = new java.io.File(getContext().getCacheDir(), "paste/" + java.util.UUID.randomUUID());
          dir.mkdirs();
          java.io.File file = new java.io.File(dir,
              String.valueOf(item.getUri().getLastPathSegment()).replaceAll("[^\\w.-]", "_"));
          try (java.io.InputStream in = resolver.openInputStream(item.getUri());
               java.io.OutputStream out = new java.io.FileOutputStream(file)) {
            if (in == null) continue;
            byte[] buffer = new byte[65536];
            for (int read; (read = in.read(buffer)) > 0;) out.write(buffer, 0, read);
          } catch (java.io.IOException | SecurityException e) {
            file.delete();
            continue;
          }
          items.put(new JSONObject().put("kind", "file").put("path", file.getAbsolutePath())
              .put("type", type == null ? "" : type));
        } else if (item.getText() != null) {
          items.put(new JSONObject().put("kind", "text").put("text", item.getText().toString()));
        }
      }
      return preventPaste(node, new JSONObject().put("items", items).toString());
    } catch (SecurityException | org.json.JSONException ignored) {
      return false;
    }
  }

  @Override public boolean onTextContextMenuItem(int id) {
    pasting = id == android.R.id.paste || id == android.R.id.pasteAsPlainText;
    try {
      if (pasting && inspectPaste && isEnabled() && preventPaste()) return true;
      if (!isDOMInput()) return super.onTextContextMenuItem(id);
      return performDOMEdit(() -> super.onTextContextMenuItem(id));
    } finally {
      pasting = false;
    }
  }

  // reports an input method's composition to the core, as iOS reports marked text
  private final class DOMInputConnection extends InputConnectionWrapper {
    DOMInputConnection(InputConnection target) { super(target, false); }

    private boolean compose(BooleanSupplier operation, String data) {
      composing = true;
      refused = false;
      connectionDepth++;
      boolean result;
      try {
        result = operation.getAsBoolean();
      } finally {
        composing = false;
        connectionDepth--;
      }
      if (refused) {
        refused = textChanged = false;
        editKind = -1;
        editData = null;
        return false;
      }
      if (result || textChanged) {
        editData = data;
        didEdit(EDIT_COMPOSITION);
      }
      return result;
    }

    private boolean updateComposition(CharSequence text, BooleanSupplier operation) {
      String data = text.toString();
      String previous = marked;
      boolean starting = marked == null;
      if (starting && !dispatchComposition(COMPOSITION_START, null)) return false;
      dispatchComposition(COMPOSITION_UPDATE, data);
      marked = data;
      if (compose(operation, data)) return true;
      if (starting) endComposition("");
      else marked = previous;
      return false;
    }

    private boolean commitComposition(CharSequence text, BooleanSupplier operation) {
      if (marked == null) return performDOMEdit(operation);
      String data = text.toString();
      if (!data.equals(marked)) dispatchComposition(COMPOSITION_UPDATE, data);
      boolean result = compose(operation, data);
      endComposition(result ? data : marked);
      return result;
    }

    @Override public boolean setComposingText(CharSequence text, int position) {
      return updateComposition(text, () -> super.setComposingText(text, position));
    }

    @Override public boolean setComposingText(CharSequence text, int position, TextAttribute attributes) {
      return updateComposition(text, () -> super.setComposingText(text, position, attributes));
    }

    @Override public boolean commitText(CharSequence text, int position) {
      return commitComposition(text, () -> super.commitText(text, position));
    }

    @Override public boolean commitText(CharSequence text, int position, TextAttribute attributes) {
      return commitComposition(text, () -> super.commitText(text, position, attributes));
    }

    @Override public boolean finishComposingText() {
      if (!isDOMInput() || marked == null) return super.finishComposingText();
      String data = marked;
      boolean result = super.finishComposingText();
      endComposition(data);
      return result;
    }

    @Override public boolean deleteSurroundingText(int before, int after) {
      return performDOMEdit(() -> super.deleteSurroundingText(before, after));
    }

    @Override public boolean deleteSurroundingTextInCodePoints(int before, int after) {
      return performDOMEdit(() -> super.deleteSurroundingTextInCodePoints(before, after));
    }

    @Override public boolean sendKeyEvent(KeyEvent event) {
      return performDOMEdit(() -> super.sendKeyEvent(event));
    }
  }

  private String textPayload() {
    return "{\"text\":" + JSONObject.quote(getText().toString())
        + ",\"eventCount\":" + eventCount + "}";
  }

  private void emit(String name, String payload) {
    events.send(node, name, payload);
  }

  @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    super.onLayout(changed, left, top, right, bottom);
    reportContentSize();
  }

  private void reportContentSize() {
    if (!watchContentSize) return;
    Layout layout = getLayout();
    int width = layout == null ? getWidth()
        : layout.getWidth() + getCompoundPaddingLeft() + getCompoundPaddingRight();
    int height = layout == null ? getHeight()
        : layout.getHeight() + getCompoundPaddingTop() + getCompoundPaddingBottom();
    if (width == contentWidth && height == contentHeight) return;
    contentWidth = width;
    contentHeight = height;
    float density = getResources().getDisplayMetrics().density;
    emit("contentSizeChange", "{\"contentSize\":{\"width\":" + width / density
        + ",\"height\":" + height / density + "}}");
  }

  void applyParagraph(PeachText.Paragraph paragraph, float density) {
    paragraph.applyInsets(this, density);
    setIncludeFontPadding(paragraph.includePadding);
    PeachText.LineHeight next = paragraph.lineHeight;
    if (lineHeight == next || lineHeight != null && next != null && lineHeight.pixels == next.pixels)
      return;
    Editable text = getText();
    if (lineHeight != null) text.removeSpan(lineHeight);
    lineHeight = next;
    applyLineHeight(text);
    setParagraphHint(getHint());
  }

  void applyDOMPadding(long core, float density) {
    if (domRevision < 0 || !readDOMPadding(core, node, density, domPadding)) return;
    if (getPaddingLeft() != domPadding[0] || getPaddingTop() != domPadding[1]
        || getPaddingRight() != domPadding[2] || getPaddingBottom() != domPadding[3])
      setPadding(domPadding[0], domPadding[1], domPadding[2], domPadding[3]);
  }

  static native boolean readDOMPadding(long core, long node, float density, int[] padding);

  private void applyLineHeight(Editable text) {
    if (lineHeight != null && text.getSpanStart(lineHeight) < 0)
      text.setSpan(lineHeight, 0, text.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
  }

  private void setParagraphHint(CharSequence hint) {
    if (lineHeight == null || TextUtils.isEmpty(hint)) {
      setHint(hint == null ? null : hint.toString());
    } else {
      SpannableString styled = new SpannableString(hint.toString());
      styled.setSpan(lineHeight, 0, styled.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
      setHint(styled);
    }
  }

  @Override protected void onSelectionChanged(int start, int end) {
    super.onSelectionChanged(start, end);
    if (events != null && start != end && isDOMInput()) {
      selected.accept(this);
      styleSelection();
    }
    if (events == null || applying || marked != null) return;
    if (isDOMInput()) {
      ++domEditGeneration;
      if (connectionDepth > 0) {
        selectionChanged = true;
        return;
      }
    }
    reportSelection();
  }

  void styleSelection() {
    long revision = pseudoRevision(node);
    if (revision == selectionRevision) return;
    selectionRevision = revision;
    int[] colors = readSelectionColors(node);
    setSelectionColor(colors == null ? null : colors[0]);
    Integer text = colors != null && colors.length > 1 ? colors[1] : null;
    if (!Objects.equals(text, selectedTextColor)) invalidate();
    selectedTextColor = text;
  }

  // moves with each restyle of the field's page
  private static native long pseudoRevision(long node);
  // the band's color and, where the page names one, the text's; null while no ::selection of the page applies
  private static native int[] readSelectionColors(long node);

  // android draws selected text in the field's own color, so the selection is drawn apart where the page names one
  @Override protected void onDraw(Canvas canvas) {
    Layout layout = getLayout();
    if (selectedTextColor == null || layout == null || !hasSelection() || !(isFocused() || isPressed())) {
      super.onDraw(canvas);
      return;
    }
    int start = getSelectionStart(), end = getSelectionEnd();
    Path band = selectionPath;
    band.rewind();
    layout.getSelectionPath(Math.min(start, end), Math.max(start, end), band);
    int left = getTotalPaddingLeft(), top = getTotalPaddingTop();
    band.offset(left, top);
    canvas.save();
    canvas.clipOutPath(band);
    super.onDraw(canvas);
    canvas.restore();
    canvas.save();
    // the box a text view clips its own text to
    int x = getScrollX(), y = getScrollY();
    int room = getHeight() - getExtendedPaddingTop() - getExtendedPaddingBottom();
    canvas.clipRect(x + getCompoundPaddingLeft(), y == 0 ? 0 : y + getExtendedPaddingTop(),
        x + getWidth() - getCompoundPaddingRight(),
        y + getHeight() - (y == layout.getHeight() - room ? 0 : getExtendedPaddingBottom()));
    canvas.clipPath(band);
    canvas.drawColor(getHighlightColor());
    canvas.translate(left, top);
    TextPaint paint = layout.getPaint();
    int color = paint.getColor();
    paint.setColor(selectedTextColor);
    layout.draw(canvas);
    paint.setColor(color);
    canvas.restore();
  }

  private void reportSelection() {
    int start = getSelectionStart(), end = getSelectionEnd();
    if (hasFocus() && start >= 0 && end >= 0)
      emit("selectionChange", "{\"selection\":{\"start\":" + start + ",\"end\":" + end + "}}");
  }

  @Override public boolean onTouchEvent(MotionEvent event) {
    int action = event.getActionMasked();
    if (action == MotionEvent.ACTION_DOWN) {
      if (!canStartTouch.test(node)) return false;
      if (isEnabled() && isFocused()) getParent().requestDisallowInterceptTouchEvent(true);
      pressX = event.getX();
      pressY = event.getY();
      dragged = false;
    } else if (action == MotionEvent.ACTION_MOVE)
      dragged |= Math.hypot(event.getX() - pressX, event.getY() - pressY) > touchSlop;
    // the page hears a tap too; a drag or a long press is the field's own, to scroll or select
    if (dragged && isEnabled()) takeTouch.run();
    return super.onTouchEvent(event);
  }

  @Override public boolean performLongClick() {
    boolean handled = super.performLongClick();
    dragged |= handled;
    return handled;
  }

  void configure(JSONObject props) {
    if (marked == null) pendingCompositionProps = null;
    if (editDepth > 0) {
      // app code handling beforeinput or input can synchronously reconfigure this editor
      deferredProps = props;
      deferredGeneration = domEditGeneration;
      if (!deferredPosted) {
        deferredPosted = true;
        post(applyDeferred);
      }
      return;
    }
    deferredProps = null;
    applyProps(props, true);
  }

  private boolean flushDeferredConfigure() {
    JSONObject next = deferredProps;
    if (next == null || editDepth > 0) return false;
    deferredProps = null;
    if (deferredPosted) {
      deferredPosted = false;
      removeCallbacks(applyDeferred);
    }
    return applyProps(next, deferredGeneration == domEditGeneration);
  }

  private boolean applyProps(JSONObject props, boolean allowTextAndSelection) {
    applying = true;
    boolean textOrSelectionApplied = false;
    try {
      nativeTag = props.optInt("_nativeTag", -1);
      int revision = props.optInt("domRevision", -1);
      if (revision != domRevision) {
        eventCount = 0;
        domRevision = revision;
        appliedSelectionRevision = -1;
        pendingCompositionProps = null;
        ++domEditGeneration;
      }
      multiline = props.optBoolean("multiline");
      boolean editable = props.optBoolean("editable", true);
      boolean readOnly = props.optBoolean("readOnly");
      inspectPaste = !readOnly && editable;
      submitBehavior = props.optString("submitBehavior", multiline ? "newline" : "blurAndSubmit");
      setShowSoftInputOnFocus(!readOnly && props.optBoolean("showSoftInputOnFocus", true));
      boolean cursorVisible = !readOnly && !props.optBoolean("caretHidden");
      if (isCursorVisible() != cursorVisible) setCursorVisible(cursorVisible);
      // caret-color; transparent colors the caret away. auto keeps the theme's accent, which is the drawable's own tint
      Drawable cursor = Build.VERSION.SDK_INT >= 29 ? getTextCursorDrawable() : null;
      if (cursor != null) {
        if (props.has("cursorColor")) cursor.mutate().setColorFilter(props.optInt("cursorColor"), PorterDuff.Mode.SRC_IN);
        else cursor.clearColorFilter();
      }
      setSelectAllOnFocus(props.optBoolean("selectTextOnFocus"));
      String hint = props.optString("placeholder", "");
      if (!TextUtils.equals(getHint(), hint)) setParagraphHint(hint);
      // a dom field takes both colors from the page's style
      if (!isDOMInput()) {
        setPlaceholderColor(props.has("placeholderTextColor") ? props.optInt("placeholderTextColor") : null);
        setSelectionColor(props.has("selectionColor") ? props.optInt("selectionColor") : null);
      }
      if (props.has("accessibilityLabel")) setContentDescription(props.optString("accessibilityLabel"));
      int type = inputType(props, multiline);
      boolean allowAllChars = !props.optBoolean("numericOnly") && isRestrictedClass(type);
      if (readOnly) {
        if (getKeyListener() != null) setKeyListener(null);
      } else {
        KeyListener current = getKeyListener();
        boolean hasUnfiltered = current instanceof UnfilteredKeyListener;
        if (getInputType() != type || current == null || hasUnfiltered != allowAllChars) {
          setInputType(type);
          if (allowAllChars) {
            if (unfilteredKeyListener == null) unfilteredKeyListener = new UnfilteredKeyListener();
            unfilteredKeyListener.setInputType(type);
            setKeyListener(unfilteredKeyListener);
          }
        }
      }
      if (isDOMInput() && multiline)
        setGravity((getGravity() & ~Gravity.VERTICAL_GRAVITY_MASK) | Gravity.TOP);
      if (isEnabled() != editable) setEnabled(editable);
      setFocusableInTouchMode(editable && props.optBoolean("focusable", true));
      int maxLines = multiline ? props.optInt("numberOfLines", Integer.MAX_VALUE) : 1;
      if (getMaxLines() != maxLines) setMaxLines(maxLines);
      int ime = imeOptions(props, multiline);
      if (getImeOptions() != ime) setImeOptions(ime);
      int maxLength = props.optInt("maxLength", -1);
      if (maxLength < 0) lengthFilter = null;
      else if (lengthFilter == null || lengthFilter.getMax() != maxLength)
        lengthFilter = new InputFilter.LengthFilter(maxLength);
      configureAutofill(props);
      if (marked == null) pendingCompositionProps = null;
      if (allowTextAndSelection && props.optInt("mostRecentEventCount") == eventCount) {
        if (marked != null) {
          // retain the latest generation-valid controlled update until composition finishes
          pendingCompositionProps = props;
          pendingCompositionGeneration = domEditGeneration;
        } else {
          pendingCompositionProps = null;
          int nextSelectionRevision = props.optInt("selectionRevision", -1);
          boolean applySelection = nextSelectionRevision >= 0
              && nextSelectionRevision != appliedSelectionRevision
              && props.has("selectionStart") && props.has("selectionEnd");
          int selectionStart = applySelection ? props.optInt("selectionStart", -1) : -1;
          int selectionEnd = applySelection ? props.optInt("selectionEnd", -1) : -1;
          String text = props.isNull("text") ? null : props.optString("text");
          textOrSelectionApplied = replaceTextAndSelection(text, selectionStart, selectionEnd);
          if (applySelection) appliedSelectionRevision = nextSelectionRevision;
        }
      }
      boolean shouldWatch = props.optBoolean("onContentSizeChange");
      if (watchContentSize != shouldWatch) {
        watchContentSize = shouldWatch;
        contentWidth = contentHeight = 0;
        reportContentSize();
      }
    } finally {
      applying = false;
    }
    return textOrSelectionApplied;
  }

  // mutate the existing editable in place so android keeps the ime session alive instead of
  // calling InputMethodManager.invalidateInput() and dropping queued keyboard edits
  private boolean replaceTextAndSelection(String text, int selectionStart, int selectionEnd) {
    Editable editable = getText();
    boolean changeText = text != null && (editable == null || !text.contentEquals(editable));
    boolean explicitSelection = selectionStart >= 0 && selectionEnd >= 0;
    if (!changeText && !explicitSelection) return false;
    int prevStart = getSelectionStart();
    int prevEnd = getSelectionEnd();
    beginBatchEdit();
    try {
      if (changeText) {
        if (editable == null) {
          setTextKeepState(text);
        } else {
          BaseInputConnection.removeComposingSpans(editable);
          editable.replace(0, editable.length(), text);
        }
      }
      int length = length();
      int targetStart = explicitSelection ? Math.min(selectionStart, length)
          : (changeText && prevStart >= 0 && prevEnd >= 0 ? Math.min(prevStart, length) : -1);
      int targetEnd = explicitSelection ? Math.min(selectionEnd, length)
          : (changeText && prevStart >= 0 && prevEnd >= 0 ? Math.min(prevEnd, length) : -1);
      if (targetStart >= 0 && targetEnd >= 0
          && (getSelectionStart() != targetStart || getSelectionEnd() != targetEnd)) {
        setSelection(targetStart, targetEnd);
      }
    } finally {
      endBatchEdit();
    }
    return true;
  }

  int nativeTag() { return nativeTag; }

  void restoreEditor(PeachEditText previous, boolean focused) {
    applying = true;
    eventCount = previous.eventCount;
    appliedSelectionRevision = previous.appliedSelectionRevision;
    setText(previous.getText().toString());
    if (focused) focusInput();
    int start = previous.getSelectionStart(), end = previous.getSelectionEnd();
    if (start >= 0 && end >= 0) setSelection(Math.min(start, length()), Math.min(end, length()));
    applying = false;
  }

  boolean isDOMInput() { return domRevision >= 0; }

  void command(String name, JSONArray args) {
    if (editDepth > 0) {
      long generation = domEditGeneration;
      post(() -> {
        // an input event can queue a selection before android receives the next edit.
        if (generation == domEditGeneration || !"setTextAndSelection".equals(name))
          command(name, args);
      });
      return;
    }
    if ("focus".equals(name)) {
      focusInput();
    } else if ("blur".equals(name)) {
      blurInput();
    } else if ("setTextAndSelection".equals(name) && args.optInt(0, -1) == eventCount) {
      applying = true;
      try {
        String text = args.isNull(1) ? null : args.optString(1);
        int start = args.optInt(2, -1);
        int end = args.optInt(3, -1);
        replaceTextAndSelection(text, start, end);
      } finally {
        applying = false;
      }
    }
  }

  void focusInput() {
    if (!requestFocus() || !getShowSoftInputOnFocus()) return;
    InputMethodManager ime = getContext().getSystemService(InputMethodManager.class);
    if (ime != null) post(() -> {
      if (hasFocus()) ime.showSoftInput(this, InputMethodManager.SHOW_IMPLICIT);
    });
  }

  void blurInput() {
    clearFocus();
    InputMethodManager ime = getContext().getSystemService(InputMethodManager.class);
    if (ime != null) ime.hideSoftInputFromWindow(getWindowToken(), 0);
  }

  private static int inputType(JSONObject props, boolean multiline) {
    String keyboard = props.optString("keyboardType");
    boolean secure = props.optBoolean("secureTextEntry");
    switch (keyboard) {
      case "number-pad":
      case "numeric":
      case "decimal-pad":
        int numeric = InputType.TYPE_CLASS_NUMBER;
        if ("numeric".equals(keyboard)) numeric |= InputType.TYPE_NUMBER_FLAG_SIGNED;
        if (!"number-pad".equals(keyboard)) numeric |= InputType.TYPE_NUMBER_FLAG_DECIMAL;
        return secure ? numeric | InputType.TYPE_NUMBER_VARIATION_PASSWORD : numeric;
      case "phone-pad":
        return InputType.TYPE_CLASS_PHONE;
    }
    int text = InputType.TYPE_CLASS_TEXT;
    if (secure) return text | InputType.TYPE_TEXT_VARIATION_PASSWORD;
    if (multiline) text |= InputType.TYPE_TEXT_FLAG_MULTI_LINE;
    if (!props.optBoolean("autoCorrect", true)) text |= InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
    switch (keyboard) {
      case "email-address": return text | InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS;
      case "url": return text | InputType.TYPE_TEXT_VARIATION_URI;
      case "visible-password": return text | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD;
    }
    switch (props.optString("autoCapitalize")) {
      case "characters": return text | InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS;
      case "words": return text | InputType.TYPE_TEXT_FLAG_CAP_WORDS;
      case "sentences": return text | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES;
      default: return text;
    }
  }

  private static int imeOptions(JSONObject props, boolean multiline) {
    int action = multiline && "newline".equals(props.optString("submitBehavior", "newline"))
        ? EditorInfo.IME_FLAG_NO_ENTER_ACTION : EditorInfo.IME_ACTION_DONE;
    switch (props.optString("returnKeyType")) {
      case "go": action = EditorInfo.IME_ACTION_GO; break;
      case "next": action = EditorInfo.IME_ACTION_NEXT; break;
      case "previous": action = EditorInfo.IME_ACTION_PREVIOUS; break;
      case "search": action = EditorInfo.IME_ACTION_SEARCH; break;
      case "send": action = EditorInfo.IME_ACTION_SEND; break;
    }
    if (props.optBoolean("disableFullscreenUI")) action |= EditorInfo.IME_FLAG_NO_FULLSCREEN;
    return action;
  }

  private void configureAutofill(JSONObject props) {
    String hint = props.optString("autoComplete", "");
    switch (hint) {
      case "email": hint = View.AUTOFILL_HINT_EMAIL_ADDRESS; break;
      case "current-password": hint = View.AUTOFILL_HINT_PASSWORD; break;
      case "new-password": hint = "newPassword"; break;
      case "tel": hint = View.AUTOFILL_HINT_PHONE; break;
      case "street-address": hint = View.AUTOFILL_HINT_POSTAL_ADDRESS; break;
      case "off": hint = ""; break;
    }
    String[] hints = hint.isEmpty() ? null : new String[] {hint};
    if (!Arrays.equals(getAutofillHints(), hints)) setAutofillHints(hints);
    int mode = hint.isEmpty() ? IMPORTANT_FOR_AUTOFILL_NO : IMPORTANT_FOR_AUTOFILL_AUTO;
    switch (props.optString("importantForAutofill")) {
      case "yes": mode = IMPORTANT_FOR_AUTOFILL_YES; break;
      case "no": mode = IMPORTANT_FOR_AUTOFILL_NO; break;
      case "yesExcludeDescendants": mode = IMPORTANT_FOR_AUTOFILL_YES_EXCLUDE_DESCENDANTS; break;
      case "noExcludeDescendants": mode = IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS; break;
    }
    if (getImportantForAutofill() != mode) setImportantForAutofill(mode);
  }

  @Override public void draw(Canvas canvas) {
    int saved = PeachBackground.beginDraw(this, canvas);
    super.draw(canvas);
    PeachBackground.endDraw(this, canvas, saved);
  }
}
