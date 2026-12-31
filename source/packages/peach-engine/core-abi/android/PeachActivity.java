package dev.peach.core;

import dev.onejs.onenative.OneNativeBlurView;
import dev.onejs.onenative.OneNativeMaskView;

import android.accessibilityservice.AccessibilityServiceInfo;
import android.app.AlertDialog;
import android.app.UiModeManager;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.content.res.TypedArray;
import android.database.ContentObserver;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.SurfaceTexture;
import android.graphics.drawable.Drawable;
import android.hardware.biometrics.BiometricManager;
import android.hardware.biometrics.BiometricPrompt;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.SystemClock;
import android.provider.Settings;
import android.util.AtomicFile;
import android.util.Base64;
import android.util.DisplayMetrics;
import android.util.SparseArray;
import android.util.SparseIntArray;
import android.util.TypedValue;
import android.view.ActionMode;
import android.view.Display;
import android.view.Surface;
import android.view.ContextThemeWrapper;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.KeyboardShortcutGroup;
import android.view.KeyboardShortcutInfo;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.PixelCopy;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction;
import android.view.inputmethod.BaseInputConnection;
import android.webkit.ValueCallback;
import android.webkit.WebView;
import android.webkit.WebChromeClient.FileChooserParams;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ScrollView;
import android.widget.TextView;
import androidx.activity.OnBackPressedCallback;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.WindowInsetsControllerCompat;
import androidx.recyclerview.widget.RecyclerView;
import androidx.window.layout.WindowMetricsCalculator;
import com.google.android.material.color.DynamicColors;
import com.google.android.material.color.MaterialColors;
import java.io.File;
import java.io.FileDescriptor;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.PrintWriter;
import java.lang.ref.WeakReference;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.WeakHashMap;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;
import org.json.JSONArray;
import org.json.JSONObject;

