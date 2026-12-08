#import "PeachWebView.h"
#import <WebKit/WebKit.h>

static NSMutableDictionary<NSNumber*, void (^)(WKNavigationActionPolicy)>* policies;
static NSInteger nextPolicy = 0;

static WKWebViewConfiguration* webConfiguration(NSDictionary* props) {
  WKWebViewConfiguration* configuration = [WKWebViewConfiguration new];
#if TARGET_OS_OSX
  static WKProcessPool* pool;
  if (!pool) pool = [WKProcessPool new];
  configuration.processPool = pool;
#else
  configuration.allowsInlineMediaPlayback = [props[@"allowsInlineMediaPlayback"] boolValue];
  configuration.allowsPictureInPictureMediaPlayback = props[@"allowsPictureInPictureMediaPlayback"] == nil || [props[@"allowsPictureInPictureMediaPlayback"] boolValue];
#endif
  configuration.allowsAirPlayForMediaPlayback = props[@"allowsAirPlayForMediaPlayback"] == nil || [props[@"allowsAirPlayForMediaPlayback"] boolValue];
  configuration.mediaTypesRequiringUserActionForPlayback = props[@"mediaPlaybackRequiresUserAction"] == nil || [props[@"mediaPlaybackRequiresUserAction"] boolValue] ? WKAudiovisualMediaTypeAll : WKAudiovisualMediaTypeNone;
  return configuration;
}

@interface PeachWebView () <WKNavigationDelegate, WKUIDelegate, WKScriptMessageHandler
#if !TARGET_OS_OSX
, UIScrollViewDelegate
#endif
>
@end

#if TARGET_OS_OSX
@interface PeachWKWebView : WKWebView
@property(nonatomic) BOOL scrollEnabled;
@end
@implementation PeachWKWebView
- (void)scrollWheel:(NSEvent*)event {
  if (_scrollEnabled) [super scrollWheel:event];
  else [self.nextResponder scrollWheel:event];
}
@end

static WKContentWorld* iframeWorld() { return [WKContentWorld worldWithName:@"OneIFrame"]; }
#endif

@implementation PeachWebView {
  WKWebView* _web;
  NSDictionary* _props;
  NSDictionary* _source;
  NSURL* _pendingLocalSourceURL;
  NSMutableSet<NSNumber*>* _policies;
  BOOL _closed;
#if TARGET_OS_OSX
  NSString* _iframeHTML;
#endif
}

