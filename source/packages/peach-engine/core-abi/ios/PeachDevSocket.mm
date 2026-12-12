#import "PeachDevSocket.h"

@implementation PeachDevSocket {
  NSURLSession* _session;
  NSURLSessionWebSocketTask* _task;
  void (^_event)(NSDictionary* event);
  BOOL _closed;
  BOOL _failurePending;
}
- (instancetype)initWithURL:(NSURL*)url protocols:(NSArray<NSString*>*)protocols
                      event:(void (^)(NSDictionary* event))event {
  if ((self = [super init])) {
    _event = [event copy];
    _session = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration
                                           delegate:self delegateQueue:NSOperationQueue.mainQueue];
    _task = [_session webSocketTaskWithURL:url protocols:protocols];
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
      if (message.type != NSURLSessionWebSocketMessageTypeString) {
        [owner close:1003 reason:@"the native development connection accepts text messages"];
        return;
      }
      owner->_event(@{@"type": @"message", @"data": message.string});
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
- (void)send:(NSString*)message {
  if (_closed || _failurePending) return;
  __weak PeachDevSocket* weakSelf = self;
  [_task sendMessage:[[NSURLSessionWebSocketMessage alloc] initWithString:message]
    completionHandler:^(NSError* error) {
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
- (void)URLSession:(NSURLSession*)session webSocketTask:(NSURLSessionWebSocketTask*)task
  didOpenWithProtocol:(NSString*)protocol {
  if (!_closed) _event(@{@"type": @"open", @"protocol": protocol ?: @""});
}
- (void)URLSession:(NSURLSession*)session webSocketTask:(NSURLSessionWebSocketTask*)task
  didCloseWithCode:(NSURLSessionWebSocketCloseCode)code reason:(NSData*)reason {
  [self close:code reason:[[NSString alloc] initWithData:reason encoding:NSUTF8StringEncoding] ?: @""];
}
@end