public class PeachActivity extends PeachActivityBase {
  private static final SparseArray<String> COMMAND_KEYS = new SparseArray<>();
  static final int SCROLL_MOVED = 0;
  static final int SCROLL_DRAG_BEGAN = 1;
  static final int SCROLL_DRAG_ENDED = 2;
  static final int SCROLL_MOMENTUM_BEGAN = 3;
  static final int SCROLL_MOMENTUM_ENDED = 4;
  static final int SCROLL_SOURCE_PROGRAMMATIC = 0;
  static final int SCROLL_SOURCE_USER = 1;
  static final int SCROLL_SOURCE_LAYOUT = 2;
  static {
    for (int index = 0; index < 26; index++)
      COMMAND_KEYS.put(KeyEvent.KEYCODE_A + index, String.valueOf((char) ('a' + index)));
    for (int index = 0; index < 10; index++)
      COMMAND_KEYS.put(KeyEvent.KEYCODE_0 + index, String.valueOf((char) ('0' + index)));
    COMMAND_KEYS.put(KeyEvent.KEYCODE_GRAVE, "`");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_BACKSLASH, "\\");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_LEFT_BRACKET, "[");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_RIGHT_BRACKET, "]");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_COMMA, ",");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_EQUALS, "=");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_MINUS, "-");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_PERIOD, ".");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_APOSTROPHE, "'");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_SEMICOLON, ";");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_SLASH, "/");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_SPACE, " ");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_DPAD_UP, "arrowup");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_DPAD_DOWN, "arrowdown");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_DPAD_LEFT, "arrowleft");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_DPAD_RIGHT, "arrowright");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_MOVE_HOME, "home");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_MOVE_END, "end");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_PAGE_UP, "pageup");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_PAGE_DOWN, "pagedown");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_ESCAPE, "escape");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_FORWARD_DEL, "delete");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_DEL, "backspace");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_TAB, "tab");
    COMMAND_KEYS.put(KeyEvent.KEYCODE_ENTER, "enter");
    for (int code = KeyEvent.KEYCODE_F1; code <= KeyEvent.KEYCODE_F12; code++)
      COMMAND_KEYS.put(code, "f" + (code - KeyEvent.KEYCODE_F1 + 1));
  }

  private final WeakHashMap<InputDevice, SparseIntArray> physicalKeys = new WeakHashMap<>();
  private boolean commandKeysEnabled;
  private boolean choseStatusBarContent;
  private int pageStyle = -1;
  private long handledEnter = -1;
  private CancellationSignal localAuthentication;
  private PeachPasskeys passkeys;
  private PeachPasskeys passkeys() {
    if (passkeys == null) passkeys = new PeachPasskeys(this);
    return passkeys;
  }
  private static final int NOTIFICATION_PERMISSION = 37103;
  private boolean notificationPermissionPending;
  private org.json.JSONObject lastNotificationResponse;
  private final java.util.Map<String, org.json.JSONObject> pendingNotificationResponses =
      new java.util.LinkedHashMap<>();
  private final ClipboardManager.OnPrimaryClipChangedListener commandClipboardChanged = () -> {
    if (this.attached && commandKeysEnabled) commandStateChanged();
  };

  @SuppressWarnings("unused")
  private void setCommandKeysEnabled(boolean enabled) {
    if (commandKeysEnabled == enabled) return;
    commandKeysEnabled = enabled;
    ClipboardManager clipboard = getSystemService(ClipboardManager.class);
    if (enabled) clipboard.addPrimaryClipChangedListener(commandClipboardChanged);
    else clipboard.removePrimaryClipChangedListener(commandClipboardChanged);
  }

  private static int keyCodeAtLocation(InputDevice device, int location) {
    if (Build.VERSION.SDK_INT >= 33 && device != null) {
      int code = device.getKeyCodeForKeyLocation(location);
      if (code != KeyEvent.KEYCODE_UNKNOWN) return code;
    }
    return location;
  }

  private int physicalKeyLocation(KeyEvent event) {
    int code = event.getKeyCode();
    if (code == KeyEvent.KEYCODE_UNKNOWN || Build.VERSION.SDK_INT < 33) return code;
    InputDevice device = event.getDevice();
    if (device == null || device.isVirtual()) return code;
    SparseIntArray locations = physicalKeys.get(device);
    if (locations == null) {
      // inputmanager replaces the inputdevice when its keyboard layout changes.
      locations = new SparseIntArray(COMMAND_KEYS.size());
      for (int index = 0; index < COMMAND_KEYS.size(); index++) {
        int location = COMMAND_KEYS.keyAt(index);
        int mapped = device.getKeyCodeForKeyLocation(location);
        if (mapped != KeyEvent.KEYCODE_UNKNOWN) locations.put(mapped, location);
      }
      physicalKeys.put(device, locations);
    }
    return locations.get(code, code);
  }

  private static String domKeyCode(int code) {
    if (code >= KeyEvent.KEYCODE_A && code <= KeyEvent.KEYCODE_Z)
      return "Key" + (char) ('A' + code - KeyEvent.KEYCODE_A);
    if (code >= KeyEvent.KEYCODE_0 && code <= KeyEvent.KEYCODE_9)
      return "Digit" + (char) ('0' + code - KeyEvent.KEYCODE_0);
    if (code >= KeyEvent.KEYCODE_F1 && code <= KeyEvent.KEYCODE_F12)
      return "F" + (code - KeyEvent.KEYCODE_F1 + 1);
    switch (code) {
      case KeyEvent.KEYCODE_GRAVE: return "Backquote";
      case KeyEvent.KEYCODE_BACKSLASH: return "Backslash";
      case KeyEvent.KEYCODE_LEFT_BRACKET: return "BracketLeft";
      case KeyEvent.KEYCODE_RIGHT_BRACKET: return "BracketRight";
      case KeyEvent.KEYCODE_COMMA: return "Comma";
      case KeyEvent.KEYCODE_EQUALS: return "Equal";
      case KeyEvent.KEYCODE_MINUS: return "Minus";
      case KeyEvent.KEYCODE_PERIOD: return "Period";
      case KeyEvent.KEYCODE_APOSTROPHE: return "Quote";
      case KeyEvent.KEYCODE_SEMICOLON: return "Semicolon";
      case KeyEvent.KEYCODE_SLASH: return "Slash";
      case KeyEvent.KEYCODE_SPACE: return "Space";
      case KeyEvent.KEYCODE_DPAD_UP: return "ArrowUp";
      case KeyEvent.KEYCODE_DPAD_DOWN: return "ArrowDown";
      case KeyEvent.KEYCODE_DPAD_LEFT: return "ArrowLeft";
      case KeyEvent.KEYCODE_DPAD_RIGHT: return "ArrowRight";
      case KeyEvent.KEYCODE_MOVE_HOME: return "Home";
      case KeyEvent.KEYCODE_MOVE_END: return "End";
      case KeyEvent.KEYCODE_PAGE_UP: return "PageUp";
      case KeyEvent.KEYCODE_PAGE_DOWN: return "PageDown";
      case KeyEvent.KEYCODE_ESCAPE: return "Escape";
      case KeyEvent.KEYCODE_FORWARD_DEL: return "Delete";
      case KeyEvent.KEYCODE_DEL: return "Backspace";
      case KeyEvent.KEYCODE_TAB: return "Tab";
      case KeyEvent.KEYCODE_ENTER: return "Enter";
      case KeyEvent.KEYCODE_NUMPAD_ENTER: return "NumpadEnter";
      case KeyEvent.KEYCODE_SHIFT_LEFT: return "ShiftLeft";
      case KeyEvent.KEYCODE_SHIFT_RIGHT: return "ShiftRight";
      case KeyEvent.KEYCODE_CTRL_LEFT: return "ControlLeft";
      case KeyEvent.KEYCODE_CTRL_RIGHT: return "ControlRight";
      case KeyEvent.KEYCODE_ALT_LEFT: return "AltLeft";
      case KeyEvent.KEYCODE_ALT_RIGHT: return "AltRight";
      case KeyEvent.KEYCODE_META_LEFT: return "MetaLeft";
      case KeyEvent.KEYCODE_META_RIGHT: return "MetaRight";
      case KeyEvent.KEYCODE_CAPS_LOCK: return "CapsLock";
      default: return "";
    }
  }

  private static String domKey(KeyEvent event) {
    String code = domKeyCode(event.getKeyCode());
    switch (code) {
      case "Space": return " ";
      case "NumpadEnter": return "Enter";
      case "ShiftLeft": case "ShiftRight": return "Shift";
      case "ControlLeft": case "ControlRight": return "Control";
      case "AltLeft": case "AltRight": return "Alt";
      case "MetaLeft": case "MetaRight": return "Meta";
      case "ArrowUp": case "ArrowDown": case "ArrowLeft": case "ArrowRight":
      case "Home": case "End": case "PageUp": case "PageDown": case "Escape":
      case "Backspace": case "Delete": case "Tab": case "Enter": case "CapsLock":
        return code;
      default:
        if (event.getKeyCode() >= KeyEvent.KEYCODE_F1 && event.getKeyCode() <= KeyEvent.KEYCODE_F12)
          return code;
        int character = event.getUnicodeChar(event.getMetaState() & ~(KeyEvent.META_CTRL_MASK | KeyEvent.META_META_MASK));
        if (character < 0) return "Dead";
        return character == 0 ? "Unidentified" : new String(Character.toChars(character));
    }
  }

  private boolean isHardwareKey(KeyEvent event, View focused) {
    int action = event.getAction();
    return attached && (action == KeyEvent.ACTION_DOWN || action == KeyEvent.ACTION_UP) &&
        (event.getFlags() & KeyEvent.FLAG_SOFT_KEYBOARD) == 0 &&
        event.getKeyCode() != KeyEvent.KEYCODE_BACK && !(focused instanceof android.webkit.WebView);
  }

  private static boolean composing(View focused) {
    return focused instanceof PeachEditText &&
        BaseInputConnection.getComposingSpanStart(((PeachEditText) focused).getText()) >= 0;
  }

  private static int keyModifiers(KeyEvent event) {
    return (event.isShiftPressed() ? 1 : 0) | (event.isCtrlPressed() ? 2 : 0) |
        (event.isAltPressed() ? 4 : 0) | (event.isMetaPressed() ? 8 : 0);
  }

  private boolean routeHardwareKey(KeyEvent event, View focused) {
    String key = domKey(event);
    boolean handled = deliverKey(event.getAction(), key, domKeyCode(physicalKeyLocation(event)),
        keyModifiers(event) | (event.isCapsLockOn() ? 16 : 0), event.getRepeatCount() != 0,
        composing(focused), event.getEventTime());
    // EditText advances focus on release even when the page consumed the press.
    if ("Enter".equals(key)) {
      if (event.getAction() == KeyEvent.ACTION_UP) return handled || handledEnter == event.getDownTime();
      if (event.getRepeatCount() == 0) handledEnter = handled ? event.getDownTime() : -1;
    }
    return handled;
  }

  boolean dispatchPeachKeyPreIme(KeyEvent event, View focused) {
    // the dispatcher cancels keys that were held when a native window loses focus.
    return !event.isCanceled() && isHardwareKey(event, focused) && routeHardwareKey(event, focused);
  }

  boolean dispatchPeachCommand(KeyEvent event, View focused, boolean shortcutEvent) {
    if (!commandKeysEnabled || !isHardwareKey(event, focused) || composing(focused) ||
        event.getAction() != KeyEvent.ACTION_DOWN || event.getRepeatCount() != 0) return false;
    int modifiers = keyModifiers(event);
    if (shortcutEvent != (modifiers != 0)) return false;
    String shortcut = COMMAND_KEYS.get(physicalKeyLocation(event));
    return shortcut != null && deliverCommandKey(shortcut, modifiers);
  }

  @Override public boolean dispatchKeyEvent(KeyEvent event) {
    return super.dispatchKeyEvent(event) || dispatchPeachCommand(event, getCurrentFocus(), false);
  }

  @Override public boolean dispatchKeyShortcutEvent(KeyEvent event) {
    // ViewRootImpl sends modified keys here after dispatchKeyEvent; TextView edits here.
    return super.dispatchKeyShortcutEvent(event) || dispatchPeachCommand(event, getCurrentFocus(), true);
  }

  @Override public void onProvideKeyboardShortcuts(List<KeyboardShortcutGroup> groups,
      android.view.Menu menu, int deviceId) {
    super.onProvideKeyboardShortcuts(groups, menu, deviceId);
    if (!attached || !commandKeysEnabled) return;
    String json = commandShortcuts();
    if (json == null) return;
    InputDevice device = InputDevice.getDevice(deviceId);
    try {
      JSONArray commands = new JSONArray(json);
      List<KeyboardShortcutInfo> shortcuts = new ArrayList<>();
      for (int index = 0; index < commands.length(); index++) {
        JSONObject command = commands.getJSONObject(index);
        JSONObject shortcut = command.getJSONObject("shortcut");
        String key = shortcut.getString("key");
        String label = command.getString("label");
        int flags = shortcut.getInt("modifiers");
        int modifiers = ((flags & 1) != 0 ? KeyEvent.META_SHIFT_ON : 0) |
            ((flags & 2) != 0 ? KeyEvent.META_CTRL_ON : 0) |
            ((flags & 4) != 0 ? KeyEvent.META_ALT_ON : 0) |
            ((flags & 8) != 0 ? KeyEvent.META_META_ON : 0);
        int code = KeyEvent.KEYCODE_UNKNOWN;
        for (int indexOfKey = 0; indexOfKey < COMMAND_KEYS.size(); indexOfKey++) {
          if (!key.equals(COMMAND_KEYS.valueAt(indexOfKey))) continue;
          code = keyCodeAtLocation(device, COMMAND_KEYS.keyAt(indexOfKey));
          break;
        }
        if (code != KeyEvent.KEYCODE_UNKNOWN)
          shortcuts.add(new KeyboardShortcutInfo(label, code, modifiers));
      }
      if (!shortcuts.isEmpty()) groups.add(new KeyboardShortcutGroup(getTitle(), shortcuts));
    } catch (org.json.JSONException error) {
      throw new IllegalStateException("Invalid One command shortcuts", error);
    }
  }

  @SuppressWarnings("unused") // called by the native runtime
  private boolean commandRole(String role, boolean perform) {
    View focused = getCurrentFocus();
    if (!(focused instanceof TextView)) return false;
    TextView field = (TextView) focused;
    int action;
    switch (role) {
      case "undo": action = android.R.id.undo; break;
      case "redo": action = android.R.id.redo; break;
      case "cut": action = android.R.id.cut; break;
      case "copy": action = android.R.id.copy; break;
      case "paste": action = android.R.id.paste; break;
      case "pasteAndMatchStyle": action = android.R.id.pasteAsPlainText; break;
      case "selectAll": action = android.R.id.selectAll; break;
      default: return false;
    }
    if ((action == android.R.id.paste || action == android.R.id.pasteAsPlainText) &&
        (!field.isEnabled() || !field.onCheckIsTextEditor() ||
         !getSystemService(ClipboardManager.class).hasPrimaryClip())) return false;
    if (perform) return field.onTextContextMenuItem(action);
    if (action == android.R.id.copy || action == android.R.id.cut) return field.hasSelection();
    if (action == android.R.id.selectAll) return field.length() > 0;
    return field.onCheckIsTextEditor();
  }
  private FrameLayout root;

  @SuppressWarnings("unused") // called by the native runtime
  private void copySelection(String value) {
    getSystemService(ClipboardManager.class).setPrimaryClip(android.content.ClipData.newPlainText(null, value));
  }
  private PeachMount mount;
  private final Rect shaderClip = new Rect();
  private PeachImageLoader imageLoader;
  private NativeSources nativeSources;
  private PeachMediaPicker media;
  private PeachClipboard clipboard;
  private PeachBattery battery;
  private PeachDevice device;
  private PeachNetwork network;
  private PeachDisplay display;
  private PeachShare share;
  private PeachHost host;
  private PeachFonts fonts;
  private PeachMotion motion;
  private PeachLocation location;
  private PeachImageManipulator imageManipulator;
  private PeachContacts contacts;
  private PeachCalendar calendar;
  private PeachPrint print;
  private PeachQuickActions quickActions;
  private PeachShareTarget shareTarget;
  private PeachDeviceAttestation deviceAttestation;
  private PeachPhotoLibrary photoLibrary;
  private PeachPictureInPicture pictureInPicture;
  private PeachScreenCapture screenCapture;
  interface Purchases {
    void call(String method, JSONObject options, BiConsumer<String, String> reply);
    void resume();
    void close();
  }
  private Purchases purchases;
  private PeachAppIcon appIcon;
  private PeachBrowser browser;
  private PeachSecureStore secureStore;
  private PeachSpeech speech;
  private PeachSpeechSynthesis synthesis;
  private PeachAudio audio;
  private PeachLanguageModel languageModel;

  interface NativeSources {
    void call(String payload, BiConsumer<String, String> reply);
    void close();
  }
  private AccessibilityManager accessibility;
  private ArrayList<Runnable> accessibilityEvents;
  private boolean attached;
  // true when this activity was freshly launched or received a new intent before attach,
  // false when Android restored it across a configuration change
  private boolean freshLink;
  private boolean resumed;
  private PeachWindowRate windowRate;
  private final Runnable idleTrim = () -> { if (attached) trimMemory(false); };
  private boolean reactKeyboardVisible;
  private int reactKeyboardHeight;
  private WeakReference<PeachEditText> lastKeyboardEditor = new WeakReference<>(null);
  private MotionEvent dispatchingTouch;
  private float dispatchingTouchX;
  private long[] pressPath;
  private float pressX, pressY;
  private long touchRoot;
  private float dispatchingTouchY;
  private boolean nativeOwnsTouch;
  // reports from native fields the page has not heard yet
  private int inputReports;
  private final PeachReports reports = new PeachReports(
      () -> Looper.myLooper() == Looper.getMainLooper(), report -> root.post(report), this::requestFrame);
  private boolean scrollClaimedCoreTouch;
  private float panX;
  private float panY;
  private int touchSlop;
  private int nextScrollTargetId;
  private final SparseArray<GestureScrollTarget> scrollTargets = new SparseArray<>();
  private final WeakHashMap<View, GestureScrollHold> scrollHolds = new WeakHashMap<>();

  // android 14's contrast types stay out of the activity: older releases cannot verify a class
  // that names them ahead of time, so they check and interpret all of it at every launch
  private static final class ContrastWatch {
    private final UiModeManager manager;
    private final UiModeManager.ContrastChangeListener changed;

    ContrastWatch(PeachActivity activity) {
      manager = activity.getSystemService(UiModeManager.class);
      changed = contrast -> activity.attachDevice();
      manager.addContrastChangeListener(activity.getMainExecutor(), changed);
    }

    boolean high() { return manager.getContrast() > 0f; }

    void close() { manager.removeContrastChangeListener(changed); }
  }

  // android 13's listener stays out of the activity for ahead-of-time verification on older releases
  private static final class AccessibilityServicesWatch {
    private final AccessibilityManager manager;
    private final AccessibilityManager.AccessibilityServicesStateChangeListener changed;

    AccessibilityServicesWatch(AccessibilityManager manager, Runnable onChange) {
      this.manager = manager;
      changed = ignored -> onChange.run();
      manager.addAccessibilityServicesStateChangeListener(changed);
    }

    void close() { manager.removeAccessibilityServicesStateChangeListener(changed); }
  }

  private static final class GestureScrollTarget {
    final WeakReference<View> viewRef;

    GestureScrollTarget(View view) {
      this.viewRef = new WeakReference<>(view);
    }

    View view() {
      return viewRef.get();
    }
  }

  private static final class GestureScrollHold {
    boolean holdX;
    boolean holdY;
    int heldX;
    int heldY;
    int savedOverScrollMode = -1;
    boolean clamping;
    RecyclerView.OnScrollListener recyclerListener;
    View.OnScrollChangeListener scrollListener;
  }
  private boolean holdSplash;
  private boolean fadeSplash;
  private SensorManager sensors;
  private Sensor hinge;
  private float hingeAngle = Float.NaN;
  private final SensorEventListener hingeListener = new SensorEventListener() {
    @Override public void onSensorChanged(SensorEvent event) {
      hingeAngle = event.values[0];
      if (attached) reportHinge(hingeAngle);
    }

    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) {}
  };
  // alternate-icon launches arrive via OneIconLauncherActivity instead of the home launcher, so
  // android finishes the root activity on Back unless we move the task to back explicitly
  private final OnBackPressedCallback rootBack = new OnBackPressedCallback(false) {
    @Override public void handleOnBackPressed() {
      if (isTaskRoot()) {
        moveTaskToBack(false);
        return;
      }
      setEnabled(false);
      getOnBackPressedDispatcher().onBackPressed();
      setEnabled(true);
    }
  };
  // on while the page decides a back press; otherwise the stacks' fragment managers take it
  private final OnBackPressedCallback pageBack = new OnBackPressedCallback(false) {
    @Override public void handleOnBackPressed() {
      deliverBack();
      requestFrame();
    }
  };
  private AlertDialog alert;
  private int webFileRequestCode = 0x7000;

  private final Context[] materialContexts = new Context[4];

  private String materialColor(String role, boolean dynamic, boolean dark) {
    // without dynamic color the app theme is the baseline palette, so dynamic roles read it
    if (role.isEmpty()) return null;
    dynamic = dynamic && DynamicColors.isDynamicColorAvailable();
    int id;
    switch (role) {
      case "background": id = android.R.attr.colorBackground; break;
      case "onSecondaryContainer": id = com.google.android.material.R.attr.colorOnSecondaryContainer; break;
      case "onSurface": id = com.google.android.material.R.attr.colorOnSurface; break;
      default:
        String attribute = "color" + Character.toUpperCase(role.charAt(0)) + role.substring(1);
        id = getResources().getIdentifier(attribute, "attr", getPackageName());
    }
    if (id == 0) return null;
    int slot = (dynamic ? 2 : 0) | (dark ? 1 : 0);
    Context themed = materialContexts[slot];
    if (themed == null) {
      themed = new ContextThemeWrapper(this, materialTheme(dynamic, dark));
      materialContexts[slot] = themed;
    }
    Integer color = MaterialColors.getColorOrNull(themed, id);
    return color == null ? null : String.format(Locale.ROOT, "#%06x", color & 0xffffff);
  }

  static int materialTheme(Context context) {
    boolean dark = (context.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
        == Configuration.UI_MODE_NIGHT_YES;
    return materialTheme(DynamicColors.isDynamicColorAvailable(), dark);
  }

  private static int materialTheme(boolean dynamic, boolean dark) {
    return dynamic
        ? (dark ? com.google.android.material.R.style.Theme_Material3_DynamicColors_Dark
            : com.google.android.material.R.style.Theme_Material3_DynamicColors_Light)
        : (dark ? com.google.android.material.R.style.Theme_Material3_Dark
            : com.google.android.material.R.style.Theme_Material3_Light);
  }
  private PeachWebView webFileOwner;
  private ValueCallback<Uri[]> webFileResult;
  private PeachMenu menu;
  private PeachMenu menu() {
    if (menu == null) menu = new PeachMenu();
    return menu;
  }
  private PeachMediaPicker media() {
    if (media == null) media = new PeachMediaPicker(this);
    return media;
  }
  private PeachDevice device() {
    if (device == null) device = new PeachDevice(this, this::emitNativeSourceEvent);
    return device;
  }
  private PeachBattery battery() {
    if (battery == null) battery = new PeachBattery(this, this::emitNativeSourceEvent);
    return battery;
  }
  private PeachNetwork network() {
    if (network == null) network = new PeachNetwork(this, this::emitNativeSourceEvent);
    return network;
  }
  private PeachDisplay display() {
    if (display == null) display = new PeachDisplay(this, this::emitNativeSourceEvent);
    return display;
  }
  private PeachShare share() {
    if (share == null) share = new PeachShare(this);
    return share;
  }
  private PeachClipboard clipboard() {
    if (clipboard == null) clipboard = new PeachClipboard(this, this::emitNativeSourceEvent);
    return clipboard;
  }
  private SensorManager sensors() {
    if (sensors == null) sensors = getSystemService(SensorManager.class);
    return sensors;
  }
  private PeachMotion motion() {
    if (motion == null) motion = new PeachMotion(sensors(), this::emitNativeSourceEvent);
    return motion;
  }
  private PeachLocation location() {
    if (location == null) location = new PeachLocation(this, this::emitNativeSourceEvent);
    return location;
  }
  private PeachContacts contacts() {
    if (contacts == null) contacts = new PeachContacts(this);
    return contacts;
  }
  private PeachCalendar calendar() {
    if (calendar == null) calendar = new PeachCalendar(this);
    return calendar;
  }
  private PeachQuickActions quickActions() {
    if (quickActions == null) quickActions = new PeachQuickActions(this, this::emitNativeSourceEvent);
    return quickActions;
  }
  private PeachShareTarget shareTarget() {
    if (shareTarget == null) shareTarget = new PeachShareTarget(this);
    return shareTarget;
  }
  private PeachDeviceAttestation deviceAttestation() {
    if (deviceAttestation == null) deviceAttestation = new PeachDeviceAttestation(this);
    return deviceAttestation;
  }
  private PeachPhotoLibrary photoLibrary() {
    if (photoLibrary == null) photoLibrary = new PeachPhotoLibrary(this);
    return photoLibrary;
  }
  private PeachPictureInPicture pictureInPicture() {
    if (pictureInPicture == null) pictureInPicture = new PeachPictureInPicture(this, this::emitNativeSourceEvent);
    return pictureInPicture;
  }
  private PeachSecureStore secureStore() {
    if (secureStore == null) secureStore = new PeachSecureStore(this);
    return secureStore;
  }
  private PeachSpeech speech() {
    if (speech == null) speech = new PeachSpeech(this, this::emitNativeSourceEvent);
    return speech;
  }
  private PeachSpeechSynthesis synthesis() {
    if (synthesis == null) synthesis = new PeachSpeechSynthesis(this, this::emitNativeSourceEvent);
    return synthesis;
  }
  private PeachAudio audio() {
    if (audio == null) audio = new PeachAudio(this, this::emitNativeSourceEvent);
    return audio;
  }
  private PeachLanguageModel languageModel() {
    if (languageModel == null) languageModel = new PeachLanguageModel();
    return languageModel;
  }
  private PeachScreenCapture screenCapture() {
    if (screenCapture == null) {
      screenCapture = new PeachScreenCapture(this, mount::view, this::emitNativeSourceEvent);
      if (started) screenCapture.setStarted(true);
    }
    return screenCapture;
  }
  private PeachWindowRate windowRate() {
    if (windowRate == null) windowRate = new PeachWindowRate(getWindow());
    return windowRate;
  }
  private boolean started;
  private final PeachFrameLoop frames = new PeachFrameLoop(() -> root, this::displayRefreshMs,
      (vsync, refresh, shown) -> { if (attached) frame(vsync, refresh, shown); },
      // an ask lays the window out, and the first frame is drawn in a layout
      () -> { if (!root.isInLayout()) windowRate().moved(); });

  @SuppressWarnings("deprecation")
  private double displayRefreshMs() {
    Display current = Build.VERSION.SDK_INT >= Build.VERSION_CODES.R
        ? getDisplay()
        : getWindowManager().getDefaultDisplay();
    float hz = current != null ? current.getRefreshRate() : 0;
    return hz > 0 ? 1000.0 / hz : 0;
  }
  private PeachSkinRipple skinRipple;
  private PeachSkinRipple skinRipple() {
    if (skinRipple == null) skinRipple = new PeachSkinRipple(root, frames, new PeachSkinRipple.Shader() {
      @Override public boolean prepare(Bitmap image, String source) { return prepareSkinRipple(image, source); }
      @Override public void setSurface(Surface surface) {
        setSkinRippleSurface(surface);
        requestFrame();
      }
      @Override public boolean draw(float seconds) { return drawSkinRipple(seconds); }
      @Override public void release() { releaseSkinRipple(); }
    });
    return skinRipple;
  }
  private final Handler runtimeHandler = new Handler(Looper.getMainLooper());
  private boolean accessibilityTree;
  private AccessibilityServicesWatch accessibilityServices;
  private final AccessibilityManager.AccessibilityStateChangeListener accessibilityChanged =
      enabled -> refreshAccessibilityTree();
  private final AccessibilityManager.TouchExplorationStateChangeListener touchExplorationChanged =
      enabled -> refreshAccessibilityTree();

  private static boolean sameAccessibilityService(
      String token, android.content.ComponentName target, AccessibilityServiceInfo info) {
    if (info == null) return false;
    String id = info.getId();
    if (token.equals(id)) return true;
    if (target == null || id == null) return false;
    return target.equals(android.content.ComponentName.unflattenFromString(id));
  }

  // gesture-only services set isEnabled() without requesting window content, so keep elision and
  // lightweight text views unless a service reads the accessibility tree
  private boolean computeAccessibilityTree() {
    if (accessibility == null || !accessibility.isEnabled()) return false;
    if (accessibility.isTouchExplorationEnabled()) return true;
    List<AccessibilityServiceInfo> services = accessibility.getEnabledAccessibilityServiceList(
        AccessibilityServiceInfo.FEEDBACK_ALL_MASK);
    if (services != null) {
      for (int index = 0; index < services.size(); index++) {
        AccessibilityServiceInfo info = services.get(index);
        if (info == null || (info.getCapabilities()
            & AccessibilityServiceInfo.CAPABILITY_CAN_RETRIEVE_WINDOW_CONTENT) != 0)
          return true;
      }
    }
    // pre-AOSP 9b42ce714f4c omits feedbackType=0 services from FEEDBACK_ALL_MASK even when other
    // services are enabled, so cross-check any enabled component missing from services
    String enabled = Settings.Secure.getString(
        getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES);
    if (enabled == null || enabled.isEmpty()) return services == null || services.isEmpty();
    List<AccessibilityServiceInfo> installed = null;
    for (String token : enabled.split(":")) {
      if (token.isEmpty()) continue;
      android.content.ComponentName target = android.content.ComponentName.unflattenFromString(token);
      boolean inServices = false;
      if (services != null) {
        for (int index = 0; index < services.size(); index++) {
          if (sameAccessibilityService(token, target, services.get(index))) {
            inServices = true;
            break;
          }
        }
      }
      if (inServices) continue;
      if (installed == null) {
        installed = accessibility.getInstalledAccessibilityServiceList();
        if (installed == null || installed.isEmpty()) return true;
      }
      boolean matched = false;
      for (int index = 0; index < installed.size(); index++) {
        AccessibilityServiceInfo info = installed.get(index);
        if (sameAccessibilityService(token, target, info)) {
          matched = true;
          if ((info.getCapabilities()
              & AccessibilityServiceInfo.CAPABILITY_CAN_RETRIEVE_WINDOW_CONTENT) != 0)
            return true;
          break;
        }
      }
      if (!matched) return true;
    }
    return false;
  }

  private void refreshAccessibilityTree() {
    boolean next = computeAccessibilityTree();
    if (next == accessibilityTree) return;
    accessibilityTree = next;
    requestFrame();
  }
  private final ContentObserver animatorScaleChanged = new ContentObserver(new Handler(Looper.getMainLooper())) {
    @Override public void onChange(boolean selfChange) { attachDevice(); }
  };
  private ContrastWatch contrast;

  static class HardwareKeyFrame extends dev.onejs.onenative.OneNativeBackdropGroup {
    private final PeachActivity activity;

    HardwareKeyFrame(PeachActivity activity) {
      this(activity, activity);
    }

    HardwareKeyFrame(PeachActivity activity, Context context) {
      super(context);
      this.activity = activity;
      setFocusableInTouchMode(true);
      if (Build.VERSION.SDK_INT >= 26) setDefaultFocusHighlightEnabled(false);
    }

    // focus is for hardware keys alone; an accessibility-focusable frame makes TalkBack merge plain text inside it
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      info.setFocusable(false);
      info.removeAction(AccessibilityAction.ACTION_FOCUS);
    }

    @Override protected void onAttachedToWindow() {
      super.onAttachedToWindow();
      if (!hasFocus()) requestFocus();
    }

    @Override public boolean dispatchKeyEventPreIme(KeyEvent event) {
      return activity.dispatchPeachKeyPreIme(event, findFocus()) || super.dispatchKeyEventPreIme(event);
    }
  }

  protected class RootFrame extends HardwareKeyFrame {
    private Drawable firstHandle;
    private Drawable lastHandle;
    private boolean handlesLoaded;
    protected RootFrame() { super(PeachActivity.this); }

    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
      super.onInitializeAccessibilityNodeInfo(info);
      // ui automation queries nodes without appearing in getEnabledAccessibilityServiceList
      if (!accessibilityTree && accessibility != null && accessibility.isEnabled()) {
        accessibilityTree = true;
        requestFrame();
      }
    }

    private View overflowHover;

    // ViewGroup stops exploring as soon as the pointer leaves a parent's bounds.
    // the core's hit path already includes transforms, clipping and paint order.
    private View overflowTarget(MotionEvent event) {
      if (!attached || !accessibility.isTouchExplorationEnabled()
          || event.getActionMasked() == MotionEvent.ACTION_HOVER_EXIT) return null;
      float density = getResources().getDisplayMetrics().density;
      int[] origin = new int[2];
      View target = null;
      for (long node : hitPath(0, event.getX() / density, event.getY() / density)) {
        View view = mount.view(node);
        if (view == null) continue;
        if (target != null) {
          view.getLocationOnScreen(origin);
          float x = event.getRawX() - origin[0], y = event.getRawY() - origin[1];
          if (x < 0 || y < 0 || x >= view.getWidth() || y >= view.getHeight()) return target;
        }
        if (view.isImportantForAccessibility()) target = view;
      }
      return null;
    }

    @Override public boolean dispatchHoverEvent(MotionEvent event) {
      View next = overflowTarget(event);
      if (next != overflowHover) {
        if (overflowHover != null) overflowHover.sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_HOVER_EXIT);
        else if (event.getActionMasked() == MotionEvent.ACTION_HOVER_MOVE) {
          MotionEvent exit = MotionEvent.obtain(event);
          exit.setAction(MotionEvent.ACTION_HOVER_EXIT);
          super.dispatchHoverEvent(exit);
          exit.recycle();
        }
        overflowHover = next;
        if (next != null) next.sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_HOVER_ENTER);
      }
      return next != null || super.dispatchHoverEvent(event);
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
      return dispatchCoreTouch(event, 0, () -> super.dispatchTouchEvent(event));
    }

    @Override public boolean onTouchEvent(MotionEvent event) { return true; }

    @Override protected void dispatchDraw(Canvas canvas) {
      super.dispatchDraw(canvas);
      if (documentHandles == null) return;
      if (!handlesLoaded) {
        handlesLoaded = true;
        firstHandle = selectionHandle(android.R.attr.textSelectHandleLeft);
        lastHandle = selectionHandle(android.R.attr.textSelectHandleRight);
      }
      drawHandle(canvas, firstHandle, 0, true);
      drawHandle(canvas, lastHandle, 4, false);
    }

    private Drawable selectionHandle(int attribute) {
      TypedValue value = new TypedValue();
      return getContext().getTheme().resolveAttribute(attribute, value, true) && value.resourceId != 0
          ? getContext().getDrawable(value.resourceId) : null;
    }

    private void drawHandle(Canvas canvas, Drawable handle, int at, boolean first) {
      if (handle == null || documentHandles[at + 3] == 0) return;
      int width = handle.getIntrinsicWidth(), height = handle.getIntrinsicHeight();
      int x = Math.round(documentHandles[at] + documentHandles[at + 2] / 2);
      int y = Math.round(documentHandles[at + 1] + documentHandles[at + 3]);
      // android selection drawables place the stem at the three-quarter or one-quarter hotspot.
      int left = x - (first ? width * 3 / 4 : width / 4);
      handle.setBounds(left, y, left + width, y + height);
      handle.draw(canvas);
    }
  }

  private boolean animatorScaleRegistered;
  private Boolean hasHingeFeature;
  private final float[] scrollVelocity = new float[2];
  private float[] documentHandles;
  private ActionMode documentSelectionMenu;
  private boolean nativeSelectionTakesTouch;

  protected RootFrame createRootView() { return new RootFrame(); }

  @Override protected void onCreate(Bundle state) {
    super.onCreate(state);
    freshLink = state == null;
    host = PeachHost.get(this);
    fonts = new PeachFonts(this, host.fonts());
    browser = new PeachBrowser(this);
    Intent launchIntent = getIntent();
    rootBack.setEnabled(launchIntent != null
        && launchIntent.getBooleanExtra("dev.peach.core.LAUNCHER_HANDOFF", false));
    getOnBackPressedDispatcher().addCallback(this, rootBack);
    if (launchIntent != null && launchIntent.getExtras() != null)
      readNotificationResponse(launchIntent);
    accessibility = getSystemService(AccessibilityManager.class);
    accessibility.addAccessibilityStateChangeListener(accessibilityChanged);
    accessibility.addTouchExplorationStateChangeListener(touchExplorationChanged);
    if (Build.VERSION.SDK_INT >= 33) {
      accessibilityServices = new AccessibilityServicesWatch(accessibility, this::refreshAccessibilityTree);
    }
    accessibilityTree = computeAccessibilityTree();
    getWindow().setSoftInputMode((getWindow().getAttributes().softInputMode
        & ~WindowManager.LayoutParams.SOFT_INPUT_MASK_ADJUST)
        | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
    // before android 15 a window drawn behind the bars keeps the theme's opaque bar colors
    if (Build.VERSION.SDK_INT < 35) {
      getWindow().setStatusBarColor(Color.TRANSPARENT);
      getWindow().setNavigationBarColor(Color.TRANSPARENT);
    }
    if (Build.VERSION.SDK_INT >= 30) {
      getWindow().setDecorFitsSystemWindows(false);
    } else {
      getWindow().getDecorView().setSystemUiVisibility(
          View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
              | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }
    root = createRootView();
    touchSlop = ViewConfiguration.get(this).getScaledTouchSlop();
    PeachBackgroundTasks.attach(this::emitNativeSourceEvent);
    PeachWidgets.attach(this::emitNativeSourceEvent);
    String launchAction = launchIntent == null ? null : launchIntent.getAction();
    if (Intent.ACTION_SEND.equals(launchAction) || Intent.ACTION_SEND_MULTIPLE.equals(launchAction))
      shareTarget().receive(launchIntent);
    nativeSources = PeachAppNativeSources.attach(this, this::emitNativeSourceEvent);
    imageLoader = new PeachImageLoader(this, this::deliverImageRequest);
    mount = new PeachMount(root, this::picture, imageLoader, this::takeNativeTouch,
        this::canStartNativeInput,
        this::takeNativeTouch, this::scrollMoved,
        (node, name, payload) -> {
          ++inputReports;
          root.post(() -> {
            --inputReports;
            if (attached) {
              deliverInput(node, name, payload);
              requestFrame();
            }
          });
        },
        (node, name, payload) -> reports.add(
            inFrame -> { if (attached) deliverContainer(node, name, payload, inFrame); }));
    root.addOnLayoutChangeListener((view, left, top, right, bottom,
                                    oldLeft, oldTop, oldRight, oldBottom) -> attachDevice());
    new PeachKeyboard(root, reports, frames, (phase, height, progress, duration, target, inFrame) -> {
      if (!attached) return;
      reportKeyboard(phase, height, progress, duration, target, inFrame);
      onKeyboardTransition(phase, height, duration, target);
      if (phase == 2) reportReactKeyboardFrame(height, inFrame);
    }, () -> root.post(this::attachDevice));
    if (Build.VERSION.SDK_INT >= 34) {
      contrast = new ContrastWatch(this);
    }
    setContentView(root);
    root.post(() -> {
      if (isDestroyed()) return;
      getContentResolver().registerContentObserver(
          Settings.Global.getUriFor(Settings.Global.ANIMATOR_DURATION_SCALE), false, animatorScaleChanged);
      animatorScaleRegistered = true;
      if (Build.VERSION.SDK_INT >= 30) {
        SensorManager manager = sensors();
        if (manager != null) {
          hinge = manager.getDefaultSensor(Sensor.TYPE_HINGE_ANGLE);
          if (hinge != null && resumed)
            manager.registerListener(hingeListener, hinge, SensorManager.SENSOR_DELAY_NORMAL);
        }
      }
      PeachNotifications.restore(this);
    });
  }

  protected void onKeyboardTransition(int phase, float height, long duration, int target) {}

  private void reportReactKeyboardFrame(float height, boolean inFrame) {
    WindowInsets insets = root.getRootWindowInsets();
    if (insets == null) return;
    float density = root.getResources().getDisplayMetrics().density;
    boolean visible = height > 0;
    int bottomBar = insets.getStableInsetBottom();
    int eventHeight = Math.round(height * density);
    if (Build.VERSION.SDK_INT >= 30) {
      visible = insets.isVisible(WindowInsets.Type.ime());
      bottomBar = insets.getInsets(WindowInsets.Type.systemBars()).bottom;
      eventHeight = Math.max(0, insets.getInsets(WindowInsets.Type.ime()).bottom - bottomBar);
    }
    if (!visible) eventHeight = 0;
    if (visible == reactKeyboardVisible && eventHeight == reactKeyboardHeight) return;
    reactKeyboardVisible = visible;
    reactKeyboardHeight = eventHeight;

    Rect frame = new Rect();
    getWindow().getDecorView().getWindowVisibleDisplayFrame(frame);
    int adjust = getWindow().getAttributes().softInputMode & WindowManager.LayoutParams.SOFT_INPUT_MASK_ADJUST;
    int screenY = frame.bottom;
    if (!visible) screenY += bottomBar;
    else if (adjust == WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING) screenY -= eventHeight;
    reportReactKeyboard(visible, visible ? frame.left / density : 0, screenY / density,
        frame.width() / density, eventHeight / density, inFrame);
  }

  @Override protected void onStart() {
    super.onStart();
    started = true;
    frames.setVisible(true);
    if (screenCapture != null) screenCapture.setStarted(true);
  }

  @Override protected void onStop() {
    started = false;
    frames.setVisible(false);
    if (screenCapture != null) screenCapture.setStarted(false);
    super.onStop();
  }

  @Override protected void onResume() {
    super.onResume();
    refreshAccessibilityTree();
    browser.onResume();
    if (display != null) display.resume();
    resumed = true;
    host.screenOrientation.resume(this, root);
    if (purchases != null) purchases.resume();
    PeachNotifications.resume(this);
    if (attached) reportAppState(true);
    if (hinge != null) sensors.registerListener(hingeListener, hinge, SensorManager.SENSOR_DELAY_NORMAL);
  }

  @Override protected void onPause() {
    browser.onPause();
    PeachNotifications.pause(this);
    resumed = false;
    host.screenOrientation.pause(this);
    if (attached) reportAppState(false);
    if (hinge != null) sensors.unregisterListener(hingeListener);
    super.onPause();
  }

  @Override public void onWindowFocusChanged(boolean focused) {
    super.onWindowFocusChanged(focused);
    if (!focused && mount != null) mount.cancelContextPress();
    if (attached) reportAppFocus(focused);
    if (attached && commandKeysEnabled) commandStateChanged();
  }

  private void scheduleIdleTrim() {
    runtimeHandler.removeCallbacks(idleTrim);
    runtimeHandler.postDelayed(idleTrim, 2200);
  }

  @Override public void onTrimMemory(int level) {
    super.onTrimMemory(level);
    if (!attached || level < TRIM_MEMORY_UI_HIDDEN) return;
    trimMemory(true);
    PeachVector.trim();
  }

  private void attachDevice() {
    if (isDestroyed() || root.getWidth() == 0 || root.getHeight() == 0) return;
    WindowInsetsCompat insets = ViewCompat.getRootWindowInsets(root);
    if (insets == null) return;
    DisplayMetrics metrics = getResources().getDisplayMetrics();
    Configuration configuration = getResources().getConfiguration();
    Insets safe = insets.getInsets(WindowInsetsCompat.Type.systemBars()
        | WindowInsetsCompat.Type.displayCutout());
    int windowHeight = Build.VERSION.SDK_INT >= 30
        ? getWindowManager().getCurrentWindowMetrics().getBounds().height()
        : legacyWindowHeight();
    float density = metrics.density;
    boolean dark = (configuration.uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
    boolean reducedMotion = Settings.Global.getFloat(
        getContentResolver(), Settings.Global.ANIMATOR_DURATION_SCALE, 1f) == 0f;
    boolean highContrast = contrast != null && contrast.high();
    boolean hasHinge = hinge != null;
    if (!hasHinge && Build.VERSION.SDK_INT >= 30) {
      if (hasHingeFeature == null)
        hasHingeFeature = getPackageManager().hasSystemFeature(PackageManager.FEATURE_SENSOR_HINGE_ANGLE);
      hasHinge = hasHingeFeature;
    }
    // the runtime the first attach starts calls services as it renders
    host.attach(this);
    attach(root.getWidth() / density, root.getHeight() / density, windowHeight / density, density,
           safe.top / density, safe.right / density, safe.bottom / density, safe.left / density,
           dark, configuration.fontScale, hasHinge, hingeAngle, resumed, hasWindowFocus(),
           reducedMotion, highContrast, getCacheDir().getAbsolutePath(), attached ? null : testScript());
    boolean firstAttach = !attached;
    attached = true;
    if (firstAttach) {
      frames.runNow(System.nanoTime());
    } else {
      requestFrame();
    }
  }

  private int legacyWindowHeight() {
    return WindowMetricsCalculator.getOrCreate().computeCurrentWindowMetrics(this)
        .getBounds().height();
  }

  final void requestFrame() {
    if (attached) requestDisplay();
  }

  private void scheduleDisplay(double delay) { frames.schedule(delay); }

  protected final boolean hasAttachedRuntime() { return attached; }

  private void accessibilityEvent(long node, String name) {
    if (!accessibility.isEnabled()) return;
    int type;
    switch (name) {
      case "focus": type = AccessibilityEvent.TYPE_VIEW_FOCUSED; break;
      case "click": type = AccessibilityEvent.TYPE_VIEW_CLICKED; break;
      case "viewHoverEnter": type = AccessibilityEvent.TYPE_VIEW_HOVER_ENTER; break;
      case "windowStateChange": type = AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED; break;
      default: throw new IllegalArgumentException("Unknown accessibility event " + name);
    }
    // a layout effect can target a view the current commit has yet to mount
    if (accessibilityEvents == null) {
      accessibilityEvents = new ArrayList<>();
      requestFrame();
    }
    accessibilityEvents.add(() -> {
      View view = mount.view(node);
      if (view != null) view.sendAccessibilityEvent(type);
    });
  }

  protected double androidAccessibilityInfo(String operation, double argument, String announcement) {
    if ("available".equals(operation)) return 0;
    throw new UnsupportedOperationException("AccessibilityInfo requires the React Native Android host");
  }

  protected final void emitAccessibilityState(String event, boolean enabled) {
    if (!attached) return;
    reportAccessibilityState(event, enabled);
    requestFrame();
  }

  final void scrollGoesOn(View scroll) { mount.scrollSteps.goesOn(scroll); }

  final boolean scrollStepDue(View scroll, PeachScrollSteps.Once once) { return mount.scrollSteps.due(scroll, once); }

  // an animator moves the view and only then asks for its next frame; re-scheduling in draw puts one behind it
  final void glideGoesOn(View scroll) {
    scrollGoesOn(scroll);
    if (attached) frames.schedule(0);
  }

  final void containerMoved() { if (attached) requestContainerFrame(); }

  final void keyboardSettles() { frames.startInsetsAnimation(); }

  private boolean deliverReports() { return reports.deliver(true); }

  private boolean stepFrameScroll() {
    boolean seeking = mount.stepScrollSeeks();
    return mount.scrollSteps.step() || seeking;
  }

  // `adb shell dumpsys activity <package> one-unsettled` answers what a test still waits for
  @Override public void dump(String prefix, FileDescriptor out, PrintWriter writer, String[] args) {
    if (args == null || args.length == 0 || !args[0].equals("one-unsettled")) {
      super.dump(prefix, out, writer, args);
      return;
    }
    ArrayList<String> left = new ArrayList<>();
    String core = attached ? unsettled() : "the first screen";
    if (!core.isEmpty()) left.add(core);
    if (frames.insetsMoving()) left.add("the keyboard");
    if (PeachStack.transitions > 0) left.add("a screen transition");
    writer.println("one-unsettled: " + String.join(", ", left));
    writer.println("one-ran-script: " + (testScript() != null));
    writer.println("one-density: " + getResources().getDisplayMetrics().density);
  }

  private boolean finishDisplayFrame(double displayTime) {
    long time = Math.round(displayTime * 1_000_000);
    refreshDocumentSelection();
    return skinRipple != null && skinRipple.step(time);
  }

  private void captureSkinRipple(String source, double duration) {
    skinRipple().start(getWindow(), source, duration);
  }

  private void captureElement(int request, long node, boolean hasRect,
      double rx, double ry, double rw, double rh, double maxDimension) {
    Window window = getWindow();
    if (Build.VERSION.SDK_INT < 26 || window == null ||
        (window.getAttributes().flags & WindowManager.LayoutParams.FLAG_SECURE) != 0) {
      deliverElementCapture(request, null, 0, 0, 0, 0);
      return;
    }
    PeachMount.Location loc = node == 0 ? null : mount.locate(node);
    View view = node == 0 ? root : loc == null ? null : loc.host;
    View decor = window.getDecorView();
    if (view == null || !view.isAttachedToWindow() || view.getRootView() != decor) {
      deliverElementCapture(request, null, 0, 0, 0, 0);
      return;
    }
    float density = view.getResources().getDisplayMetrics().density;
    if (density <= 0f) density = 1f;
    double ox = loc != null && loc.elided ? loc.x : 0;
    double oy = loc != null && loc.elided ? loc.y : 0;
    RectF local = hasRect
        ? new RectF((float) ((ox + rx) * density), (float) ((oy + ry) * density),
            (float) ((ox + rx + rw) * density), (float) ((oy + ry + rh) * density))
        : loc != null && loc.elided
            ? new RectF((float) (ox * density), (float) (oy * density),
                (float) ((ox + loc.width) * density), (float) ((oy + loc.height) * density))
            : new RectF(0, 0, view.getWidth(), view.getHeight());
    if (local.isEmpty()) {
      deliverElementCapture(request, null, 0, 0, 0, 0);
      return;
    }
    Matrix transform = new Matrix();
    view.transformMatrixToGlobal(transform);
    transform.mapRect(local);
    int[] screenOrigin = new int[2];
    int[] windowOrigin = new int[2];
    decor.getLocationOnScreen(screenOrigin);
    decor.getLocationInWindow(windowOrigin);
    float dx = windowOrigin[0] - screenOrigin[0];
    float dy = windowOrigin[1] - screenOrigin[1];
    Rect src = new Rect(
        Math.round(local.left + dx), Math.round(local.top + dy),
        Math.round(local.right + dx), Math.round(local.bottom + dy));
    if (!src.intersect(0, 0, decor.getWidth(), decor.getHeight()) || src.isEmpty()) {
      deliverElementCapture(request, null, 0, 0, 0, 0);
      return;
    }
    int destW = src.width();
    int destH = src.height();
    int longest = Math.max(destW, destH);
    if (maxDimension > 0 && Double.isFinite(maxDimension) && longest > maxDimension) {
      double scale = maxDimension / longest;
      destW = Math.max(1, (int) Math.round(destW * scale));
      destH = Math.max(1, (int) Math.round(destH * scale));
    }
    double bx = src.left / (double) density;
    double by = src.top / (double) density;
    double bw = src.width() / (double) density;
    double bh = src.height() / (double) density;
    Bitmap image = Bitmap.createBitmap(destW, destH, Bitmap.Config.ARGB_8888);
    try {
      PixelCopy.request(window, src, image, result -> {
        if (result == PixelCopy.SUCCESS && attached) {
          deliverElementCapture(request, image, bx, by, bw, bh);
        } else if (attached) {
          deliverElementCapture(request, null, 0, 0, 0, 0);
        }
        image.recycle();
      }, root.getHandler());
    } catch (IllegalArgumentException unavailable) {
      image.recycle();
      deliverElementCapture(request, null, 0, 0, 0, 0);
    }
  }

  private void loadImage(int resource, byte[] address) {
    imageLoader.load(resource, new PeachImageLoader.Address(address), load -> {
      PeachImageLoader.Picture decoded = load == null ? null : load.picture;
      int width = decoded == null ? 0 : decoded.width;
      int height = decoded == null ? 0 : decoded.height;
      if (imageReady(resource, width, height, load == null ? null : load.encoded, load == null ? 0 : load.svg,
          decoded)) requestFrame();
    });
  }

  private void cancelImage(int resource) {
    imageLoader.cancelLoad(resource);
  }

  boolean callNativeSource(int request, String payload) {
    BiConsumer<String, String> reply = (result, error) -> root.post(() -> {
      if (!attached) return;
      PeachHost.deliverNativeSourceReply(request, result, error);
      requestFrame();
    });
    if (payload.startsWith("[\"@one/")) {
      root.post(() -> {
        if (!attached) return;
        try {
          JSONArray call = new JSONArray(payload);
          String method = call.getString(1);
          JSONObject options = new JSONObject(call.getString(2));
          switch (call.getString(0)) {
            case "@one/AppIcon":
              if (appIcon == null) appIcon = new PeachAppIcon(this);
              appIcon.call(method, options, resumed, reply);
              break;
            case "@one/Browser": browser.call(method, options, reply); break;
            case "@one/Device": device().call(method, reply); break;
            case "@one/Network": network().call(method, reply); break;
            case "@one/Battery": battery().call(method, reply); break;
            case "@one/Brightness": display().brightness(method, options, reply); break;
            case "@one/KeepAwake": display().keepAwake(method, options, reply); break;
            case "@one/Share": share().share(options.getJSONArray("items"), resumed, reply); break;
            case "@one/StoreReview": PeachAppNativeSources.requestReview(this, reply); break;
            case "@one/BackgroundTasks": PeachBackgroundTasks.call(this, method, options, reply); break;
            case "@one/DeviceAttestation": deviceAttestation().call(method, options, reply); break;
            case "@one/Calendar": calendar().call(method, options, resumed, reply); break;
            case "@one/Clipboard": clipboard().call(method, options, reply); break;
            case "@one/Contacts": contacts().call(method, options, resumed, reply); break;
            case "@one/FileSystem": host.fileSystem().call(method, options, reply); break;
            case "@one/Fonts": fonts.call(method, options, reply); break;
            case "@one/ImageManipulator":
              if (imageManipulator == null) imageManipulator = new PeachImageManipulator(this);
              imageManipulator.call(method, options, reply);
              break;
            case "@one/Location": location().call(method, options, resumed, reply); break;
            case "@one/Media": media().call(method, options, reply); break;
            case "@one/Print":
              if (print == null) print = new PeachPrint(this);
              print.call(method, options, resumed, reply);
              break;
            case "@one/Motion": motion().call(method, options, reply); break;
            case "@one/Purchases":
              if (purchases == null) purchases = PeachAppNativeSources.purchases(this, () -> resumed, this::emitNativeSourceEvent);
              purchases.call(method, options, reply);
              break;
            case "@one/PhotoLibrary": photoLibrary().call(method, options, resumed, reply); break;
            case "@one/PictureInPicture": pictureInPicture().call(method, options, reply); break;
            case "@one/QuickActions": quickActions().call(method, options, reply); break;
            case "@one/ScreenCapture": screenCapture().call(method, options, reply); break;
            case "@one/ScreenOrientation": host.screenOrientation.call(method, options, reply); break;
            case "@one/ShareTarget": shareTarget().call(method, options, reply); break;
            case "@one/Widgets": PeachWidgets.call(this, method, options, reply); break;
            case "@one/ProtectedStore": secureStore().protectedCall(method, options, reply); break;
            case "@one/SecureStore": secureStore().call(method, options, reply); break;
            case "@one/Speech": speech().call(method, options, reply); break;
            case "@one/Synthesis": synthesis().call(method, options, reply); break;
            case "@one/Audio": audio().call(method, options, reply); break;
            case "@one/Updates":
              if (!"restart".equals(method)) throw new IllegalArgumentException("Unknown updates method " + method);
              restartApp();
              break;
            case "@one/LanguageModel": languageModel().call(method, options, reply); break;
            default: reply.accept(null, "E_NATIVE_SOURCE: Unknown One Android service");
          }
        } catch (Exception failure) {
          reply.accept(null, "E_NATIVE_SOURCE: " + failure.getMessage());
        }
      });
      return true;
    }
    if (nativeSources == null) return false;
    nativeSources.call(payload, reply);
    return true;
  }

  private void emitNativeSourceEvent(String channel, String payload) {
    root.post(() -> {
      if (!attached) return;
      PeachHost.deliverNativeSourceEvent(channel, payload);
      requestFrame();
    });
  }

  private int speechCapability(boolean recognition) {
    if (recognition) return speech().isAvailable() ? 1 : 0;
    return android.speech.tts.TextToSpeech.getMaxSpeechInputLength();
  }

  private int motionAvailability() { return motion().availability(); }

  // an over-the-air update runs from a fresh process, as a cold launch does
  private void restartApp() {
    Intent launch = getPackageManager().getLaunchIntentForPackage(getPackageName());
    startActivity(Intent.makeRestartActivityTask(launch.getComponent()));
    Runtime.getRuntime().exit(0);
  }

  // the attached activity's answer to a PeachHost.serviceSync call
  String serviceSync(String service, String method, String options) {
    switch (service) {
      case "Appearance": return appearanceSync(method);
      case "Audio": return audio().sync(method, options);
      case "BackgroundTasks": return PeachBackgroundTasks.sync(this, method, options);
      case "Device": return deviceSync(method);
      case "DeviceAttestation": return deviceAttestation().sync(method, options);
      case "Calendar": return calendar().sync(method, options);
      case "Contacts": return contacts().sync(method, options);
      case "FileSystem": return host.fileSystem().sync(method, options);
      case "Location": return location().sync(method, options);
      case "PhotoLibrary": return photoLibrary().sync(method, options);
      case "QuickActions": return quickActions().sync(method, options);
      case "SecureStore": return secureStore().sync(method, options);
      default: return "{\"error\":\"E_NATIVE_SOURCE: Unknown One Android service " + service + "\"}";
    }
  }

  // the system keeps the app's own scheme and reconfigures the window, as iOS's override does
  private String appearanceSync(String setting) {
    getSystemService(UiModeManager.class).setApplicationNightMode("dark".equals(setting)
        ? UiModeManager.MODE_NIGHT_YES
        : "light".equals(setting) ? UiModeManager.MODE_NIGHT_NO : UiModeManager.MODE_NIGHT_AUTO);
    return "{\"value\":null}";
  }

  private String deviceSync(String method) {
    try {
      return new org.json.JSONObject()
          .put("value", new org.json.JSONArray(device().localization("getCalendars".equals(method)))).toString();
    } catch (org.json.JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  private void requestImage(int request, byte[] address, String headers, boolean prefetch) {
    imageLoader.request(request, new PeachImageLoader.Address(address), headers, prefetch);
  }

  private void prefetchImage(byte[] address) {
    imageLoader.prefetch(new PeachImageLoader.Address(address));
  }

  private void abortImageRequest(int request) { imageLoader.abort(request); }

  private void configureRefresh(long node, byte[] props) { mount.configureRefresh(node, props); }

  private void androidHapticFeedback(String feedback) {
    PeachHaptics.perform(root, feedback);
  }

  private void androidKeyboardFocus(boolean refocus) {
    View focused = root.findFocus();
    PeachEditText editor = focused instanceof PeachEditText ? (PeachEditText) focused : null;
    if (refocus) {
      if (editor == null) editor = lastKeyboardEditor.get();
      if (editor != null && editor.isAttachedToWindow() && editor.isEnabled()) editor.focusInput();
    } else if (editor != null) {
      lastKeyboardEditor = new WeakReference<>(editor);
      editor.blurInput();
    }
  }

  private void virtualKeyboardVisibility(boolean show) {
    if (show && !(root.findFocus() instanceof PeachEditText)) return;
    WindowInsetsControllerCompat controller = WindowCompat.getInsetsController(getWindow(), root);
    if (show) controller.show(WindowInsetsCompat.Type.ime());
    else controller.hide(WindowInsetsCompat.Type.ime());
  }

  private boolean isImageCached(byte[] address) {
    return imageLoader.isCached(new PeachImageLoader.Address(address));
  }

  private long[] platformAttachments(boolean first) {
    return mount.platformAttachments(first, accessibilityTree);
  }

  // the window behind the page and its system bars take the page's own color-scheme
  private void followPageStyle(int style) {
    pageStyle = style;
    Context context = mount.appearanceContext(style);
    TypedArray theme = context.obtainStyledAttributes(new int[] {android.R.attr.windowBackground});
    getWindow().setBackgroundDrawable(theme.getDrawable(0));
    theme.recycle();
    boolean light = (context.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
        != Configuration.UI_MODE_NIGHT_YES;
    WindowInsetsControllerCompat bars = WindowCompat.getInsetsController(getWindow(), root);
    if (!choseStatusBarContent) bars.setAppearanceLightStatusBars(light);
    bars.setAppearanceLightNavigationBars(light);
  }

  private void publish(long core, int surface, long[] retired, boolean drawnScopes) {
    int style = pageStyle(core, surface);
    if (style != pageStyle) followPageStyle(style);
    int status = mount.update(core, surface, accessibilityTree, retired, drawnScopes);
    if (status != 0) throw new IllegalStateException("Android view mount failed with status " + status);
    if (accessibilityEvents != null) {
      ArrayList<Runnable> events = accessibilityEvents;
      accessibilityEvents = null;
      for (Runnable event : events) event.run();
    }
    PeachText.applyFades(core, surface, mount);
  }

  void updateDrawnSurface(long node, Surface surface, int width, int height) {
    setDrawnWindow(node, surface, width, height);
    if (surface != null) requestFrame();
  }

  private void configureGPU(long node) {
    mount.configureGPU(node);
    requestFrame();
  }

  private void frameQueued(long node) {
    mount.frameQueued(node);
  }

  // the front of the queue comes right after this vsync's traversal
  private void scheduleShaders() {
    runtimeHandler.postAtFrontOfQueue(this::presentShaders);
  }

  private boolean isShaderVisible(long node) {
    View view = mount.view(node);
    return view != null && view.isShown() && view.getGlobalVisibleRect(shaderClip);
  }

  private void showShaderEffect(long shader, long camera, boolean shown) {
    View canvas = mount.view(shader);
    if (canvas != null) canvas.setAlpha(shown ? 1f : 0f);
    View preview = mount.view(camera);
    if (preview instanceof PeachMount.CameraView) ((PeachMount.CameraView) preview).showPreview(!shown);
  }

  private void configureDrawing(long node, boolean attach) {
    mount.configureDrawing(node, attach);
    requestFrame();
  }

  private void invalidateDrawing(long node) {
    mount.invalidateDrawing(node);
  }

  private void scheduleMeasurements() {
    root.post(() -> {
      if (attached) deliverMeasurements();
    });
  }

  private double[] measureWindow(long node) {
    PeachMount.Location loc = node == 0 ? null : mount.locate(node);
    View view = node == 0 ? root : loc == null ? null : loc.host;
    if (view == null || !view.isAttachedToWindow()) return null;
    Matrix transform = new Matrix();
    view.transformMatrixToGlobal(transform);
    double density = view.getResources().getDisplayMetrics().density;
    RectF bounds = loc != null && loc.elided
        ? new RectF((float) (loc.x * density), (float) (loc.y * density),
            (float) ((loc.x + loc.width) * density), (float) ((loc.y + loc.height) * density))
        : new RectF(0, 0, view.getWidth(), view.getHeight());
    transform.mapRect(bounds);
    View window = view.getRootView();
    int[] screenOrigin = new int[2];
    int[] windowOrigin = new int[2];
    window.getLocationOnScreen(screenOrigin);
    window.getLocationInWindow(windowOrigin);
    return new double[] {
      (bounds.left - screenOrigin[0] + windowOrigin[0]) / density,
      (bounds.top - screenOrigin[1] + windowOrigin[1]) / density,
      bounds.width() / density, bounds.height() / density,
    };
  }

  private void launchScreen(boolean hold, boolean fade) {
    if (!hold) {
      fadeSplash = fade;
      holdSplash = false;
      root.invalidate();
      return;
    }
    if (holdSplash) return;
    holdSplash = true;
    root.getViewTreeObserver().addOnPreDrawListener(new android.view.ViewTreeObserver.OnPreDrawListener() {
      @Override public boolean onPreDraw() {
        if (holdSplash) return false;
        root.getViewTreeObserver().removeOnPreDrawListener(this);
        return true;
      }
    });
    if (Build.VERSION.SDK_INT >= 31) {
      getSplashScreen().setOnExitAnimationListener(splash -> {
        if (fadeSplash) {
          splash.animate().alpha(0).setDuration(250).withEndAction(splash::remove).start();
        } else {
          splash.remove();
        }
      });
    }
  }

  private void updateTouches(MotionEvent event) {
    int action = event.getActionMasked();
    int index = event.getActionIndex();
    switch (action) {
      case MotionEvent.ACTION_DOWN:
      case MotionEvent.ACTION_POINTER_DOWN:
        sendTouches(event, 0, index, event.getEventTime());
        break;
      case MotionEvent.ACTION_MOVE:
        sendTouches(event, 1, -1, event.getEventTime());
        break;
      case MotionEvent.ACTION_UP:
      case MotionEvent.ACTION_POINTER_UP:
        sendTouches(event, 2, index, event.getEventTime());
        break;
      case MotionEvent.ACTION_CANCEL:
        sendTouches(event, 3, -1, event.getEventTime());
        break;
    }
  }

  protected final void takeNativeTouch() {
    cancelCoreTouch(dispatchingTouch);
  }

  private boolean canStartNativeInput(long node) {
    if (!attached || dispatchingTouch == null) return true;
    float density = getResources().getDisplayMetrics().density;
    for (long hit : hitPath(touchRoot, dispatchingTouchX / density, dispatchingTouchY / density))
      if (hit == node) return true;
    return false;
  }

  private double[] pagerPageOffset(long node) { return mount.pagerPageOffset(node); }

  boolean dispatchCoreTouch(MotionEvent event, long inputRoot, BooleanSupplier dispatch) {
    int action = event.getActionMasked();
    if (action == MotionEvent.ACTION_DOWN) {
      touchRoot = inputRoot;
      nativeOwnsTouch = false;
      scrollClaimedCoreTouch = false;
      nativeSelectionTakesTouch = false;
      mount.cancelContextPress();
      pressX = event.getRawX();
      pressY = event.getRawY();
      panX = panY = 0;
      pressPath = null;
      // child dispatch can offset the motion event in place.
      dispatchingTouchX = event.getX();
      dispatchingTouchY = event.getY();
    } else if (action == MotionEvent.ACTION_POINTER_UP && event.getActionIndex() == 0
        && panX == 0 && panY == 0) {
      dispatchingTouchX = event.getX(1);
      dispatchingTouchY = event.getY(1);
    } else if (action == MotionEvent.ACTION_MOVE && panX == 0 && panY == 0) {
      float dx = event.getX() - dispatchingTouchX;
      float dy = event.getY() - dispatchingTouchY;
      if (Math.max(Math.abs(dx), Math.abs(dy)) > touchSlop) {
        panX = dx;
        panY = dy;
      }
    }
    dispatchingTouch = event;
    boolean handled;
    try {
      if (attached && !nativeOwnsTouch && (nativeSelectionTakesTouch || selectionDragging())) {
        if (!nativeSelectionTakesTouch) {
          nativeSelectionTakesTouch = true;
          mount.cancelContextPress();
          int savedAction = event.getAction();
          event.setAction(MotionEvent.ACTION_CANCEL);
          dispatch.getAsBoolean();
          event.setAction(savedAction);
        }
        handled = true;
      } else handled = dispatch.getAsBoolean();
    } finally {
      dispatchingTouch = null;
    }
    boolean touchEnded = action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL;
    if (touchEnded) abortHeldScrolls();
    if (attached && !nativeOwnsTouch) {
      if (!nativeSelectionTakesTouch) {
        if (action == MotionEvent.ACTION_DOWN && mount.hasContextMenus()) {
          float density = root.getResources().getDisplayMetrics().density;
          mount.beginContextPress(
              hitPath(touchRoot, dispatchingTouchX / density, dispatchingTouchY / density), event);
        } else mount.updateContextPress(event);
      }
      if (action == MotionEvent.ACTION_UP && inputReports > 0) {
        // the field this lift tapped reported its caret first, and the click reads it
        MotionEvent lift = MotionEvent.obtain(event);
        root.post(() -> {
          if (attached) updateTouches(lift);
          lift.recycle();
        });
      } else updateTouches(event);
      if (action == MotionEvent.ACTION_UP) showDocumentSelectionMenu();
    }
    if (touchEnded) finishAllHeldScrolls();
    return handled;
  }

  final boolean allowsNativeScrollPan(long node, View scroll, boolean horizontal) {
    if (!attached || (panX == 0 && panY == 0)) return true;
    if ((Math.abs(panX) > Math.abs(panY)) != horizontal || !pressedInside(node)) return false;
    int direction = (horizontal ? panX : panY) > 0 ? -1 : 1;
    boolean canScroll = horizontal ? scroll.canScrollHorizontally(direction)
        : scroll.canScrollVertically(direction);
    return allowsScrollPan(node, panX, panY, canScroll);
  }

  // android offers a touch to every scroller under it, even one that is inert or behind another box
  private boolean pressedInside(long node) {
    if (pressPath == null) {
      float density = getResources().getDisplayMetrics().density;
      pressPath = hitPath(touchRoot, dispatchingTouchX / density, dispatchingTouchY / density);
    }
    if (pressPath.length == 0) return true;
    for (long hit : pressPath) if (hit == node) return true;
    return false;
  }

  final boolean allowsPullToRefresh(long node) {
    return !attached || (panX == 0 && panY == 0)
        || (panY >= Math.abs(panX) && pressedInside(node) && allowsScrollPan(node, panX, panY, true));
  }

  protected final void takeNativeScrollTouch(long node) {
    takeNativeScrollTouch(node, null, dispatchingTouch);
  }

  protected final void takeNativeScrollTouch(long node, View source, MotionEvent event) {
    if (!attached || nativeOwnsTouch || nativeSelectionTakesTouch) return;
    mount.cancelContextPress();
    if (!scrollClaimedCoreTouch) {
      if (node != 0 && cancelScrollTouches(node)) {
        scrollClaimedCoreTouch = true;
        return;
      }
      if (source != null && event != null) takeNativeTouch(source, event);
      else cancelCoreTouch(event);
    }
  }

  final boolean isScrollHeldX(View view) {
    GestureScrollHold hold = scrollHolds.get(view);
    return hold != null && hold.holdX;
  }

  final boolean isScrollHeldY(View view) {
    GestureScrollHold hold = scrollHolds.get(view);
    return hold != null && hold.holdY;
  }

  final boolean isScrollHeldAxis(View view, boolean horizontal) {
    GestureScrollHold hold = scrollHolds.get(view);
    return hold != null && (horizontal ? hold.holdX : hold.holdY);
  }

  final int heldScrollX(View view, int fallback) {
    GestureScrollHold hold = scrollHolds.get(view);
    return hold != null && hold.holdX ? hold.heldX : fallback;
  }

  final int heldScrollY(View view, int fallback) {
    GestureScrollHold hold = scrollHolds.get(view);
    return hold != null && hold.holdY ? hold.heldY : fallback;
  }

  private static boolean isDescendantOf(View view, View ancestor) {
    for (android.view.ViewParent parent = view.getParent(); parent instanceof View;
         parent = parent.getParent()) {
      if (parent == ancestor) return true;
    }
    return false;
  }

  private static boolean hitTestViewPath(View view, float x, float y, ArrayList<View> path) {
    if (view.getVisibility() != View.VISIBLE || view.getAlpha() <= 0.01f) return false;
    if (x < 0 || y < 0 || x >= view.getWidth() || y >= view.getHeight()) return false;
    path.add(view);
    if (view instanceof ViewGroup) {
      ViewGroup group = (ViewGroup) view;
      float scrollX = group.getScrollX();
      float scrollY = group.getScrollY();
      float[] point = new float[2];
      Matrix inverse = new Matrix();
      for (int index = group.getChildCount() - 1; index >= 0; index--) {
        View child = group.getChildAt(index);
        point[0] = x + scrollX - child.getLeft();
        point[1] = y + scrollY - child.getTop();
        Matrix matrix = child.getMatrix();
        if (!matrix.isIdentity()) {
          if (!matrix.invert(inverse)) continue;
          inverse.mapPoints(point);
        }
        if (hitTestViewPath(child, point[0], point[1], path)) return true;
      }
    }
    return true;
  }

  private int registerScrollTarget(View view) {
    for (int i = 0; i < scrollTargets.size(); i++) {
      GestureScrollTarget existing = scrollTargets.valueAt(i);
      if (existing.view() == view) return scrollTargets.keyAt(i);
    }
    int id = ++nextScrollTargetId;
    scrollTargets.put(id, new GestureScrollTarget(view));
    return id;
  }

  @SuppressWarnings("unused") // called by the native runtime
  private int gestureScrollFind(long hostNode, int axis) {
    if (!attached || root == null || (axis != 0 && axis != 1)) return 0;
    PeachMount.Location hostLoc = hostNode == 0 ? null : mount.locate(hostNode);
    View hostView = hostNode == 0 ? root : hostLoc == null ? null : hostLoc.host;
    ArrayList<View> path = new ArrayList<>();
    hitTestViewPath(root, dispatchingTouchX, dispatchingTouchY, path);
    View fallback = null;
    for (int i = path.size() - 1; i >= 0; i--) {
      View view = path.get(i);
      if (hostView != null && view != hostView && !isDescendantOf(view, hostView)) continue;
      if (axis == 1 && view instanceof ScrollView) {
        if (mount.isScrollDisabled(view)) continue;
        if (view.canScrollVertically(-1) || view.canScrollVertically(1))
          return registerScrollTarget(view);
        if (fallback == null) fallback = view;
      } else if (axis == 0 && view instanceof HorizontalScrollView) {
        if (mount.isScrollDisabled(view)) continue;
        if (view.canScrollHorizontally(-1) || view.canScrollHorizontally(1))
          return registerScrollTarget(view);
        // inside a vertical one it is there for content that may come to overflow sideways
        if (fallback == null && !(view.getParent() instanceof ScrollView)) fallback = view;
      } else if (view instanceof RecyclerView) {
        RecyclerView.LayoutManager lm = ((RecyclerView) view).getLayoutManager();
        if (lm == null) continue;
        boolean matches = axis == 0 ? lm.canScrollHorizontally() : lm.canScrollVertically();
        if (!matches) continue;
        boolean canScroll = axis == 0
            ? (view.canScrollHorizontally(-1) || view.canScrollHorizontally(1))
            : (view.canScrollVertically(-1) || view.canScrollVertically(1));
        if (canScroll) return registerScrollTarget(view);
        if (fallback == null) fallback = view;
      } else if (view instanceof WebView) {
        boolean matches = view instanceof PeachWebView
            ? ((PeachWebView) view).canScrollAxis(axis)
            : (axis == 0
                ? (view.canScrollHorizontally(-1) || view.canScrollHorizontally(1))
                : (view.canScrollVertically(-1) || view.canScrollVertically(1)));
        if (matches) return registerScrollTarget(view);
      }
    }
    return fallback == null ? 0 : registerScrollTarget(fallback);
  }

  @SuppressWarnings("unused") // called by the native runtime
  private double[] gestureScrollOffset(int scrollId) {
    GestureScrollTarget target = scrollTargets.get(scrollId);
    if (target == null) return null;
    View view = target.view();
    if (view == null) return null;
    double density = getResources().getDisplayMetrics().density;
    if (view instanceof RecyclerView) {
      RecyclerView rv = (RecyclerView) view;
      return new double[] {
        rv.computeHorizontalScrollOffset() / density,
        rv.computeVerticalScrollOffset() / density,
      };
    }
    return new double[] { view.getScrollX() / density, view.getScrollY() / density };
  }

  private static void abortScrollMomentum(View view) {
    if (view instanceof PeachMount.NativeScrollView) {
      ((PeachMount.NativeScrollView) view).stopScrollAnimation();
    } else if (view instanceof ScrollView) {
      ScrollView scroll = (ScrollView) view;
      scroll.smoothScrollBy(0, 0);
      scroll.smoothScrollBy(0, 0);
    } else if (view instanceof HorizontalScrollView) {
      HorizontalScrollView scroll = (HorizontalScrollView) view;
      scroll.smoothScrollBy(0, 0);
      scroll.smoothScrollBy(0, 0);
    } else if (view instanceof RecyclerView) {
      ((RecyclerView) view).stopScroll();
    } else if (view instanceof WebView) {
      ((WebView) view).flingScroll(0, 0);
    }
  }

  private void pinScrollView(View view, GestureScrollHold hold) {
    if (hold.clamping) return;
    hold.clamping = true;
    try {
      if (view instanceof RecyclerView) {
        RecyclerView rv = (RecyclerView) view;
        int dx = hold.holdX ? hold.heldX - rv.computeHorizontalScrollOffset() : 0;
        int dy = hold.holdY ? hold.heldY - rv.computeVerticalScrollOffset() : 0;
        if (dx != 0 || dy != 0) rv.scrollBy(dx, dy);
      } else {
        int targetX = hold.holdX ? hold.heldX : view.getScrollX();
        int targetY = hold.holdY ? hold.heldY : view.getScrollY();
        if (view.getScrollX() != targetX || view.getScrollY() != targetY)
          view.scrollTo(targetX, targetY);
      }
    } finally {
      hold.clamping = false;
    }
  }

  @SuppressWarnings("unused") // called by the native runtime
  private void gestureScrollHold(int scrollId, boolean holdX, double x, boolean holdY, double y) {
    if (!holdX && !holdY) return;
    GestureScrollTarget target = scrollTargets.get(scrollId);
    if (target == null) return;
    View view = target.view();
    if (view == null) return;
    double density = getResources().getDisplayMetrics().density;
    int pxX = (int) Math.round(x * density);
    int pxY = (int) Math.round(y * density);
    GestureScrollHold hold = scrollHolds.get(view);
    if (hold == null) {
      hold = new GestureScrollHold();
      hold.savedOverScrollMode = view.getOverScrollMode();
      view.setOverScrollMode(View.OVER_SCROLL_NEVER);
      scrollHolds.put(view, hold);
      if (view instanceof RecyclerView) {
        GestureScrollHold active = hold;
        active.recyclerListener = new RecyclerView.OnScrollListener() {
          @Override public void onScrolled(RecyclerView rv, int dx, int dy) {
            if (active.clamping) return;
            int undoX = active.holdX ? -dx : 0;
            int undoY = active.holdY ? -dy : 0;
            if (undoX == 0 && undoY == 0) return;
            active.clamping = true;
            try {
              rv.scrollBy(undoX, undoY);
            } finally {
              active.clamping = false;
            }
          }
        };
        ((RecyclerView) view).addOnScrollListener(active.recyclerListener);
      } else if (!(view instanceof PeachMount.NativeScrollView) && !(view instanceof PeachWebView)) {
        GestureScrollHold active = hold;
        active.scrollListener = (v, scrollX, scrollY, oldScrollX, oldScrollY) ->
            pinScrollView(v, active);
        view.setOnScrollChangeListener(active.scrollListener);
      }
    }
    hold.holdX = holdX;
    hold.heldX = pxX;
    hold.holdY = holdY;
    hold.heldY = pxY;
    mount.stopScrollSeekForView(view);
    abortScrollMomentum(view);
    pinScrollView(view, hold);
  }

  private void releaseScrollViewHold(View view, GestureScrollHold hold) {
    if (hold.recyclerListener != null && view instanceof RecyclerView) {
      ((RecyclerView) view).removeOnScrollListener(hold.recyclerListener);
      hold.recyclerListener = null;
    }
    if (hold.scrollListener != null) {
      view.setOnScrollChangeListener(null);
      hold.scrollListener = null;
    }
    if (hold.savedOverScrollMode >= 0) {
      view.setOverScrollMode(hold.savedOverScrollMode);
      hold.savedOverScrollMode = -1;
    }
    hold.holdX = false;
    hold.holdY = false;
  }

  @SuppressWarnings("unused") // called by the native runtime
  private void gestureScrollRelease(int scrollId) {
    GestureScrollTarget target = scrollTargets.get(scrollId);
    if (target == null) return;
    View view = target.view();
    if (view == null) return;
    GestureScrollHold hold = scrollHolds.remove(view);
    if (hold != null) releaseScrollViewHold(view, hold);
  }

  private void abortHeldScrolls() {
    if (scrollHolds.isEmpty()) return;
    for (java.util.Map.Entry<View, GestureScrollHold> entry : new ArrayList<>(scrollHolds.entrySet())) {
      View view = entry.getKey();
      GestureScrollHold hold = entry.getValue();
      if (view == null || hold == null) continue;
      abortScrollMomentum(view);
      pinScrollView(view, hold);
    }
  }

  private void finishAllHeldScrolls() {
    if (!scrollHolds.isEmpty()) {
      for (java.util.Map.Entry<View, GestureScrollHold> entry : new ArrayList<>(scrollHolds.entrySet())) {
        View view = entry.getKey();
        GestureScrollHold hold = entry.getValue();
        if (view == null || hold == null) continue;
        abortScrollMomentum(view);
        pinScrollView(view, hold);
        releaseScrollViewHold(view, hold);
      }
      scrollHolds.clear();
    }
    scrollTargets.clear();
  }

  protected final void takeNativeTouch(View source, MotionEvent event) {
    if (!attached || nativeOwnsTouch) return;
    int[] offset = new int[2];
    int[] origin = new int[2];
    source.getLocationInWindow(offset);
    root.getLocationInWindow(origin);
    MotionEvent touch = MotionEvent.obtain(event);
    touch.offsetLocation(offset[0] - origin[0], offset[1] - origin[1]);
    cancelCoreTouch(touch);
    touch.recycle();
  }

  private void cancelCoreTouch(MotionEvent event) {
    if (!attached || event == null || nativeOwnsTouch || nativeSelectionTakesTouch) return;
    nativeOwnsTouch = true;
    mount.cancelContextPress();
    sendTouches(event, 3, -1, SystemClock.uptimeMillis());
  }

  private void refreshDocumentSelection() {
    float[] handles = selectionHandles(getResources().getDisplayMetrics().density);
    if (handles != null || documentHandles != null) root.invalidate();
    documentHandles = handles;
    if (handles == null && documentSelectionMenu != null) documentSelectionMenu.finish();
  }

  private void showDocumentSelectionMenu() {
    refreshDocumentSelection();
    if (documentHandles == null) return;
    if (documentSelectionMenu != null) {
      documentSelectionMenu.invalidateContentRect();
      return;
    }
    documentSelectionMenu = root.startActionMode(new ActionMode.Callback2() {
      @Override public boolean onCreateActionMode(ActionMode mode, Menu menu) {
        menu.add(0, android.R.id.copy, 0, android.R.string.copy).setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
        menu.add(0, android.R.id.selectAll, 1, android.R.string.selectAll).setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
        menu.add(0, android.R.id.shareText, 2, "Share").setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
        return true;
      }
      @Override public boolean onPrepareActionMode(ActionMode mode, Menu menu) { return false; }
      @Override public boolean onActionItemClicked(ActionMode mode, MenuItem item) {
        if (item.getItemId() == android.R.id.selectAll) {
          if (!selectAllDocumentText()) return false;
          refreshDocumentSelection();
          mode.invalidateContentRect();
          return true;
        }
        if (item.getItemId() == android.R.id.shareText) {
          byte[] selection = documentSelectionText();
          if (selection == null || selection.length == 0) return false;
          Intent share = new Intent(Intent.ACTION_SEND).setType("text/plain")
              .putExtra(Intent.EXTRA_TEXT, new String(selection, java.nio.charset.StandardCharsets.UTF_8));
          startActivity(Intent.createChooser(share, null));
        } else if (item.getItemId() != android.R.id.copy || !copyDocumentSelection()) return false;
        mode.finish();
        return true;
      }
      @Override public void onDestroyActionMode(ActionMode mode) { documentSelectionMenu = null; }
      @Override public void onGetContentRect(ActionMode mode, View view, Rect out) {
        if (documentHandles == null) return;
        int at = documentHandles[3] > 0 ? 0 : 4;
        int x = Math.round(documentHandles[at]), y = Math.round(documentHandles[at + 1]);
        out.set(x, y, x + Math.round(documentHandles[at + 2]), y + Math.round(documentHandles[at + 3]));
      }
    }, ActionMode.TYPE_FLOATING);
  }

  // every sample carries all pointers; only `changed` moved on a down or up, as UIKit reports.
  private void sendTouches(MotionEvent event, int phase, int changed, long time) {
    int count = event.getPointerCount();
    float density = getResources().getDisplayMetrics().density;
    float[] points = new float[count * 3];
    for (int i = 0; i < count; i++) {
      points[i * 3] = event.getPointerId(i);
      points[i * 3 + 1] = event.getX(i) / density;
      points[i * 3 + 2] = event.getY(i) / density;
    }
    deliverTouches(touchRoot, phase, changed, points, time);
    requestFrame();
  }

  private void scrollMoved(long node, int x, int y) {
    publishNativeScroll(node, SCROLL_MOVED, x, y, 0, 0);
  }

  protected final void publishNativeScroll(long node, int phase, int x, int y, float vx, float vy) {
    if (!attached) return;
    float density = getResources().getDisplayMetrics().density;
    long time = SystemClock.uptimeMillis();
    scrollVelocity[0] = vx;
    scrollVelocity[1] = vy;
    int source = mount.recordScrollPhase(node, phase, x, y, time, scrollVelocity);
    reportScroll(node, phase, x / density, y / density,
        scrollVelocity[0] / density, scrollVelocity[1] / density, time, source);
    requestFrame();
  }

  private void configureInput(long node, String props) { mount.configureInput(node, props); }

  private void configureDateInput(long node, byte[] props) { mount.configureDateInput(node, props); }
  private void configureRangeInput(long node, byte[] props) { mount.configureRangeInput(node, props); }
  private void configureCheckable(long node, byte[] props) { mount.configureCheckable(node, props); }

  private void configureSelect(long node, byte[] props) { mount.configureSelect(node, props); }

  private void commandInput(long node, String name, String args) { mount.commandInput(node, name, args); }

  private void releaseInput(long node) { mount.releaseInput(node); }

  private void configureKeyboardGesture(long node, boolean show, boolean dismiss,
      boolean followsFinger, boolean boxNone, double offset) {
    mount.configureKeyboardGesture(node, show, dismiss, followsFinger, boxNone, offset);
  }

  private void configureScroll(long node, int flags, double decelerationRate,
      double snapInterval, double[] snapOffsets) {
    mount.configureScroll(node, flags, decelerationRate, snapInterval, snapOffsets);
  }

  private void commandScroll(long node, int command, double x, double y, boolean animated) {
    mount.commandScroll(node, command, x, y, animated);
    requestFrame();
  }

  final void stopScrollSeek(long node) { mount.stopScrollSeek(node); }

  final int scrollEnd(long node) { return mount.scrollEnd(node); }

  final boolean joinScrollEnd(long node, double rest, double travel, double velocity) {
    return mount.joinScrollEnd(node, rest, travel, velocity);
  }

  native void scrollSeek(long node, double velocity);
  native int scrollSeekFrame(long node, double end, double[] position);
  native void scrollSeekStop(long node);
  native boolean scrollJoinsEnd(long node, double rest, double travel);
  native double cssScrollRest(long node, boolean horizontal, double rest, double from);

  private String initialURL() {
    Intent intent = getIntent();
    return Intent.ACTION_VIEW.equals(intent.getAction()) ? intent.getDataString() : null;
  }

  // `one test` hands a debug-signed app a script to run before the app's own code
  private String testScript() {
    Intent intent = getIntent();
    String script = intent == null ? null : intent.getStringExtra("one.test.script");
    if (script == null) return null;
    try {
      Bundle data = getPackageManager()
          .getApplicationInfo(getPackageName(), PackageManager.GET_META_DATA).metaData;
      return data != null && data.getBoolean("one.testable") ? script : null;
    } catch (PackageManager.NameNotFoundException error) {
      throw new IllegalStateException(error);
    }
  }

  private String pendingLink() {
    if (!freshLink) return null;
    freshLink = false;
    return initialURL();
  }

  private boolean handleIntent(int operation, String target) {
    Intent intent = operation == 2
        ? new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", getPackageName(), null))
        : new Intent(Intent.ACTION_VIEW, Uri.parse(target));
    if (operation == 0) return intent.resolveActivity(getPackageManager()) != null;
    return openIntent(intent);
  }

  private boolean showShare(String title, String message, String dialogTitle) {
    Intent send = PeachShare.send(title, message);
    Intent chooser = Intent.createChooser(send, dialogTitle).addCategory(Intent.CATEGORY_DEFAULT);
    return openIntent(chooser);
  }

  void chooseWebFiles(PeachWebView view, FileChooserParams params, ValueCallback<Uri[]> callback) {
    finishWebFileChooser(null);
    Intent pick = params.createIntent();
    if (Intent.ACTION_GET_CONTENT.equals(pick.getAction()))
      pick.setAction(Intent.ACTION_OPEN_DOCUMENT);
    pick.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
    webFileRequestCode = webFileRequestCode == 0x7fff ? 0x7000 : webFileRequestCode + 1;
    webFileOwner = view;
    webFileResult = callback;
    try {
      startActivityForResult(pick, webFileRequestCode);
    } catch (ActivityNotFoundException exception) {
      finishWebFileChooser(null);
    }
  }

  void cancelWebFileChooser(PeachWebView view) {
    if (webFileOwner == view) finishWebFileChooser(null);
  }

  private void finishWebFileChooser(Uri[] selected) {
    ValueCallback<Uri[]> callback = webFileResult;
    webFileResult = null;
    webFileOwner = null;
    if (callback != null) callback.onReceiveValue(selected);
  }

  @Override protected void onActivityResult(int code, int result, Intent data) {
    super.onActivityResult(code, result, data);
    if ((share != null && share.onResult(code, result, data))
        || (media != null && media.onResult(code, result, data))
        || (contacts != null && contacts.onResult(code, result, data))
        || (photoLibrary != null && photoLibrary.onResult(code, result))) return;
    if (code != webFileRequestCode || webFileResult == null) return;
    if (result != RESULT_OK || data == null) {
      finishWebFileChooser(null);
      return;
    }
    ClipData files = data.getClipData();
    Uri[] selected;
    if (files == null) {
      selected = FileChooserParams.parseResult(result, data);
    } else {
      selected = new Uri[files.getItemCount()];
      for (int i = 0; i < selected.length; i++) selected[i] = files.getItemAt(i).getUri();
    }
    int read = Intent.FLAG_GRANT_READ_URI_PERMISSION;
    if (selected != null) {
      for (Uri uri : selected) {
        if (uri == null || !"content".equals(uri.getScheme())
            || checkUriPermission(uri, Process.myPid(), Process.myUid(), read)
                != PackageManager.PERMISSION_GRANTED) {
          finishWebFileChooser(null);
          return;
        }
      }
    }
    finishWebFileChooser(selected);
  }

  protected String openFile(String uri, String mimeType) {
    return "Android file viewing requires a One build.";
  }

  protected final boolean openIntent(Intent intent) {
    try {
      startActivity(intent);
      return true;
    } catch (ActivityNotFoundException exception) {
      return false;
    }
  }

  @Override public void onPictureInPictureModeChanged(boolean active, Configuration configuration) {
    super.onPictureInPictureModeChanged(active, configuration);
    if (pictureInPicture != null) pictureInPicture.onModeChanged(active);
  }

  @Override protected void onNewIntent(Intent intent) {
    super.onNewIntent(intent);
    if (browser.onNewIntent(intent)
        || quickActions().onNewIntent(intent)
        || shareTarget().receive(intent))
      return;
    setIntent(intent);
    if (intent != null && intent.getBooleanExtra("dev.peach.core.LAUNCHER_HANDOFF", false))
      rootBack.setEnabled(true);
    readNotificationResponse(intent);
    String url = initialURL();
    if (url != null) {
      if (attached) deliverLink(url);
      else freshLink = true;
    }
  }

  private void setBackEnabled(boolean enabled) {
    pageBack.setEnabled(enabled);
    raisePageBack();
  }

  // the dispatcher asks the callback added last first, and fragments add theirs as they start
  void raisePageBack() {
    if (!pageBack.isEnabled()) return;
    pageBack.remove();
    getOnBackPressedDispatcher().addCallback(this, pageBack);
  }

  private void statusBar(boolean visibility, boolean enabled) {
    choseStatusBarContent |= !visibility;
    if (Build.VERSION.SDK_INT >= 30) {
      WindowInsetsController controller = getWindow().getInsetsController();
      if (controller == null) return;
      if (visibility) {
        if (enabled) {
          controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
          controller.hide(WindowInsets.Type.statusBars());
        } else {
          controller.show(WindowInsets.Type.statusBars());
        }
      } else {
        int light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS;
        controller.setSystemBarsAppearance(enabled ? light : 0, light);
      }
    } else {
      View decor = getWindow().getDecorView();
      int flag = visibility ? View.SYSTEM_UI_FLAG_FULLSCREEN : View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR;
      int flags = decor.getSystemUiVisibility();
      decor.setSystemUiVisibility(enabled ? flags | flag : flags & ~flag);
    }
  }

  @SuppressWarnings("unused") // called by the native runtime when javascript leaves a back press to the activity
  private void defaultBack() {
    boolean enabled = pageBack.isEnabled();
    pageBack.setEnabled(false);
    getOnBackPressedDispatcher().onBackPressed();
    pageBack.setEnabled(enabled);
  }

  private String localAuthenticationStatus() {
    if (Build.VERSION.SDK_INT < 30 ||
        checkSelfPermission(android.Manifest.permission.USE_BIOMETRIC) != PackageManager.PERMISSION_GRANTED) {
      return "{\"available\":false,\"biometryType\":\"none\"}";
    }
    int status = getSystemService(BiometricManager.class)
        .canAuthenticate(BiometricManager.Authenticators.BIOMETRIC_STRONG);
    if (status == BiometricManager.BIOMETRIC_SUCCESS)
      return "{\"available\":true,\"biometryType\":\"unknown\"}";
    String type = status == BiometricManager.BIOMETRIC_ERROR_NO_HARDWARE ? "none" : "unknown";
    return "{\"available\":false,\"biometryType\":\"" + type + "\",\"errorCode\":" + status + "}";
  }

  private boolean passkeysAvailable() {
    return passkeys().available();
  }

  private void readNotificationResponse(Intent intent) {
    try {
      org.json.JSONObject response = PeachNotifications.takeResponse(this, intent);
      if (response != null) {
        lastNotificationResponse = response;
        String id = response.getJSONObject("notification").getJSONObject("request").getString("identifier");
        pendingNotificationResponses.put(id, response);
        emitNotification("response", response);
      }
    } catch (org.json.JSONException failure) {
      android.util.Log.e("One", "Invalid notification response", failure);
    }
  }

  boolean emitNotification(String type, org.json.JSONObject value) throws org.json.JSONException {
    if (!attached) return false;
    boolean listening = deliverNotificationEvent(new org.json.JSONObject()
        .put("type", type).put("value", value).toString());
    if (listening) requestFrame();
    return listening;
  }

  private String notificationsCommand(String command, String json) {
    org.json.JSONObject reply = new org.json.JSONObject();
    try {
      Object result;
      if (command.equals("getLastResponse")) result = lastNotificationResponse;
      else if (command.equals("clearLastResponse")) { lastNotificationResponse = null; result = null; }
      else if (command.equals("getPendingResponses"))
        result = new org.json.JSONArray(pendingNotificationResponses.values());
      else if (command.equals("acknowledgeResponse")) {
        pendingNotificationResponses.remove(new org.json.JSONTokener(json).nextValue());
        result = null;
      }
      else if (command.equals("registerPush")) result = PeachPush.register(this);
      else result = PeachNotifications.call(this, command, new org.json.JSONTokener(json).nextValue());
      reply.put("result", result == null ? org.json.JSONObject.NULL : result);
    } catch (org.json.JSONException | IllegalArgumentException | SecurityException failure) {
      return new org.json.JSONObject(java.util.Collections.singletonMap(
          "error", "E_NOTIFICATIONS_ANDROID: " + failure.getMessage())).toString();
    }
    return reply.toString();
  }

  private boolean requestNotificationPermission() {
    if (Build.VERSION.SDK_INT < 33 || notificationPermissionPending || isFinishing() ||
        checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED)
      return false;
    try {
      if (!PeachNotifications.permission(this).optBoolean("canAskAgain")) return false;
    } catch (org.json.JSONException failure) {
      return false;
    }
    notificationPermissionPending = true;
    requestPermissions(new String[] {android.Manifest.permission.POST_NOTIFICATIONS}, NOTIFICATION_PERMISSION);
    return true;
  }

  private boolean notificationsPushEnabled() {
    return getResources().getIdentifier("google_app_id", "string", getPackageName()) != 0;
  }

  @Override public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
    super.onRequestPermissionsResult(code, permissions, results);
    try {
      if ((media != null && media.onPermission(code))
          || (speech != null && speech.onPermission(code))
          || (audio != null && audio.onPermission(code))
          || (location != null && location.onPermission(code))
          || (contacts != null && contacts.onPermission(code))
          || (calendar != null && calendar.onPermission(code))
          || (photoLibrary != null && photoLibrary.onPermission(code))
          || code != NOTIFICATION_PERMISSION) return;
      notificationPermissionPending = false;
      PeachNotifications.markPermissionRequested(this);
      emitNotification("permission", PeachNotifications.permission(this));
    } catch (org.json.JSONException failure) {
      android.util.Log.e("One", "Invalid notification permission result", failure);
    }
  }

  private boolean performPasskey(boolean register, String json) {
    return passkeys().perform(register, json, this::deliverPasskey);
  }

  private boolean authenticateLocally(String reason) {
    if (Build.VERSION.SDK_INT < 30 || isFinishing() || isDestroyed() ||
        localAuthentication != null ||
        checkSelfPermission(android.Manifest.permission.USE_BIOMETRIC) != PackageManager.PERMISSION_GRANTED) {
      return false;
    }
    CancellationSignal request = new CancellationSignal();
    localAuthentication = request;
    BiometricPrompt prompt = new BiometricPrompt.Builder(this)
        .setTitle(reason)
        .setAllowedAuthenticators(BiometricManager.Authenticators.BIOMETRIC_STRONG)
        .setNegativeButton(getString(android.R.string.cancel), getMainExecutor(),
            (dialog, button) -> finishLocalAuthentication(request, false, null, null))
        .build();
    prompt.authenticate(request, getMainExecutor(), new BiometricPrompt.AuthenticationCallback() {
      @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult result) {
        finishLocalAuthentication(request, true, null, null);
      }

      @Override public void onAuthenticationError(int error, CharSequence message) {
        String code = "E_LOCAL_AUTH_FAILED";
        if (error == BiometricPrompt.BIOMETRIC_ERROR_CANCELED ||
            error == BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED) code = null;
        else if (error == BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT ||
            error == BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT_PERMANENT) code = "E_LOCAL_AUTH_LOCKOUT";
        else if (error == BiometricPrompt.BIOMETRIC_ERROR_NO_BIOMETRICS)
          code = "E_LOCAL_AUTH_NOT_ENROLLED";
        finishLocalAuthentication(request, false, code, message.toString());
      }
    });
    return true;
  }

  private void finishLocalAuthentication(CancellationSignal request, boolean success,
      String code, String message) {
    if (localAuthentication != request) return;
    localAuthentication = null;
    deliverLocalAuthentication(success, code, message);
  }

  private boolean showAlert(int id, String title, String message, String positive,
                            String negative, String neutral, String[] items, boolean cancelable) {
    if (isFinishing() || isDestroyed()) return false;
    if (alert != null) alert.dismiss();
    AlertDialog.Builder builder = new AlertDialog.Builder(this)
        .setTitle(title).setMessage(message).setCancelable(cancelable);
    int[] selected = {Integer.MIN_VALUE};
    android.content.DialogInterface.OnClickListener click = (dialog, button) -> selected[0] = button;
    if (positive != null) builder.setPositiveButton(positive, click);
    if (negative != null) builder.setNegativeButton(negative, click);
    if (neutral != null) builder.setNeutralButton(neutral, click);
    if (items != null) builder.setItems(items, click);
    AlertDialog dialog = builder.create();
    dialog.setOnDismissListener(ignored -> {
      if (alert == dialog) alert = null;
      deliverAlert(id, selected[0]);
    });
    try {
      dialog.show();
      alert = dialog;
      return true;
    } catch (WindowManager.BadTokenException exception) {
      return false;
    }
  }

  private void configureMenuTrigger(long node, long trigger, int activation) {
    if (trigger == 0) mount.configureMenuTrigger(node, activation);
    else mount.configureContextMenu(node, trigger, activation == 1);
  }

  private void configureProgress(long node, byte[] props) {
    mount.configureProgress(node, props);
  }

  private double[] switchSize() { return PeachSwitch.size(this); }

  private void configureSwitch(long node, String props) { mount.configureSwitch(node, props); }

  private void configurePager(long node, byte[] props) { mount.configurePager(node, props); }

  private void commandPager(long node, String name, String payload) {
    mount.commandPager(node, name, payload);
    requestFrame();
  }

  private void configureTabs(long node, byte[] props) {
    mount.configureTabs(node, props);
  }

  private void configureSheet(long node, byte[] props) { mount.configureSheet(node, props); }

  private void configureTooltip(long node, byte[] props) { mount.configureTooltip(node, props); }

  private void configureSwipeRow(long node, byte[] props) {
    mount.configureSwipeRow(node, props);
    requestFrame();
  }

  private void configureDOMPresentation(long node, byte[] props) {
    mount.configureDOMPresentation(node, props);
    requestFrame();
  }

  private void configureStack(long node, long[] screens, long[] leaving, boolean active, long[] animations) {
    mount.configureStack(node, screens, leaving, active, animations);
  }

  private void configureToolbar(long node, byte[] props) { mount.configureToolbar(node, props); }

  private String embeddedAssetURL(String name, String data) {
    if (!name.matches("(audio-[a-f0-9]{32}|[a-f0-9]{32}@[0-9.]+x\\.[a-z0-9]+)")) return null;
    File directory = new File(getCacheDir(), "PeachAssets");
    if (!directory.isDirectory() && !directory.mkdirs()) return null;
    // the One Android font loader reads URL.getPath() without percent decoding.
    File file = new File(directory, name.replace('@', '-'));
    if (!file.isFile()) {
      AtomicFile asset = new AtomicFile(file);
      FileOutputStream output = null;
      try {
        output = asset.startWrite();
        if (data == null) {
          try (InputStream input = getAssets().open("one-native-assets/" + name)) {
            byte[] buffer = new byte[8192];
            int count;
            while ((count = input.read(buffer)) != -1) output.write(buffer, 0, count);
          }
        } else {
          output.write(Base64.decode(data, Base64.DEFAULT));
        }
        asset.finishWrite(output);
      } catch (IOException | IllegalArgumentException error) {
        asset.failWrite(output);
        return null;
      }
    }
    return Uri.fromFile(file).toString();
  }

  protected PeachText.TypefaceResolver typefaceResolver() {
    return host.fonts()::resolve;
  }

  private boolean isFontLoaded(String family) {
    return host.fonts().isLoaded(family);
  }

  private void registerBundledFonts() {
    fonts.registerBundled();
  }

  protected Drawable createViewDrawable(JSONObject props) {
    throw new UnsupportedOperationException("React Native view feedback requires the Android React host");
  }

  private void showSystemButton(long node, int state) { mount.showSystemButton(node, state, pressX, pressY); }

  private void showPlaceholderColor(long node, boolean styled, int color) {
    mount.showPlaceholderColor(node, styled ? color : null);
  }

  private void configureViewFeedback(long node, String props) {
    mount.configureViewFeedback(node, props);
  }

  private void updateViewHotspot(long node, double x, double y) {
    View view = mount.view(node);
    if (view == null) return;
    float density = getResources().getDisplayMetrics().density;
    view.drawableHotspotChanged((float) x * density, (float) y * density);
  }

  private void setViewPressed(long node, boolean pressed) {
    View view = mount.view(node);
    if (view != null) view.setPressed(pressed);
  }

  private void configureCompose(long node, byte[] props) { mount.configureCompose(node, props); }
  private void configureKotlinSource(long node, byte[] props) { mount.configureKotlinSource(node, props); }

  protected ViewGroup createNativeScrollView(Context context, long node, boolean horizontal) {
    return null;
  }

  protected PeachMount.KotlinSourceView createKotlinSourceView(Context context, long node, Runnable takeTouch,
      java.util.function.BiConsumer<String, String> events) {
    return new PeachKotlinSourceView(context, takeTouch, events);
  }

  protected PeachMount.ReservedRegionsView createReservedRegionsView(Context context,
      java.util.function.BiConsumer<String, String> events) {
    throw new UnsupportedOperationException("Reserved regions require the One Android host");
  }

  // the app's binding constructs the camera, so an app that never shows one ships no CameraX
  final PeachMount.CameraView createCameraView(Context context, long node, BiConsumer<String, String> events) {
    return PeachAppNativeSources.camera(this, context, node, events);
  }

  private void configureCamera(long node, byte[] props) { mount.configureCamera(node, props); }

  private void applyCameraZoom(long node, double zoom) {
    View view = mount.view(node);
    if (view instanceof PeachMount.CameraView) ((PeachMount.CameraView) view).applyZoom(zoom);
  }

  private void cameraCommand(long node, String name, String args) { mount.cameraCommand(node, name, args); }

  private void configureVideo(long node, byte[] props) { mount.configureVideo(node, props); }
  private void configureMap(long node, byte[] props) { mount.configureMap(node, props); }

  private void configureEffect(long node, String kind, byte[] props) {
    mount.configureEffect(node, kind, props);
  }

  protected PeachMount.EffectView createEffectView(Context context, String kind) {
    if ("mask".equals(kind)) return new PeachMount.EffectView(new OneNativeMaskView(context), props -> {});
    if ("edgeFade".equals(kind)) {
      PeachEdgeFade view = new PeachEdgeFade(context);
      // a remount can resize the scroll content the fade follows
      return new PeachMount.EffectView(view, props -> view.configure(new PeachContainerRecord(props)), view::invalidate);
    }
    if ("blur".equals(kind)) {
      OneNativeBlurView view = new OneNativeBlurView(context);
      // effect_record.h Blur
      return new PeachMount.EffectView(view, props -> {
        PeachContainerRecord record = new PeachContainerRecord(props);
        view.setTint(record.string("default"));
        view.setIntensity(record.number());
      });
    }
    throw new UnsupportedOperationException("Native effects require the One Android host: " + kind);
  }

  private void configureWebView(long node, byte[] props) { mount.configureWebView(node, props); }

  private void commandWebView(long node, String name, String args) { mount.commandWebView(node, name, args); }

  private void configureScrollMarker(long node) { mount.configureScrollMarker(node); }

  private void configureReservedRegions(long node) { mount.configureReservedRegions(node); }

  private String showAndroidMenu(long node, int request, byte[] items, int gravity) {
    PeachMount.Location loc = mount.locate(node);
    return menu().show(loc == null ? null : loc.host, items, gravity, selection -> root.post(() ->
        deliverAndroidMenu(request, selection == null ? null : selection.type,
            selection == null ? null : selection.id, selection != null && selection.value,
            selection == null ? 0 : selection.index)));
  }

  @Override public void onConfigurationChanged(Configuration configuration) {
    super.onConfigurationChanged(configuration);
    java.util.Arrays.fill(materialContexts, null);
    mount.resetAppearanceContexts();
    if (pageStyle >= 0) followPageStyle(pageStyle);
    host.screenOrientation.changed();
    attachDevice();
  }

  @Override protected void onDestroy() {
    if (attached) beginDetach();
    host.detach(this);
    if (skinRipple != null) skinRipple.close();
    setCommandKeysEnabled(false);
    mount.cancelContextPress();
    mount.closePresentations();
    mount.closeWebViews();
    mount.closeVideoViews();
    mount.closeCameraViews();
    mount.closeMapViews();
    mount.closeComposeViews();
    mount.closeKotlinSourceViews();
    imageLoader.close();
    if (fonts != null) fonts.close();
    if (clipboard != null) clipboard.close();
    if (device != null) device.close();
    if (network != null) network.close();
    if (battery != null) battery.close();
    if (display != null) display.close();
    if (windowRate != null) windowRate.close();
    if (share != null) share.close();
    if (purchases != null) purchases.close();
    browser.close();
    if (motion != null) motion.close();
    if (location != null) location.close();
    if (calendar != null) calendar.close();
    PeachWidgets.detach();
    if (screenCapture != null) screenCapture.close();
    if (secureStore != null) secureStore.close();
    if (media != null) media.close();
    if (speech != null) speech.close();
    if (synthesis != null) synthesis.close();
    if (audio != null) audio.close();
    if (nativeSources != null) nativeSources.close();
    accessibility.removeAccessibilityStateChangeListener(accessibilityChanged);
    accessibility.removeTouchExplorationStateChangeListener(touchExplorationChanged);
    if (accessibilityServices != null) accessibilityServices.close();
    if (animatorScaleRegistered) {
      getContentResolver().unregisterContentObserver(animatorScaleChanged);
      animatorScaleRegistered = false;
    }
    if (contrast != null) contrast.close();
    if (alert != null) alert.dismiss();
    if (localAuthentication != null) localAuthentication.cancel();
    localAuthentication = null;
    if (passkeys != null) passkeys.close();
    if (menu != null) menu.close();
    finishAllHeldScrolls();
    if (attached) {
      reports.deliver(false);
      detach();
    }
    attached = false;
    frames.close();
    runtimeHandler.removeCallbacksAndMessages(null);
    mount.releasePublished();
    super.onDestroy();
  }

  private native void attach(float width, float height, float windowHeight, float density,
                             float top, float right, float bottom, float left, boolean dark,
                             float fontScale, boolean hasHingeSensor, float hingeAngle,
                             boolean resumed, boolean focused, boolean reducedMotion,
                             boolean highContrast, String cacheDirectory, String testScript);
  private native void requestDisplay();
  private static native int pageStyle(long core, int surface);
  private native String unsettled();
  private native void frame(double time, double refresh, double shown);
  private native void trimMemory(boolean full);
  private native void presentShaders();
  native void updateGPUSurface(long node, Surface surface);
  private native void setDrawnWindow(long node, Surface surface, int width, int height);
  native boolean retireGPUSurface(long node, SurfaceTexture texture);
  private native boolean prepareSkinRipple(Bitmap image, String source);
  private native void setSkinRippleSurface(Surface surface);
  private native boolean drawSkinRipple(float seconds);
  private native void releaseSkinRipple();
  private native void deliverElementCapture(int request, Bitmap image,
      double x, double y, double width, double height);
  private native void beginDetach();
  private native void detach();
  private native void deliverLink(String url);
  private native void deliverBack();
  private native boolean deliverCommandKey(String key, int modifiers);
  private native boolean deliverKey(int action, String key, String code, int modifiers,
      boolean repeat, boolean composing, long time);
  private native void commandStateChanged();
  private native String commandShortcuts();
  private native void deliverAlert(int id, int selection);
  private native void deliverLocalAuthentication(boolean success, String code, String message);
  private native void deliverPasskey(String credential, String failure);
  private native boolean deliverNotificationEvent(String event);
  private native void deliverAndroidMenu(int request, String type, String id,
      boolean value, int sourceIndex);
  private native void deliverTouches(long inputRoot, int phase, int changed, float[] points, double time);
  private native boolean allowsScrollPan(long node, float dx, float dy, boolean canScroll);
  private native boolean cancelScrollTouches(long node);
  final native boolean nativeGestureBlocked(long node);
  private native float[] selectionHandles(float density);
  private native boolean selectionDragging();
  private native boolean copyDocumentSelection();
  private native boolean selectAllDocumentText();
  private native byte[] documentSelectionText();
  private native long[] hitPath(long inputRoot, float x, float y);
  private native void reportScroll(long node, int phase, double x, double y,
                                   double vx, double vy, double time, int source);
  private native void reportHinge(float angle);
  private native void reportAppState(boolean resumed);
  private native void reportAppFocus(boolean focused);
  private native void reportAccessibilityState(String event, boolean enabled);
  private native void reportKeyboard(int phase, float height, float progress, long duration, int target,
                                     boolean inFrame);
  private native void reportReactKeyboard(boolean visible, float x, float y, float width, float height,
                                          boolean inFrame);
  private native void deliverMeasurements();
  private native void deliverInput(long node, String name, String payload);
  private native void deliverContainer(long node, String event, String payload, boolean inFrame);
  private native void requestContainerFrame();
  private native void deliverImageRequest(int request, int width, int height, String error);
  native String registerFontAsset(String path);
  native boolean registerInlineFont(String family, byte[] bytes);
  // the core keeps the picture for as long as an element shows the resource
  private native boolean imageReady(int resource, int width, int height, byte[] encoded, long svg,
                                    PeachImageLoader.Picture picture);
  private native PeachImageLoader.Picture picture(int resource);
}