+ (void)policy:(NSInteger)identifier allowed:(BOOL)allowed {
  void (^reply)(WKNavigationActionPolicy) = policies[@(identifier)];
  [policies removeObjectForKey:@(identifier)];
  if (reply) reply(allowed ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}

- (instancetype)initWithProps:(NSDictionary*)props {
  return [self initWithConfiguration:webConfiguration(props)];
}

- (instancetype)initWithConfiguration:(WKWebViewConfiguration*)configuration {
  self = [super initWithFrame:CGRectZero];
  if (!self) return nil;
  if (!policies) policies = [NSMutableDictionary dictionary];
  _policies = [NSMutableSet set];
#if TARGET_OS_OSX
  _web = [[PeachWKWebView alloc] initWithFrame:self.bounds configuration:configuration];
  _web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  _web.underPageBackgroundColor = NSColor.clearColor;
#else
  _web = [[WKWebView alloc] initWithFrame:self.bounds configuration:configuration];
  _web.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
  _web.scrollView.delegate = self;
  _web.scrollView.directionalLockEnabled = YES;
  _web.opaque = NO;
  _web.backgroundColor = UIColor.clearColor;
  _web.scrollView.backgroundColor = UIColor.clearColor;
#endif
  _web.navigationDelegate = self;
  _web.UIDelegate = self;
  [self addSubview:_web];
  [_web addObserver:self forKeyPath:@"estimatedProgress" options:0 context:nil];
  return self;
}

#if TARGET_OS_OSX
- (BOOL)isFlipped { return YES; }
- (WKWebView*)nativeWebView { return _web; }
- (void)setScrollEnabled:(BOOL)enabled {
  static_cast<PeachWKWebView*>(_web).scrollEnabled = enabled;
}

- (void)configureIFrame:(NSString*)html title:(NSString*)title {
  [_web setAccessibilityLabel:title];
  if ([_iframeHTML isEqualToString:html]) return;
  if (!_iframeHTML) {
    WKUserContentController* content = _web.configuration.userContentController;
    [content addScriptMessageHandler:self contentWorld:iframeWorld() name:@"oneFrameLoad"];
    [content addUserScript:[[WKUserScript alloc] initWithSource:
      @"addEventListener('load', event => {"
       "if (event.isTrusted && event.target instanceof HTMLIFrameElement)"
       "window.webkit.messageHandlers.oneFrameLoad.postMessage(null);"
       "}, true);"
      injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES inContentWorld:iframeWorld()]];
    _web.UIDelegate = nil;
  }
  _iframeHTML = [html copy];
  [_web loadHTMLString:html baseURL:nil];
}
#endif

- (NSDictionary*)event {
  return @{@"url": _web.URL.absoluteString ?: @"", @"title": _web.title ?: @"",
    @"loading": @(_web.loading), @"canGoBack": @(_web.canGoBack), @"canGoForward": @(_web.canGoForward), @"lockIdentifier": @0};
}

- (void)send:(NSString*)event extra:(NSDictionary*)extra {
  if (_closed || !self.emit || ![_props[event] boolValue]) return;
  NSMutableDictionary* payload = [[self event] mutableCopy];
  [payload addEntriesFromDictionary:extra];
  self.emit(event, payload);
}

- (void)configure:(NSDictionary*)props {
  if (_closed) return;
  NSDictionary* old = _props;
  _props = [props copy];
  _web.configuration.defaultWebpagePreferences.allowsContentJavaScript = props[@"javaScriptEnabled"] == nil || [props[@"javaScriptEnabled"] boolValue];
  _web.configuration.preferences.fraudulentWebsiteWarningEnabled = props[@"fraudulentWebsiteWarningEnabled"] == nil || [props[@"fraudulentWebsiteWarningEnabled"] boolValue];
  _web.configuration.preferences.textInteractionEnabled = props[@"textInteractionEnabled"] == nil || [props[@"textInteractionEnabled"] boolValue];
  _web.allowsBackForwardNavigationGestures = [props[@"allowsBackForwardNavigationGestures"] boolValue];
#if TARGET_OS_OSX
  static_cast<PeachWKWebView*>(_web).scrollEnabled = props[@"scrollEnabled"] == nil || [props[@"scrollEnabled"] boolValue];
#else
  _web.scrollView.scrollEnabled = props[@"scrollEnabled"] == nil || [props[@"scrollEnabled"] boolValue];
  _web.scrollView.bounces = props[@"bounces"] == nil || [props[@"bounces"] boolValue];
  _web.scrollView.showsVerticalScrollIndicator = props[@"showsVerticalScrollIndicator"] == nil || [props[@"showsVerticalScrollIndicator"] boolValue];
  _web.scrollView.showsHorizontalScrollIndicator = props[@"showsHorizontalScrollIndicator"] == nil || [props[@"showsHorizontalScrollIndicator"] boolValue];
  _web.scrollView.automaticallyAdjustsScrollIndicatorInsets = NO;
  NSDictionary* inset = props[@"contentInset"];
  _web.scrollView.contentInset = UIEdgeInsetsMake([inset[@"top"] doubleValue], [inset[@"left"] doubleValue], [inset[@"bottom"] doubleValue], [inset[@"right"] doubleValue]);
  NSDictionary* indicator = props[@"scrollIndicatorInsets"];
  _web.scrollView.scrollIndicatorInsets = UIEdgeInsetsMake([indicator[@"top"] doubleValue], [indicator[@"left"] doubleValue], [indicator[@"bottom"] doubleValue], [indicator[@"right"] doubleValue]);
  NSArray* adjustments = @[@"automatic", @"scrollableAxes", @"never", @"always"];
  NSString* behavior = props[@"contentInsetAdjustmentBehavior"] ?: @"never";
  const NSUInteger adjustment = [adjustments indexOfObject:behavior];
  if (adjustment == NSNotFound) [NSException raise:NSInvalidArgumentException format:@"unsupported WebView content inset behavior %@", behavior];
  _web.scrollView.contentInsetAdjustmentBehavior = static_cast<UIScrollViewContentInsetAdjustmentBehavior>(adjustment);
  if (props[@"decelerationRate"]) _web.scrollView.decelerationRate = [props[@"decelerationRate"] doubleValue];
#endif
  NSArray* scriptKeys = @[@"messagingEnabled", @"injectedJavaScript", @"injectedJavaScriptBeforeContentLoaded", @"injectedJavaScriptForMainFrameOnly", @"injectedJavaScriptBeforeContentLoadedForMainFrameOnly"];
  BOOL scriptsChanged = !old;
  for (NSString* key in scriptKeys) if (![old[key] isEqual:props[key]] && (old[key] || props[key])) scriptsChanged = YES;
  if (scriptsChanged) {
    WKUserContentController* content = _web.configuration.userContentController;
    [content removeAllUserScripts];
    [content removeScriptMessageHandlerForName:@"ReactNativeWebView"];
    [content removeScriptMessageHandlerForName:@"ReactNativeHistoryShim"];
    [content addScriptMessageHandler:self name:@"ReactNativeHistoryShim"];
    [content addUserScript:[[WKUserScript alloc] initWithSource:
      @"(function(history) { function notify(type) { setTimeout(function() { window.webkit.messageHandlers.ReactNativeHistoryShim.postMessage(type); }, 0); } function wrap(method) { return function() { notify('other'); return method.apply(history, arguments); }; } history.pushState = wrap(history.pushState); history.replaceState = wrap(history.replaceState); window.addEventListener('popstate', function() { notify('backforward'); }); })(window.history);"
      injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]];
    if ([props[@"messagingEnabled"] boolValue]) {
      [content addScriptMessageHandler:self name:@"ReactNativeWebView"];
      [content addUserScript:[[WKUserScript alloc] initWithSource:@"window.ReactNativeWebView = window.ReactNativeWebView || {}; window.ReactNativeWebView.postMessage = function(data) { window.webkit.messageHandlers.ReactNativeWebView.postMessage(String(data)); };"
        injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]];
    }
    for (NSString* key in @[@"injectedJavaScriptBeforeContentLoaded", @"injectedJavaScript"])
      if ([props[key] length]) [content addUserScript:[[WKUserScript alloc] initWithSource:props[key]
        injectionTime:[key isEqualToString:@"injectedJavaScript"] ? WKUserScriptInjectionTimeAtDocumentEnd : WKUserScriptInjectionTimeAtDocumentStart
        forMainFrameOnly:props[[key stringByAppendingString:@"ForMainFrameOnly"]] == nil || [props[[key stringByAppendingString:@"ForMainFrameOnly"]] boolValue]]];
  }
  NSDictionary* source = props[@"newSource"] ?: props[@"source"];
  if ([_source isEqual:source] || (!_source && !source)) return;
  [self loadSource:source];
}

- (WKNavigation*)loadSource:(NSDictionary*)source {
  _source = [source copy];
  _pendingLocalSourceURL = nil;
  if (source[@"html"]) return [_web loadHTMLString:source[@"html"] baseURL:[NSURL URLWithString:source[@"baseUrl"] ?: @"about:blank"]];
  if (source[@"uri"]) {
    NSURL* url = [NSURL URLWithString:source[@"uri"]];
    if (!url) [NSException raise:NSInvalidArgumentException format:@"invalid WebView source URL"];
    if (url.isFileURL || [url.scheme.lowercaseString isEqualToString:@"data"])
      _pendingLocalSourceURL = url;
    NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url];
    request.HTTPMethod = source[@"method"] ?: @"GET";
    for (NSDictionary* header in source[@"headers"]) [request setValue:header[@"value"] forHTTPHeaderField:header[@"name"]];
    if (source[@"body"]) request.HTTPBody = [source[@"body"] dataUsingEncoding:NSUTF8StringEncoding];
    if (url.isFileURL) return [_web loadFileURL:url allowingReadAccessToURL:url.URLByDeletingLastPathComponent];
    return [_web loadRequest:request];
  }
  return [_web loadHTMLString:@"" baseURL:nil];
}

