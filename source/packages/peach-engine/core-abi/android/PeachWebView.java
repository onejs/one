package dev.peach.core;

import android.content.Context;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.view.MotionEvent;
import android.webkit.CookieManager;
import android.webkit.RenderProcessGoneDetail;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebMessage;
import android.webkit.WebMessagePort;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;
import java.util.Objects;
import java.util.UUID;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachWebView extends WebView {
  private final PeachActivity activity;
  private final Handler main = new Handler(Looper.getMainLooper());
  private final Runnable takeNativeTouch;
  private final BiConsumer<String, String> events;
  private final Uri documentOrigin = Uri.parse("https://" + UUID.randomUUID() + ".invalid");
  private Props props;
  private Source loadedSource;
  private WebMessagePort port;
  private WebView popup;
  private boolean failed;
  private boolean closed;

  static final class Props {
    private static final String[] EVENTS = {
      "onLoadingStart",
      "onLoadingFinish",
      "onLoadingError",
      "onLoadingSubResourceError",
      "onLoadingProgress",
      "onHttpError",
      "onMessage",
      "onShouldStartLoadWithRequest",
      "onOpenWindow",
      "onRenderProcessGone",
      "onScroll",
    };

    final boolean javaScriptEnabled;
    final boolean javaScriptCanOpenWindowsAutomatically;
    final boolean setSupportMultipleWindows;
    final boolean hasOnOpenWindowEvent;
    final boolean domStorageEnabled;
    final boolean cacheEnabled;
    final boolean thirdPartyCookiesEnabled;
    final boolean scalesPageToFit;
    final boolean setBuiltInZoomControls;
    final boolean setDisplayZoomControls;
    final boolean mediaPlaybackRequiresUserAction;
    final boolean scrollEnabled;
    final boolean showsHorizontalScrollIndicator;
    final boolean showsVerticalScrollIndicator;
    final boolean nestedScrollEnabled;
    final boolean messagingEnabled;
    final String userAgent, overScrollMode, injectedScript, injectedObject;
    final Source source;
    final int eventMask;

    Props(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      javaScriptEnabled = record.flag();
      javaScriptCanOpenWindowsAutomatically = record.flag();
      setSupportMultipleWindows = record.flag();
      hasOnOpenWindowEvent = record.flag();
      domStorageEnabled = record.flag();
      cacheEnabled = record.flag();
      thirdPartyCookiesEnabled = record.flag();
      scalesPageToFit = record.flag();
      setBuiltInZoomControls = record.flag();
      setDisplayZoomControls = record.flag();
      mediaPlaybackRequiresUserAction = record.flag();
      scrollEnabled = record.flag();
      showsHorizontalScrollIndicator = record.flag();
      showsVerticalScrollIndicator = record.flag();
      nestedScrollEnabled = record.flag();
      messagingEnabled = record.flag();
      eventMask = (int) record.number();
      userAgent = record.string();
      overScrollMode = record.string("");
      injectedScript = record.string("");
      injectedObject = record.string("null");
      source = record.flag() ? new Source(record) : null;
    }

    boolean listens(String event) {
      for (int index = 0; index < EVENTS.length; index++)
        if (EVENTS[index].equals(event)) return (eventMask & (1 << index)) != 0;
      return false;
    }
  }

  private static final class Source {
    final String html, baseUrl, url, method, body;
    final Map<String, String> headers = new HashMap<>();

    Source(PeachContainerRecord record) {
      html = record.string();
      baseUrl = record.string();
      url = record.string("");
      method = record.string("");
      body = record.string("");
      int count = record.count();
      for (int index = 0; index < count; index++) headers.put(record.string(""), record.string(""));
    }

    boolean same(Source other) {
      return other != null && Objects.equals(html, other.html) && Objects.equals(baseUrl, other.baseUrl)
          && url.equals(other.url) && method.equals(other.method) && body.equals(other.body)
          && headers.equals(other.headers);
    }
  }

  PeachWebView(PeachActivity activity, Context context, Runnable takeNativeTouch, BiConsumer<String, String> events) {
    super(context);
    this.activity = activity;
    this.takeNativeTouch = takeNativeTouch;
    this.events = events;
    getSettings().setAllowFileAccess(false);
    getSettings().setAllowContentAccess(false);
    setWebViewClient(new WebViewClient() {
      @Override public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
        if (!request.isForMainFrame()) return false;
        String url = request.getUrl().toString();
        if (props != null && props.listens("onShouldStartLoadWithRequest")) {
          emit("onShouldStartLoadWithRequest", page(url, false, "isTopFrame", true));
          return true;
        }
        return origin(request.getUrl()) == null;
      }

      @Override public void onPageStarted(WebView view, String url, android.graphics.Bitmap icon) {
        failed = false;
        closePort();
        closePopup();
        activity.cancelWebFileChooser(PeachWebView.this);
        emit("onLoadingStart", page(url, true));
      }

      @Override public void onPageFinished(WebView view, String url) {
        if (failed || closed || !url.equals(getUrl())) return;
        runPageScript(url);
        emit("onLoadingFinish", page(url, false));
      }

      @Override public void onReceivedError(WebView view, WebResourceRequest request, WebResourceError error) {
        boolean main = request.isForMainFrame();
        if (main) failed = true;
        emit(main ? "onLoadingError" : "onLoadingSubResourceError", page(
            request.getUrl().toString(), false, "code", error.getErrorCode(),
            "description", error.getDescription().toString()));
      }

      @Override public void onReceivedHttpError(WebView view, WebResourceRequest request,
          WebResourceResponse response) {
        if (request.isForMainFrame())
          emit("onHttpError", page(request.getUrl().toString(), false,
              "statusCode", response.getStatusCode(), "description", response.getReasonPhrase()));
      }

      @Override public boolean onRenderProcessGone(WebView view, RenderProcessGoneDetail detail) {
        emit("onRenderProcessGone", fields("didCrash", detail.didCrash()));
        close();
        return true;
      }
    });
    setWebChromeClient(new WebChromeClient() {
      @Override public boolean onShowFileChooser(WebView view, ValueCallback<Uri[]> callback,
          FileChooserParams params) {
        if (closed) return false;
        activity.chooseWebFiles(PeachWebView.this, params, callback);
        return true;
      }

      @Override public boolean onCreateWindow(WebView view, boolean dialog, boolean userGesture,
          Message result) {
        if (closed || props == null || !props.hasOnOpenWindowEvent
            || (!userGesture && !getSettings().getJavaScriptCanOpenWindowsAutomatically()))
          return false;
        closePopup();
        WebView window = new WebView(getContext());
        popup = window;
        window.getSettings().setAllowFileAccess(false);
        window.getSettings().setAllowContentAccess(false);
        window.getSettings().setBlockNetworkLoads(true);
        window.setWebViewClient(new WebViewClient() {
          @Override public boolean shouldOverrideUrlLoading(WebView child, WebResourceRequest request) {
            if (child != popup || !request.isForMainFrame()) return true;
            String url = request.getUrl().toString();
            if ("about:blank".equals(url)) return false;
            emit("onOpenWindow", fields("targetUrl", url));
            closePopup();
            return true;
          }
        });
        ((WebViewTransport) result.obj).setWebView(window);
        result.sendToTarget();
        return true;
      }
      @Override public void onProgressChanged(WebView view, int progress) {
        emit("onLoadingProgress", page(getUrl(), progress < 100, "progress", progress / 100.0));
      }
    });
  }

  void configure(Props next) {
    if (closed) return;
    props = next;
    WebSettings settings = getSettings();
    settings.setJavaScriptEnabled(next.javaScriptEnabled);
    settings.setJavaScriptCanOpenWindowsAutomatically(next.javaScriptCanOpenWindowsAutomatically);
    settings.setSupportMultipleWindows(next.setSupportMultipleWindows);
    settings.setDomStorageEnabled(next.domStorageEnabled);
    settings.setCacheMode(next.cacheEnabled
        ? WebSettings.LOAD_DEFAULT : WebSettings.LOAD_NO_CACHE);
    settings.setUseWideViewPort(next.scalesPageToFit);
    settings.setLoadWithOverviewMode(next.scalesPageToFit);
    settings.setBuiltInZoomControls(next.setBuiltInZoomControls);
    settings.setDisplayZoomControls(next.setDisplayZoomControls);
    settings.setMediaPlaybackRequiresUserGesture(next.mediaPlaybackRequiresUserAction);
    settings.setUserAgentString(next.userAgent);
    CookieManager.getInstance().setAcceptThirdPartyCookies(this, next.thirdPartyCookiesEnabled);
    setHorizontalScrollBarEnabled(next.showsHorizontalScrollIndicator);
    setVerticalScrollBarEnabled(next.showsVerticalScrollIndicator);
    setNestedScrollingEnabled(next.nestedScrollEnabled);
    String overScroll = next.overScrollMode;
    setOverScrollMode("never".equals(overScroll) ? OVER_SCROLL_NEVER
        : "content".equals(overScroll) ? OVER_SCROLL_IF_CONTENT_SCROLLS : OVER_SCROLL_ALWAYS);
    if (!next.messagingEnabled) closePort();
    Source source = next.source;
    if (source == null || source.same(loadedSource)) return;
    loadedSource = source;
    closePort();
    if (source.html != null) {
      String base = source.baseUrl == null ? documentOrigin.toString() : source.baseUrl;
      if (origin(Uri.parse(base)) == null) base = documentOrigin.toString();
      loadDataWithBaseURL(base, source.html, "text/html", "UTF-8", base);
    } else {
      String url = source.url.isEmpty() ? "about:blank" : source.url;
      if (!isAllowedLoadUrl(url)) return;
      if ("POST".equalsIgnoreCase(source.method))
        postUrl(url, source.body.getBytes(StandardCharsets.UTF_8));
      else loadUrl(url, source.headers);
    }
  }

  private void runPageScript(String url) {
    if (props == null || !getSettings().getJavaScriptEnabled()) return;
    String object = props.injectedObject;
    String script = props.injectedScript;
    Uri origin = origin(Uri.parse(url));
    if (props.messagingEnabled && origin != null) {
      if (port != null) return;
      WebMessagePort[] channel = createWebMessageChannel();
      port = channel[0];
      port.setWebMessageCallback(new WebMessagePort.WebMessageCallback() {
        @Override public void onMessage(WebMessagePort sender, WebMessage message) {
          if (sender == port && message.getData() != null)
            emit("onMessage", page(url, false, "data", message.getData()));
        }
      });
      // transfer the port only to the current top-level origin.
      String token = UUID.randomUUID().toString();
      evaluateJavascript("(function() {"
          + "const receive = (event) => {"
          + "if (event.data !== " + JSONObject.quote(token) + " || !event.ports[0]) return;"
          + "window.removeEventListener('message', receive);"
          + "const port = event.ports[0];"
          + "window.ReactNativeWebView = { postMessage: (data) => port.postMessage(String(data)),"
          + "injectedObjectJson: () => " + JSONObject.quote(object) + " };"
          + "window.oneWebView = window.ReactNativeWebView;"
          + script + "\n}; window.addEventListener('message', receive);"
          + "})();", ignored -> {
            if (!closed && port == channel[0]) postWebMessage(
                new WebMessage(token, new WebMessagePort[] { channel[1] }), origin);
            else channel[1].close();
          });
    } else if (!script.isEmpty()) {
      evaluateJavascript("(function() {" + script + "\n})();", null);
    }
  }

  void command(String name, JSONArray arguments) {
    if (closed) return;
    String data = arguments.optString(0);
    switch (name) {
      case "goBack": goBack(); break;
      case "goForward": goForward(); break;
      case "reload": reload(); break;
      case "stopLoading": stopLoading(); break;
      case "loadUrl":
        if (isAllowedLoadUrl(data)) loadUrl(data);
        break;
      case "injectJavaScript": evaluateJavascript(data, null); break;
      case "postMessage":
        evaluateJavascript("document.dispatchEvent(new MessageEvent('message', { data: "
            + JSONObject.quote(data) + " }));", null);
        break;
      case "requestFocus": requestFocus(); break;
      case "focusInput":
        if (requestFocus()) PeachEditText.showKeyboard(this);
        break;
      case "clearFormData": clearFormData(); break;
      case "clearHistory": clearHistory(); break;
      case "clearCache": clearCache(arguments.optBoolean(0)); break;
      default: throw new IllegalArgumentException("Unknown Android WebView command " + name);
    }
  }

  private static boolean isAllowedLoadUrl(String url) {
    if (url == null || url.isEmpty()) return false;
    if ("about:blank".equals(url)) return true;
    return origin(Uri.parse(url)) != null;
  }

  private static Uri origin(Uri uri) {
    String scheme = uri.getScheme();
    if (uri.getHost() == null || uri.getUserInfo() != null
        || !("https".equals(scheme) || "http".equals(scheme))) return null;
    return new Uri.Builder().scheme(scheme).encodedAuthority(uri.getEncodedAuthority()).build();
  }

  private void emit(String event, JSONObject payload) {
    if (!closed && props != null && props.listens(event)) events.accept(event, payload.toString());
  }

  private JSONObject page(String url, boolean loading, Object... extra) {
    return fields(fields("url", url, "title", getTitle(), "loading", loading,
        "canGoBack", canGoBack(), "canGoForward", canGoForward()), extra);
  }

  private static JSONObject fields(Object... pairs) {
    return fields(new JSONObject(), pairs);
  }

  private static JSONObject fields(JSONObject result, Object... pairs) {
    try {
      for (int i = 0; i < pairs.length; i += 2)
        result.put((String) pairs[i], pairs[i + 1]);
      return result;
    } catch (JSONException exception) {
      throw new IllegalArgumentException("Invalid WebView event", exception);
    }
  }

  boolean canScrollAxis(int axis) {
    if (props != null && !props.scrollEnabled) return false;
    return axis == 0
        ? computeHorizontalScrollRange() > computeHorizontalScrollExtent()
        : computeVerticalScrollRange() > computeVerticalScrollExtent();
  }

  @Override public void scrollTo(int x, int y) {
    super.scrollTo(activity.heldScrollX(this, x), activity.heldScrollY(this, y));
  }

  @Override protected boolean overScrollBy(int deltaX, int deltaY, int scrollX, int scrollY,
      int scrollRangeX, int scrollRangeY, int maxOverScrollX, int maxOverScrollY, boolean isTouchEvent) {
    if (activity.isScrollHeldX(this)) {
      deltaX = 0;
      scrollX = activity.heldScrollX(this, scrollX);
    }
    if (activity.isScrollHeldY(this)) {
      deltaY = 0;
      scrollY = activity.heldScrollY(this, scrollY);
    }
    return super.overScrollBy(deltaX, deltaY, scrollX, scrollY,
        scrollRangeX, scrollRangeY, maxOverScrollX, maxOverScrollY, isTouchEvent);
  }

  @Override public boolean onTouchEvent(MotionEvent event) {
    if (props != null && !props.scrollEnabled && event.getActionMasked() == MotionEvent.ACTION_MOVE)
      return false;
    boolean handled = super.onTouchEvent(event);
    if (handled) takeNativeTouch.run();
    return handled;
  }

  @Override protected void onScrollChanged(int x, int y, int oldX, int oldY) {
    super.onScrollChanged(x, y, oldX, oldY);
    float density = getResources().getDisplayMetrics().density;
    emit("onScroll", fields("contentOffset", fields("x", x / density, "y", y / density),
        "contentSize", fields("width", computeHorizontalScrollRange() / density,
            "height", computeVerticalScrollRange() / density),
        "layoutMeasurement", fields("width", getWidth() / density, "height", getHeight() / density)));
  }

  private void closePopup() {
    WebView window = popup;
    popup = null;
    if (window != null) main.post(window::destroy);
  }

  private void closePort() {
    if (port != null) {
      port.close();
      port = null;
    }
  }

  void close() {
    if (closed) return;
    closed = true;
    closePort();
    closePopup();
    activity.cancelWebFileChooser(this);
    if (getParent() instanceof android.view.ViewGroup)
      ((android.view.ViewGroup) getParent()).removeView(this);
    destroy();
  }
}
