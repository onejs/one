#import "PeachDevSocket.h"

@implementation PeachDevSocket {
  NSURLSession* _session;
  NSURLSessionWebSocketTask* _task;
  void (^_event)(NSDictionary* event);
  BOOL _closed;
  BOOL _failurePending;
}
- (instancetype)initWithURL:(NSURL*)url protocols:(NSArray<NSString*>*)protocols
                    headers:(NSDictionary<NSString*, NSString*>*)headers
                      event:(void (^)(NSDictionary* event))event {
  if ((self = [super init])) {
    _event = [event copy];
    _session = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration
                                           delegate:self delegateQueue:NSOperationQueue.mainQueue];
    NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url];
    request.allHTTPHeaderFields = headers;
    if (protocols.count)
      [request setValue:[protocols componentsJoinedByString:@", "] forHTTPHeaderField:@"Sec-WebSocket-Protocol"];
    _task = [_session webSocketTaskWithRequest:request];
    [_task resume];
    [self receive];
  }
  return self;
}
- (void)receive {
  __weak PeachDevSocket* weakSelf = self;
  [_task receiveMessageWithCompletionHandler:^(NSURLSessionWebSocketMessage* message, NSError* error) {
    dispatch_async(dispatch_get_main_queue(), ^{
      PeachDevSocket* owner = weakSelf;
      if (!owner || owner->_closed || owner->_failurePending) return;
      if (error) { [owner failed:error]; return; }
      id data = message.type == NSURLSessionWebSocketMessageTypeData ? (id)message.data : message.string;
      owner->_event(@{@"type": @"message", @"data": data});
      [owner receive];
    });
  }];
}
- (void)failed:(NSError*)error {
  if (_closed || _failurePending) return;
  _failurePending = YES;
  // localization can load bundles when the phone wakes with a disconnected socket.
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    NSString* reason = error.localizedDescription;
    dispatch_async(dispatch_get_main_queue(), ^{
      if (self->_closed) return;
      self->_event(@{@"type": @"error", @"message": reason});
      [self close:1006 reason:reason];
    });
  });
}
- (void)send:(NSURLSessionWebSocketMessage*)message {
  if (_closed || _failurePending) return;
  __weak PeachDevSocket* weakSelf = self;
  [_task sendMessage:message completionHandler:^(NSError* error) {
    if (error) dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf failed:error]; });
  }];
}
- (void)close:(NSInteger)code reason:(NSString*)reason {
  if (_closed) return;
  _closed = YES;
  if (code == 1006) [_task cancel];
  else [_task cancelWithCloseCode:static_cast<NSURLSessionWebSocketCloseCode>(code)
                          reason:[reason dataUsingEncoding:NSUTF8StringEncoding]];
  [_session invalidateAndCancel];
  _event(@{@"type": @"close", @"code": @(code), @"reason": reason});
  _event = nil;
}
// a redirect fails the socket, as in browsers and on our other platforms, so its headers reach no other server
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task
  willPerformHTTPRedirection:(NSHTTPURLResponse*)response newRequest:(NSURLRequest*)request
  completionHandler:(void (^)(NSURLRequest*))completionHandler {
  completionHandler(nil);
}
- (void)URLSession:(NSURLSession*)session webSocketTask:(NSURLSessionWebSocketTask*)task
  didOpenWithProtocol:(NSString*)protocol {
  if (!_closed) _event(@{@"type": @"open", @"protocol": protocol ?: @""});
}
- (void)URLSession:(NSURLSession*)session webSocketTask:(NSURLSessionWebSocketTask*)task
  didCloseWithCode:(NSURLSessionWebSocketCloseCode)code reason:(NSData*)reason {
  [self close:code reason:[[NSString alloc] initWithData:reason encoding:NSUTF8StringEncoding] ?: @""];
}
@end