- (void)command:(NSString*)command arguments:(NSArray*)arguments {
  if ([command isEqualToString:@"goBack"]) [_web goBack];
  else if ([command isEqualToString:@"goForward"]) [_web goForward];
  else if ([command isEqualToString:@"reload"]) [_web reload];
  else if ([command isEqualToString:@"stopLoading"]) {
    _pendingLocalSourceURL = nil;
    [_web stopLoading];
  }
  else if ([command isEqualToString:@"requestFocus"]) {
#if TARGET_OS_OSX
    [_web.window makeFirstResponder:_web];
#else
    [_web becomeFirstResponder];
#endif
  }
  else if ([command isEqualToString:@"injectJavaScript"]) {
    if (arguments.count > 0 && [arguments[0] isKindOfClass:NSString.class]) {
      [_web evaluateJavaScript:arguments[0] completionHandler:nil];
    }
  } else if ([command isEqualToString:@"postMessage"]) {
    if (arguments.count > 0 && arguments[0] && [NSJSONSerialization isValidJSONObject:@{@"data": arguments[0]}]) {
      NSData* encoded = [NSJSONSerialization dataWithJSONObject:@{@"data": arguments[0]} options:0 error:nil];
      if (encoded) {
        NSString* data = [[NSString alloc] initWithData:encoded encoding:NSUTF8StringEncoding];
        [_web evaluateJavaScript:[NSString stringWithFormat:@"window.dispatchEvent(new MessageEvent('message', %@));", data] completionHandler:nil];
      }
    }
  } else [NSException raise:NSInvalidArgumentException format:@"unsupported WebView command %@", command];
}

- (void)webView:(WKWebView*)web decidePolicyForNavigationAction:(WKNavigationAction*)action decisionHandler:(void (^)(WKNavigationActionPolicy))reply {
  NSURL* requestURL = action.request.URL;
  NSString* url = requestURL.absoluteString ?: @"";
  const BOOL top = [requestURL isEqual:action.request.mainDocumentURL];
  if ([_props[@"onOpenExternalLink"] boolValue]) {
    const BOOL local = requestURL.isFileURL || [requestURL.scheme.lowercaseString isEqualToString:@"data"];
    BOOL configuredSource = NO;
    if (local && action.targetFrame.mainFrame) {
      if (action.navigationType == WKNavigationTypeOther && [requestURL isEqual:_pendingLocalSourceURL]) {
        configuredSource = YES;
        _pendingLocalSourceURL = nil;
      } else if (action.navigationType == WKNavigationTypeReload && [requestURL isEqual:web.URL]) {
        NSString* sourceURI = _source[@"uri"];
        configuredSource = sourceURI && [requestURL isEqual:[NSURL URLWithString:sourceURI]];
      }
    }
    NSString* scheme = requestURL.scheme.lowercaseString;
    BOOL allowed = configuredSource || [scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"] ||
      [url isEqualToString:@"about:blank"] || [url hasPrefix:@"about:blank#"] || [url hasPrefix:@"about:blank?"];
    if (allowed && (top || configuredSource)) [self send:@"onLoadingStart" extra:@{@"url": url}];
    reply(allowed ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
    if (!allowed) [self send:@"onOpenExternalLink" extra:@{@"url": url}];
    return;
  }
  if (![_props[@"onShouldStartLoadWithRequest"] boolValue]) {
    [self send:@"onLoadingStart" extra:@{@"url": url}];
    reply(WKNavigationActionPolicyAllow);
    return;
  }
  const NSInteger identifier = ++nextPolicy;
  [_policies addObject:@(identifier)];
  NSArray* kinds = @[@"click", @"formsubmit", @"backforward", @"reload", @"formresubmit"];
  NSString* kind = action.navigationType >= 0 && action.navigationType < kinds.count ? kinds[action.navigationType] : @"other";
  __weak PeachWebView* weakSelf = self;
  policies[@(identifier)] = ^(WKNavigationActionPolicy policy) {
    PeachWebView* owner = weakSelf;
    if (owner) [owner->_policies removeObject:@(identifier)];
    dispatch_async(dispatch_get_main_queue(), ^{
      if (policy == WKNavigationActionPolicyAllow && top)
        [owner send:@"onLoadingStart" extra:@{@"url": url, @"navigationType": kind}];
      reply(policy);
    });
  };
  [self send:@"onShouldStartLoadWithRequest" extra:@{@"url": url, @"lockIdentifier": @(identifier),
    @"navigationType": kind, @"isTopFrame": @(top), @"hasTargetFrame": @(action.targetFrame != nil), @"mainDocumentURL": action.request.mainDocumentURL.absoluteString ?: @""}];
}

- (void)webView:(WKWebView*)web didFinishNavigation:(WKNavigation*)navigation { [self send:@"onLoadingFinish" extra:@{}]; }
- (void)webView:(WKWebView*)web didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error {
  if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorCancelled) return;
  if ([error.domain isEqualToString:@"WebKitErrorDomain"] && (error.code == 101 || error.code == 102)) return;
  [self send:@"onLoadingError" extra:@{@"domain": error.domain, @"code": @(error.code), @"description": error.localizedDescription,
    @"didFailProvisionalNavigation": @YES, @"url": error.userInfo[NSURLErrorFailingURLStringErrorKey] ?: _web.URL.absoluteString ?: @""}];
}
- (void)webView:(WKWebView*)web decidePolicyForNavigationResponse:(WKNavigationResponse*)response decisionHandler:(void (^)(WKNavigationResponsePolicy))reply {
  if ([response.response isKindOfClass:NSHTTPURLResponse.class]) {
    NSHTTPURLResponse* http = static_cast<NSHTTPURLResponse*>(response.response);
    if (response.forMainFrame && http.statusCode >= 400) [self send:@"onHttpError" extra:@{@"url": http.URL.absoluteString ?: @"", @"statusCode": @(http.statusCode)}];
  }
  reply(WKNavigationResponsePolicyAllow);
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)web { [self send:@"onContentProcessDidTerminate" extra:@{}]; }
- (void)userContentController:(WKUserContentController*)content didReceiveScriptMessage:(WKScriptMessage*)message {
#if TARGET_OS_OSX
  if ([message.name isEqualToString:@"oneFrameLoad"]) {
    if (!_closed && self.emit && message.frameInfo.mainFrame) self.emit(@"load", @{});
    return;
  }
#endif
  if ([message.name isEqualToString:@"ReactNativeHistoryShim"])
    [self send:@"onLoadingFinish" extra:@{@"navigationType": message.body}];
  else [self send:@"onMessage" extra:@{@"data": [message.body description], @"url": message.frameInfo.request.URL.absoluteString ?: @""}];
}
- (void)observeValueForKeyPath:(NSString*)key ofObject:(id)object change:(NSDictionary*)change context:(void*)context {
  if ([key isEqualToString:@"estimatedProgress"]) [self send:@"onLoadingProgress" extra:@{@"progress": @(_web.estimatedProgress)}];
  else [super observeValueForKeyPath:key ofObject:object change:change context:context];
}
#if !TARGET_OS_OSX
- (void)scrollViewDidScroll:(UIScrollView*)scroll {
  const UIEdgeInsets inset = scroll.contentInset;
  [self send:@"onScroll" extra:@{@"contentOffset": @{@"x": @(scroll.contentOffset.x), @"y": @(scroll.contentOffset.y)},
    @"contentInset": @{@"top": @(inset.top), @"left": @(inset.left), @"bottom": @(inset.bottom), @"right": @(inset.right)},
    @"contentSize": @{@"width": @(scroll.contentSize.width), @"height": @(scroll.contentSize.height)},
    @"layoutMeasurement": @{@"width": @(scroll.bounds.size.width), @"height": @(scroll.bounds.size.height)}, @"zoomScale": @(scroll.zoomScale)}];
}
#endif
- (WKWebView*)webView:(WKWebView*)web createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration forNavigationAction:(WKNavigationAction*)action windowFeatures:(WKWindowFeatures*)features {
  if (!action.targetFrame.mainFrame) [_web loadRequest:action.request];
  return nil;
}
- (void)close {
  if (_closed) return;
  _closed = YES;
  [_web stopLoading];
  [_web removeObserver:self forKeyPath:@"estimatedProgress"];
  [_web.configuration.userContentController removeScriptMessageHandlerForName:@"ReactNativeWebView"];
  [_web.configuration.userContentController removeScriptMessageHandlerForName:@"ReactNativeHistoryShim"];
#if TARGET_OS_OSX
  if (_iframeHTML)
    [_web.configuration.userContentController removeScriptMessageHandlerForName:@"oneFrameLoad" contentWorld:iframeWorld()];
#endif
  _web.navigationDelegate = nil; _web.UIDelegate = nil;
#if !TARGET_OS_OSX
  _web.scrollView.delegate = nil;
#endif
  for (NSNumber* identifier in _policies.allObjects) [PeachWebView policy:identifier.integerValue allowed:NO];
  [_policies removeAllObjects];
  self.emit = nil;
}
- (void)dealloc { [self close]; }
@end
