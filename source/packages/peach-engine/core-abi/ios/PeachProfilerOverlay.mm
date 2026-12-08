#import "PeachProfilerOverlay.h"
#import "PeachProfiler.h"

#import <UIKit/UIKit.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

constexpr CGFloat kPillWidth = 228.0;
constexpr CGFloat kPillHeight = 32.0;
constexpr CGFloat kCardWidth = 292.0;
constexpr CGFloat kCardHeight = 326.0;
constexpr CGFloat kEdgeMargin = 10.0;

UIWindowScene* activeWindowScene() {
  for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
    if (![scene isKindOfClass:UIWindowScene.class]) continue;
    UIWindowScene* ws = static_cast<UIWindowScene*>(scene);
    if (ws.activationState == UISceneActivationStateForegroundActive ||
        ws.activationState == UISceneActivationStateForegroundInactive) {
      return ws;
    }
  }
  return nil;
}

double displayMaxFpsForView(UIView* view) {
  UIScreen* screen = view.window.screen ?: UIScreen.mainScreen;
  const NSInteger maxFps = screen ? screen.maximumFramesPerSecond : 60;
  return double(std::max<NSInteger>(60, maxFps));
}

UIColor* fpsColorFor(double fps, NSUInteger dropped, double maxFps) {
  if (dropped >= 3 || fps < maxFps * 0.60) return UIColor.systemRedColor;
  if (dropped >= 1 || fps < maxFps * 0.90) return UIColor.systemOrangeColor;
  return UIColor.systemGreenColor;
}

} // namespace

@interface PeachProfilerSparklineView : UIView
@property (nonatomic, copy) NSArray<NSNumber*>* frameMs;
@property (nonatomic) double budgetMs;
@end

@implementation PeachProfilerSparklineView

- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    self.backgroundColor = UIColor.clearColor;
    self.opaque = NO;
    _budgetMs = 16.67;
  }
  return self;
}

- (void)setFrameMs:(NSArray<NSNumber*>*)frameMs {
  _frameMs = [frameMs copy];
  [self setNeedsDisplay];
}

- (void)drawRect:(CGRect)rect {
  const double t0 = CACurrentMediaTime();
  CGContextRef ctx = UIGraphicsGetCurrentContext();
  if (!ctx) return;
  const CGFloat w = rect.size.width;
  const CGFloat h = rect.size.height;
  const double budget = _budgetMs > 1.0 ? _budgetMs : 16.67;
  const CGFloat maxMs = CGFloat(std::max(34.0, budget * 2.4));

  // Display frame budget guide line (16.7ms at 60 Hz, 8.3ms at 120 Hz)
  const CGFloat budgetY = h - CGFloat(budget / maxMs) * h;
  CGContextSetStrokeColorWithColor(ctx, [UIColor.separatorColor colorWithAlphaComponent:0.5].CGColor);
  CGContextSetLineWidth(ctx, 0.5);
  CGFloat dash[] = {2.0, 2.0};
  CGContextSetLineDash(ctx, 0, dash, 2);
  CGContextMoveToPoint(ctx, 0, budgetY);
  CGContextAddLineToPoint(ctx, w, budgetY);
  CGContextStrokePath(ctx);
  CGContextSetLineDash(ctx, 0, nullptr, 0);

  const NSUInteger slots = 32;
  const CGFloat gap = 1.5;
  const CGFloat barW = std::max<CGFloat>(1.5, (w - gap * (slots - 1)) / CGFloat(slots));
  const NSUInteger count = _frameMs.count;
  const NSUInteger startSlot = count < slots ? (slots - count) : 0;

  for (NSUInteger i = 0; i < std::min<NSUInteger>(count, slots); ++i) {
    const double ms = _frameMs[count > slots ? (count - slots + i) : i].doubleValue;
    const CGFloat clamped = CGFloat(std::clamp(ms, 2.0, double(maxMs)));
    const CGFloat barH = std::max<CGFloat>(2.0, (clamped / maxMs) * (h - 2.0));
    const CGFloat x = CGFloat(startSlot + i) * (barW + gap);
    const CGRect barRect = CGRectMake(x, h - barH, barW, barH);
    UIColor* color = ms > budget * 2.0 ? UIColor.systemRedColor
      : (ms > budget * 1.15 ? UIColor.systemOrangeColor : UIColor.systemGreenColor);
    CGContextSetFillColorWithColor(ctx, [color colorWithAlphaComponent:0.88].CGColor);
    UIBezierPath* path = [UIBezierPath bezierPathWithRoundedRect:barRect cornerRadius:1.0];
    [path fill];
  }
  PeachProfilerRecordOverlaySelfTime(CACurrentMediaTime() - t0);
}

@end

@interface PeachProfilerSplitBarView : UIView
@property (nonatomic) CGFloat jsRatio;
@property (nonatomic) CGFloat nativeRatio;
@end

@implementation PeachProfilerSplitBarView {
  UIView* _jsBar;
  UIView* _nativeBar;
}

- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    self.backgroundColor = [UIColor.tertiarySystemFillColor colorWithAlphaComponent:0.9];
    self.clipsToBounds = YES;
    _jsBar = [[UIView alloc] initWithFrame:CGRectZero];
    _jsBar.backgroundColor = UIColor.systemBlueColor;
    _nativeBar = [[UIView alloc] initWithFrame:CGRectZero];
    _nativeBar.backgroundColor = UIColor.systemPurpleColor;
    [self addSubview:_jsBar];
    [self addSubview:_nativeBar];
  }
  return self;
}

- (void)layoutSubviews {
  [super layoutSubviews];
  self.layer.cornerRadius = self.bounds.size.height * 0.5;
  const CGFloat w = self.bounds.size.width;
  const CGFloat h = self.bounds.size.height;
  const CGFloat jsW = w * std::clamp<CGFloat>(_jsRatio, 0.0, 1.0);
  const CGFloat natW = w * std::clamp<CGFloat>(_nativeRatio, 0.0, 1.0 - std::clamp<CGFloat>(_jsRatio, 0.0, 1.0));
  _jsBar.frame = CGRectMake(0, 0, jsW, h);
  _nativeBar.frame = CGRectMake(jsW, 0, natW, h);
}

- (void)setJsRatio:(CGFloat)jsRatio {
  _jsRatio = jsRatio;
  [self setNeedsLayout];
}

- (void)setNativeRatio:(CGFloat)nativeRatio {
  _nativeRatio = nativeRatio;
  [self setNeedsLayout];
}

@end

@interface PeachProfilerOverlayHUD : UIView
@property (nonatomic, copy) NSString* corner;
@property (nonatomic) BOOL expanded;
- (void)updateWithSnapshot:(NSDictionary*)snapshot;
- (void)placeInWindow:(UIWindow*)window animated:(BOOL)animated;
@end

@implementation PeachProfilerOverlayHUD {
  UIVisualEffectView* _backdrop;
  UIView* _compactBox;
  UIView* _compactDot;
  UILabel* _compactSummaryLabel;

  UIView* _expandedBox;
  UIView* _expDot;
  UILabel* _expFpsLabel;
  UILabel* _expDropLabel;
  UIButton* _recordButton;
  UIButton* _closeButton;
  PeachProfilerSparklineView* _sparkline;
  UILabel* _busyTitleLabel;
  UILabel* _splitDetailLabel;
  PeachProfilerSplitBarView* _expBar;
  NSArray<UILabel*>* _phaseLabels;
  UILabel* _idleLabel;
  UILabel* _interactionLabel;
  UILabel* _costTitleLabel;
  UILabel* _costValueLabel;
  UILabel* _spanTitleLabel;
  UILabel* _spanValueLabel;

  NSString* _savedNotice;
  double _savedNoticeUntil;
  BOOL _hasCustomOrigin;
  CGPoint _panStartCenter;
}

- (instancetype)init {
  if ((self = [super initWithFrame:CGRectMake(0, 0, kPillWidth, kPillHeight)])) {
    _corner = @"top-right";
    self.layer.zPosition = 10000;
    self.layer.shadowColor = UIColor.blackColor.CGColor;
    self.layer.shadowOpacity = 0.16f;
    self.layer.shadowRadius = 12.0;
    self.layer.shadowOffset = CGSizeMake(0, 4);

    UIBlurEffect* blur = [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemChromeMaterial];
    _backdrop = [[UIVisualEffectView alloc] initWithEffect:blur];
    _backdrop.frame = self.bounds;
    _backdrop.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _backdrop.clipsToBounds = YES;
    _backdrop.layer.cornerCurve = kCACornerCurveContinuous;
    _backdrop.layer.cornerRadius = kPillHeight * 0.5;
    _backdrop.layer.borderWidth = 0.5;
    _backdrop.layer.borderColor = [UIColor.separatorColor colorWithAlphaComponent:0.55].CGColor;
    [self addSubview:_backdrop];

    [self buildCompactView];
    [self buildExpandedView];
    _expandedBox.hidden = YES;

    UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(handleTap:)];
    [self addGestureRecognizer:tap];
    UIPanGestureRecognizer* pan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(handlePan:)];
    [self addGestureRecognizer:pan];
  }
  return self;
}

- (void)traitCollectionDidChange:(UITraitCollection*)previousTraitCollection {
  [super traitCollectionDidChange:previousTraitCollection];
  _backdrop.layer.borderColor = [UIColor.separatorColor colorWithAlphaComponent:0.55].CGColor;
}

- (void)buildCompactView {
  _compactBox = [[UIView alloc] initWithFrame:CGRectMake(0, 0, kPillWidth, kPillHeight)];
  [_backdrop.contentView addSubview:_compactBox];

  _compactDot = [[UIView alloc] initWithFrame:CGRectMake(11, 12, 8, 8)];
  _compactDot.layer.cornerRadius = 4;
  _compactDot.backgroundColor = UIColor.systemGreenColor;
  [_compactBox addSubview:_compactDot];

  _compactSummaryLabel = [[UILabel alloc] initWithFrame:CGRectMake(24, 0, kPillWidth - 34, kPillHeight)];
  _compactSummaryLabel.lineBreakMode = NSLineBreakByClipping;
  [_compactBox addSubview:_compactSummaryLabel];
}

- (void)buildExpandedView {
  _expandedBox = [[UIView alloc] initWithFrame:CGRectMake(0, 0, kCardWidth, kCardHeight)];
  [_backdrop.contentView addSubview:_expandedBox];

  _expDot = [[UIView alloc] initWithFrame:CGRectMake(12, 16, 8, 8)];
  _expDot.layer.cornerRadius = 4;
  _expDot.backgroundColor = UIColor.systemGreenColor;
  [_expandedBox addSubview:_expDot];

  _expFpsLabel = [[UILabel alloc] initWithFrame:CGRectMake(25, 10, 66, 20)];
  _expFpsLabel.font = [UIFont monospacedDigitSystemFontOfSize:14.5 weight:UIFontWeightBold];
  _expFpsLabel.textColor = UIColor.labelColor;
  _expFpsLabel.text = @"60 FPS";
  [_expandedBox addSubview:_expFpsLabel];

  _expDropLabel = [[UILabel alloc] initWithFrame:CGRectMake(92, 12, 68, 16)];
  _expDropLabel.font = [UIFont monospacedDigitSystemFontOfSize:11 weight:UIFontWeightMedium];
  _expDropLabel.textColor = UIColor.secondaryLabelColor;
  _expDropLabel.text = @"0 dropped";
  [_expandedBox addSubview:_expDropLabel];

  _recordButton = [UIButton buttonWithType:UIButtonTypeSystem];
  _recordButton.frame = CGRectMake(kCardWidth - 94, 9, 58, 22);
  _recordButton.titleLabel.font = [UIFont systemFontOfSize:11 weight:UIFontWeightSemibold];
  [_recordButton setTitle:@"Record" forState:UIControlStateNormal];
  [_recordButton setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
  _recordButton.backgroundColor = UIColor.systemRedColor;
  _recordButton.layer.cornerRadius = 11;
  [_recordButton addTarget:self action:@selector(handleRecordTap) forControlEvents:UIControlEventTouchUpInside];
  [_expandedBox addSubview:_recordButton];

  _closeButton = [UIButton buttonWithType:UIButtonTypeSystem];
  _closeButton.frame = CGRectMake(kCardWidth - 31, 9, 22, 22);
  _closeButton.titleLabel.font = [UIFont systemFontOfSize:13 weight:UIFontWeightSemibold];
  [_closeButton setTitle:@"×" forState:UIControlStateNormal];
  [_closeButton setTitleColor:UIColor.secondaryLabelColor forState:UIControlStateNormal];
  _closeButton.backgroundColor = [UIColor.tertiarySystemFillColor colorWithAlphaComponent:0.85];
  _closeButton.layer.cornerRadius = 11;
  [_closeButton addTarget:self action:@selector(handleCloseTap) forControlEvents:UIControlEventTouchUpInside];
  [_expandedBox addSubview:_closeButton];

  UIView* sparkBg = [[UIView alloc] initWithFrame:CGRectMake(12, 38, kCardWidth - 24, 34)];
  sparkBg.backgroundColor = [UIColor.tertiarySystemFillColor colorWithAlphaComponent:0.26];
  sparkBg.layer.cornerRadius = 8;
  sparkBg.clipsToBounds = YES;
  [_expandedBox addSubview:sparkBg];

  _sparkline = [[PeachProfilerSparklineView alloc] initWithFrame:CGRectMake(5, 4, sparkBg.bounds.size.width - 10, 26)];
  [sparkBg addSubview:_sparkline];

  _busyTitleLabel = [[UILabel alloc] initWithFrame:CGRectMake(12, 79, 82, 16)];
  _busyTitleLabel.font = [UIFont monospacedDigitSystemFontOfSize:11 weight:UIFontWeightSemibold];
  _busyTitleLabel.textColor = UIColor.labelColor;
  _busyTitleLabel.text = @"Busy 0%";
  [_expandedBox addSubview:_busyTitleLabel];

  _splitDetailLabel = [[UILabel alloc] initWithFrame:CGRectMake(92, 79, kCardWidth - 104, 16)];
  _splitDetailLabel.font = [UIFont monospacedDigitSystemFontOfSize:10.5 weight:UIFontWeightMedium];
  _splitDetailLabel.textColor = UIColor.secondaryLabelColor;
  _splitDetailLabel.textAlignment = NSTextAlignmentRight;
  _splitDetailLabel.text = @"JS 0 · Native 0 ms/s";
  [_expandedBox addSubview:_splitDetailLabel];

  _expBar = [[PeachProfilerSplitBarView alloc] initWithFrame:CGRectMake(12, 99, kCardWidth - 24, 7)];
  [_expandedBox addSubview:_expBar];

  UILabel* legend = [[UILabel alloc] initWithFrame:CGRectMake(12, 109, kCardWidth - 24, 13)];
  NSMutableAttributedString* legStr = [[NSMutableAttributedString alloc] init];
  UIFont* legFont = [UIFont systemFontOfSize:9.5 weight:UIFontWeightMedium];
  [legStr appendAttributedString:[[NSAttributedString alloc] initWithString:@"● " attributes:@{NSFontAttributeName: legFont, NSForegroundColorAttributeName: UIColor.systemBlueColor}]];
  [legStr appendAttributedString:[[NSAttributedString alloc] initWithString:@"JS   " attributes:@{NSFontAttributeName: legFont, NSForegroundColorAttributeName: UIColor.secondaryLabelColor}]];
  [legStr appendAttributedString:[[NSAttributedString alloc] initWithString:@"● " attributes:@{NSFontAttributeName: legFont, NSForegroundColorAttributeName: UIColor.systemPurpleColor}]];
  [legStr appendAttributedString:[[NSAttributedString alloc] initWithString:@"Native" attributes:@{NSFontAttributeName: legFont, NSForegroundColorAttributeName: UIColor.secondaryLabelColor}]];
  legend.attributedText = legStr;
  [_expandedBox addSubview:legend];

  UIView* div1 = [[UIView alloc] initWithFrame:CGRectMake(12, 128, kCardWidth - 24, 0.5)];
  div1.backgroundColor = [UIColor.separatorColor colorWithAlphaComponent:0.5];
  [_expandedBox addSubview:div1];

  NSMutableArray<UILabel*>* phases = [NSMutableArray arrayWithCapacity:4];
  const CGFloat colW = (kCardWidth - 32) * 0.5;
  for (NSUInteger i = 0; i < 4; ++i) {
    const CGFloat x = 12 + (i % 2) * (colW + 8);
    const CGFloat y = 135 + (i / 2) * 19;
    UILabel* lbl = [[UILabel alloc] initWithFrame:CGRectMake(x, y, colW, 16)];
    lbl.font = [UIFont monospacedDigitSystemFontOfSize:10.5 weight:UIFontWeightRegular];
    lbl.textColor = UIColor.secondaryLabelColor;
    lbl.lineBreakMode = NSLineBreakByTruncatingTail;
    [_expandedBox addSubview:lbl];
    [phases addObject:lbl];
  }
  _phaseLabels = [phases copy];

  UIView* div2 = [[UIView alloc] initWithFrame:CGRectMake(12, 179, kCardWidth - 24, 0.5)];
  div2.backgroundColor = [UIColor.separatorColor colorWithAlphaComponent:0.5];
  [_expandedBox addSubview:div2];

  const auto budgetRow = [&](CGFloat y) {
    UILabel* lbl = [[UILabel alloc] initWithFrame:CGRectMake(12, y, kCardWidth - 24, 16)];
    lbl.font = [UIFont monospacedDigitSystemFontOfSize:10.5 weight:UIFontWeightRegular];
    lbl.textColor = UIColor.secondaryLabelColor;
    lbl.lineBreakMode = NSLineBreakByTruncatingTail;
    [_expandedBox addSubview:lbl];
    return lbl;
  };
  _idleLabel = budgetRow(185);
  _interactionLabel = budgetRow(203);

  UIView* div3 = [[UIView alloc] initWithFrame:CGRectMake(12, 225, kCardWidth - 24, 0.5)];
  div3.backgroundColor = [UIColor.separatorColor colorWithAlphaComponent:0.5];
  [_expandedBox addSubview:div3];

  _costTitleLabel = [[UILabel alloc] initWithFrame:CGRectMake(12, 232, kCardWidth - 24, 14)];
  _costTitleLabel.font = [UIFont systemFontOfSize:10.5 weight:UIFontWeightMedium];
  _costTitleLabel.textColor = UIColor.secondaryLabelColor;
  _costTitleLabel.text = @"Top cost";
  [_expandedBox addSubview:_costTitleLabel];

  _costValueLabel = [[UILabel alloc] initWithFrame:CGRectMake(12, 248, kCardWidth - 24, 28)];
  _costValueLabel.font = [UIFont monospacedSystemFontOfSize:11 weight:UIFontWeightMedium];
  _costValueLabel.textColor = UIColor.labelColor;
  _costValueLabel.numberOfLines = 2;
  _costValueLabel.lineBreakMode = NSLineBreakByTruncatingTail;
  _costValueLabel.text = @"idle";
  [_expandedBox addSubview:_costValueLabel];

  _spanTitleLabel = [[UILabel alloc] initWithFrame:CGRectMake(12, 282, kCardWidth - 24, 14)];
  _spanTitleLabel.font = _costTitleLabel.font;
  _spanTitleLabel.textColor = UIColor.secondaryLabelColor;
  _spanTitleLabel.text = @"Last interaction";
  [_expandedBox addSubview:_spanTitleLabel];

  _spanValueLabel = [[UILabel alloc] initWithFrame:CGRectMake(12, 298, kCardWidth - 24, 18)];
  _spanValueLabel.font = _costValueLabel.font;
  _spanValueLabel.textColor = UIColor.labelColor;
  _spanValueLabel.lineBreakMode = NSLineBreakByTruncatingTail;
  _spanValueLabel.adjustsFontSizeToFitWidth = YES;
  _spanValueLabel.minimumScaleFactor = 0.8;
  _spanValueLabel.text = @"none";
  [_expandedBox addSubview:_spanValueLabel];
}

- (void)handleTap:(UITapGestureRecognizer*)gr {
  if (_expanded) {
    CGPoint pt = [gr locationInView:self];
    if (CGRectContainsPoint(CGRectInset(_recordButton.frame, -6, -6), pt) ||
        CGRectContainsPoint(CGRectInset(_closeButton.frame, -6, -6), pt)) {
      return;
    }
  }
  [self setExpanded:!_expanded animated:YES];
}

- (void)handleRecordTap {
  if (PeachProfilerIsRecordingCapture()) {
    NSDictionary* report = PeachProfilerStop(nil);
    NSDictionary* files = [report[@"files"] isKindOfClass:NSDictionary.class] ? report[@"files"] : nil;
    NSString* summaryPath = [files[@"summary"] isKindOfClass:NSString.class] ? files[@"summary"] : nil;
    if (summaryPath.length) {
      NSString* folder = summaryPath.stringByDeletingLastPathComponent.lastPathComponent;
      NSString* name = summaryPath.lastPathComponent;
      _savedNotice = [NSString stringWithFormat:@"%@/%@", folder, name];
      _savedNoticeUntil = CACurrentMediaTime() + 6.0;
      NSLog(@"[OneProfiler] Saved capture to %@", summaryPath);
    }
  } else {
    _savedNotice = nil;
    _savedNoticeUntil = 0;
    PeachProfilerStart(@{@"sampleJs": @YES, @"react": @YES});
  }
  [self updateWithSnapshot:PeachProfilerSnapshot()];
}

- (void)handleCloseTap {
  PeachProfilerSetOverlayVisible(NO, nil);
}

- (void)handlePan:(UIPanGestureRecognizer*)gr {
  UIView* sup = self.superview;
  if (!sup) return;
  if (gr.state == UIGestureRecognizerStateBegan) {
    _panStartCenter = self.center;
    _hasCustomOrigin = YES;
  } else if (gr.state == UIGestureRecognizerStateChanged) {
    CGPoint t = [gr translationInView:sup];
    UIEdgeInsets safe = sup.safeAreaInsets;
    const CGFloat halfW = self.bounds.size.width * 0.5;
    const CGFloat halfH = self.bounds.size.height * 0.5;
    const CGFloat minX = safe.left + kEdgeMargin + halfW;
    const CGFloat maxX = sup.bounds.size.width - safe.right - kEdgeMargin - halfW;
    const CGFloat minY = safe.top + kEdgeMargin + halfH;
    const CGFloat maxY = sup.bounds.size.height - safe.bottom - kEdgeMargin - halfH;
    self.center = CGPointMake(
      std::clamp(_panStartCenter.x + t.x, minX, std::max(minX, maxX)),
      std::clamp(_panStartCenter.y + t.y, minY, std::max(minY, maxY))
    );
  } else if (gr.state == UIGestureRecognizerStateEnded || gr.state == UIGestureRecognizerStateCancelled) {
    UIEdgeInsets safe = sup.safeAreaInsets;
    const CGFloat halfW = self.bounds.size.width * 0.5;
    const CGFloat leftX = safe.left + kEdgeMargin + halfW;
    const CGFloat rightX = sup.bounds.size.width - safe.right - kEdgeMargin - halfW;
    const CGFloat targetX = self.center.x < sup.bounds.size.width * 0.5 ? leftX : std::max(leftX, rightX);
    [UIView animateWithDuration:0.24 delay:0 usingSpringWithDamping:0.84 initialSpringVelocity:0.4 options:0 animations:^{
      self.center = CGPointMake(targetX, self.center.y);
    } completion:nil];
  }
}

- (void)setExpanded:(BOOL)expanded {
  [self setExpanded:expanded animated:NO];
}

- (void)setExpanded:(BOOL)expanded animated:(BOOL)animated {
  _expanded = expanded;
  const CGSize targetSize = expanded ? CGSizeMake(kCardWidth, kCardHeight) : CGSizeMake(kPillWidth, kPillHeight);
  const CGFloat targetRadius = expanded ? 18.0 : kPillHeight * 0.5;
  void (^apply)(void) = ^{
    UIView* sup = self.superview;
    CGRect f = self.frame;
    const BOOL anchorRight = sup ? (CGRectGetMidX(f) >= sup.bounds.size.width * 0.5) : ![self.corner hasSuffix:@"left"];
    const BOOL anchorBottom = sup ? (CGRectGetMidY(f) >= sup.bounds.size.height * 0.65) : [self.corner hasPrefix:@"bottom"];
    CGFloat x = anchorRight ? (CGRectGetMaxX(f) - targetSize.width) : f.origin.x;
    CGFloat y = anchorBottom ? (CGRectGetMaxY(f) - targetSize.height) : f.origin.y;
    if (sup) {
      UIEdgeInsets safe = sup.safeAreaInsets;
      const CGFloat minX = safe.left + kEdgeMargin;
      const CGFloat maxX = std::max(minX, sup.bounds.size.width - safe.right - kEdgeMargin - targetSize.width);
      const CGFloat minY = safe.top + kEdgeMargin;
      const CGFloat maxY = std::max(minY, sup.bounds.size.height - safe.bottom - kEdgeMargin - targetSize.height);
      x = std::clamp(x, minX, maxX);
      y = std::clamp(y, minY, maxY);
    }
    self.frame = CGRectMake(x, y, targetSize.width, targetSize.height);
    self->_backdrop.layer.cornerRadius = targetRadius;
    self->_compactBox.hidden = expanded;
    self->_expandedBox.hidden = !expanded;
  };
  if (animated) {
    [UIView animateWithDuration:0.26 delay:0 usingSpringWithDamping:0.86 initialSpringVelocity:0.3 options:UIViewAnimationOptionBeginFromCurrentState animations:apply completion:nil];
  } else {
    apply();
  }
}

- (void)placeInWindow:(UIWindow*)window animated:(BOOL)animated {
  if (!window) return;
  if (self.superview != window) {
    [self removeFromSuperview];
    [window addSubview:self];
  }
  if (_hasCustomOrigin) return;
  UIEdgeInsets safe = window.safeAreaInsets;
  const CGSize sz = _expanded ? CGSizeMake(kCardWidth, kCardHeight) : CGSizeMake(kPillWidth, kPillHeight);
  const BOOL isLeft = [_corner isEqualToString:@"top-left"] || [_corner isEqualToString:@"bottom-left"];
  const BOOL isBottom = [_corner isEqualToString:@"bottom-left"] || [_corner isEqualToString:@"bottom-right"];
  const CGFloat x = isLeft
    ? (safe.left + kEdgeMargin)
    : (window.bounds.size.width - safe.right - kEdgeMargin - sz.width);
  const CGFloat y = isBottom
    ? (window.bounds.size.height - safe.bottom - kEdgeMargin - sz.height)
    : (safe.top + 6.0);
  CGRect target = CGRectMake(x, y, sz.width, sz.height);
  if (animated) {
    [UIView animateWithDuration:0.22 animations:^{ self.frame = target; }];
  } else {
    self.frame = target;
  }
}

- (void)updateWithSnapshot:(NSDictionary*)snapshot {
  if (![snapshot isKindOfClass:NSDictionary.class]) return;
  const BOOL recording = PeachProfilerIsRecordingCapture();
  const double fps = [snapshot[@"fps"] doubleValue];
  const NSUInteger dropped = [snapshot[@"droppedFrames"] unsignedIntegerValue];
  const double busyPct = [snapshot[@"mainThreadBusyPct"] doubleValue];
  const double jsMs = [snapshot[@"jsMs"] doubleValue];
  const double nativeMs = [snapshot[@"nativeMs"] doubleValue];
  const double totalMs = std::max(1.0, jsMs + nativeMs);
  const double busyFrac = std::clamp(busyPct / 100.0, 0.0, 1.0);
  const CGFloat jsShare = CGFloat(busyFrac * (jsMs / totalMs));
  const CGFloat natShare = CGFloat(busyFrac * (nativeMs / totalMs));
  const double maxFps = displayMaxFpsForView(self);
  UIColor* fpsColor = fpsColorFor(fps, dropped, maxFps);

  UIColor* dotColor = recording ? UIColor.systemRedColor : fpsColor;
  _compactDot.backgroundColor = dotColor;
  _expDot.backgroundColor = dotColor;

  NSString* fpsStr = [NSString stringWithFormat:@"%.0f FPS", fps];
  UIFont* boldFont = [UIFont monospacedDigitSystemFontOfSize:11.5 weight:UIFontWeightSemibold];
  UIFont* medFont = [UIFont monospacedDigitSystemFontOfSize:10.5 weight:UIFontWeightMedium];
  NSMutableAttributedString* pillStr = [[NSMutableAttributedString alloc] init];
  [pillStr appendAttributedString:[[NSAttributedString alloc] initWithString:fpsStr attributes:@{NSFontAttributeName: boldFont, NSForegroundColorAttributeName: fpsColor}]];
  [pillStr appendAttributedString:[[NSAttributedString alloc] initWithString:@" · " attributes:@{NSFontAttributeName: medFont, NSForegroundColorAttributeName: UIColor.tertiaryLabelColor}]];
  UIColor* dropColor = dropped > 0 ? UIColor.systemOrangeColor : UIColor.secondaryLabelColor;
  [pillStr appendAttributedString:[[NSAttributedString alloc] initWithString:[NSString stringWithFormat:@"%lu dropped", (unsigned long)dropped] attributes:@{NSFontAttributeName: medFont, NSForegroundColorAttributeName: dropColor}]];
  [pillStr appendAttributedString:[[NSAttributedString alloc] initWithString:@" · " attributes:@{NSFontAttributeName: medFont, NSForegroundColorAttributeName: UIColor.tertiaryLabelColor}]];
  NSDictionary* budget = [snapshot[@"budget"] isKindOfClass:NSDictionary.class] ? snapshot[@"budget"] : @{};
  NSArray* alarms = [budget[@"alarms"] isKindOfClass:NSArray.class] ? budget[@"alarms"] : @[];
  NSDictionary* alarm = [alarms.firstObject isKindOfClass:NSDictionary.class] ? alarms.firstObject : nil;
  NSString* alarmTitle = alarm ? [NSString stringWithFormat:@"%@%@", alarm[@"title"],
    alarms.count > 1 ? [NSString stringWithFormat:@" +%lu", (unsigned long)(alarms.count - 1)] : @""] : nil;
  if (alarmTitle) {
    [pillStr appendAttributedString:[[NSAttributedString alloc] initWithString:alarmTitle attributes:@{NSFontAttributeName: boldFont, NSForegroundColorAttributeName: UIColor.systemOrangeColor}]];
  } else {
    [pillStr appendAttributedString:[[NSAttributedString alloc] initWithString:[NSString stringWithFormat:@"%.0f%% busy", busyPct] attributes:@{NSFontAttributeName: medFont, NSForegroundColorAttributeName: UIColor.secondaryLabelColor}]];
  }
  _compactSummaryLabel.attributedText = pillStr;

  _expFpsLabel.text = fpsStr;
  _expFpsLabel.textColor = fpsColor;
  _expDropLabel.text = [NSString stringWithFormat:@"%lu dropped", (unsigned long)dropped];
  _expDropLabel.textColor = dropColor;

  [_recordButton setTitle:(recording ? @"Stop" : @"Record") forState:UIControlStateNormal];
  _recordButton.backgroundColor = recording ? UIColor.systemOrangeColor : UIColor.systemRedColor;

  _busyTitleLabel.text = [NSString stringWithFormat:@"Busy %.0f%%", busyPct];
  _splitDetailLabel.text = [NSString stringWithFormat:@"JS %.0f ms/s · Native %.0f ms/s", jsMs, nativeMs];
  _expBar.jsRatio = jsShare;
  _expBar.nativeRatio = natShare;

  _sparkline.budgetMs = 1000.0 / maxFps;
  NSArray* recent = [snapshot[@"recentFrames"] isKindOfClass:NSArray.class] ? snapshot[@"recentFrames"] : nil;
  if (recent) _sparkline.frameMs = recent;

  NSDictionary* phases = [snapshot[@"phases"] isKindOfClass:NSDictionary.class] ? snapshot[@"phases"] : @{};
  struct PhaseItem { NSString* label; double ms; };
  NSArray<NSArray*>* known = @[
    @[@"otherMs", @"Other native"],
    @[@"mountMs", @"Mount"],
    @[@"layoutMs", @"Layout"],
    @[@"jsTaskMs", @"JS Task"],
    @[@"reactCommitMs", @"React"],
    @[@"cssMs", @"CSS"],
    @[@"textMs", @"Text"],
    @[@"markdownMs", @"Markdown"],
    @[@"caCommitMs", @"CA"],
    @[@"tableMs", @"Table"],
    @[@"scrollMs", @"Scroll"],
    @[@"inputMs", @"Input"],
    @[@"drawingMs", @"Drawing"],
  ];
  std::vector<PhaseItem> items;
  for (NSArray* pair in known) {
    const double ms = [phases[pair[0]] doubleValue];
    items.push_back(PhaseItem{pair[1], ms});
  }
  std::sort(items.begin(), items.end(), [](const PhaseItem& a, const PhaseItem& b) { return a.ms > b.ms; });
  for (NSUInteger i = 0; i < _phaseLabels.count; ++i) {
    if (i < items.size()) {
      _phaseLabels[i].text = [NSString stringWithFormat:@"%@ %.1f ms/s", items[i].label, items[i].ms];
    } else {
      _phaseLabels[i].text = @"";
    }
  }

  const auto stateLine = [](NSString* name, id value) {
    NSDictionary* state = [value isKindOfClass:NSDictionary.class] ? value : @{};
    return [NSString stringWithFormat:@"%@ %.0f ms/s · %lu dropped · %.0f commits/s", name,
      [state[@"busyMsPerSec"] doubleValue], (unsigned long)[state[@"droppedFrames"] unsignedIntegerValue],
      [state[@"commitsPerSec"] doubleValue]];
  };
  _idleLabel.text = stateLine(@"Idle", budget[@"idle"]);
  _interactionLabel.text = stateLine(@"Interaction", budget[@"interaction"]);

  _costTitleLabel.textColor = UIColor.secondaryLabelColor;
  if (_savedNotice.length && CACurrentMediaTime() < _savedNoticeUntil) {
    _costTitleLabel.text = @"Saved capture";
    _costValueLabel.text = _savedNotice;
  } else if (alarmTitle) {
    _savedNotice = nil;
    _costTitleLabel.text = alarmTitle;
    _costTitleLabel.textColor = UIColor.systemOrangeColor;
    _costValueLabel.text = [alarm[@"detail"] isKindOfClass:NSString.class] ? alarm[@"detail"] : @"";
  } else {
    _savedNotice = nil;
    _costTitleLabel.text = @"Top cost";
    NSString* offender = [snapshot[@"topOffender"] isKindOfClass:NSString.class] ? snapshot[@"topOffender"] : @"idle";
    _costValueLabel.text = offender.length ? offender : @"idle";
  }
  const CGSize valueSize = [_costValueLabel sizeThatFits:CGSizeMake(kCardWidth - 24, 28)];
  _costValueLabel.frame = CGRectMake(12, 248, kCardWidth - 24, std::min<CGFloat>(28, std::ceil(valueSize.height)));

  NSDictionary* span = [snapshot[@"lastSpan"] isKindOfClass:NSDictionary.class] ? snapshot[@"lastSpan"] : nil;
  _spanValueLabel.text = span
    ? [NSString stringWithFormat:@"%.0f fps · %@ dropped · %.0f ms · %@ %@", [span[@"fps"] doubleValue],
        span[@"droppedFrames"], [span[@"longestFrameMs"] doubleValue], span[@"kind"],
        span[@"target"] ?: span[@"route"]]
    : @"none";
}

@end

// Dedicated pass-through window so the HUD stays interactive above modal sheets and popovers.
@interface PeachProfilerPassThroughWindow : UIWindow
@property (nonatomic, weak) UIView* hudView;
@end

@implementation PeachProfilerPassThroughWindow
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
  if (!_hudView || _hudView.hidden || _hudView.alpha < 0.01) return nil;
  CGPoint local = [self convertPoint:point toView:_hudView];
  if (![_hudView pointInside:local withEvent:event]) return nil;
  return [_hudView hitTest:local withEvent:event];
}
@end

@interface PeachProfilerOverlayController : NSObject
@end

@implementation PeachProfilerOverlayController {
  PeachProfilerPassThroughWindow* _window;
  PeachProfilerOverlayHUD* _hud;
  NSTimer* _timer;
  BOOL _visible;
  NSDictionary* _options;
}

- (void)ensureWindow {
  UIWindowScene* scene = activeWindowScene();
  if (!scene) return;
  if (!_window || _window.windowScene != scene) {
    _window = [[PeachProfilerPassThroughWindow alloc] initWithWindowScene:scene];
    _window.backgroundColor = UIColor.clearColor;
    _window.opaque = NO;
    _window.windowLevel = UIWindowLevelAlert + 50;
    _window.rootViewController = [[UIViewController alloc] init];
    _window.rootViewController.view.backgroundColor = UIColor.clearColor;
    _window.hidden = NO;
  }
}

- (void)applyVisible:(BOOL)visible options:(NSDictionary*)options {
  _visible = visible;
  if (options) _options = options;
  if (!visible) {
    [_timer invalidate];
    _timer = nil;
    [_hud removeFromSuperview];
    _hud = nil;
    _window.hidden = YES;
    _window = nil;
    return;
  }
  [self ensureWindow];
  if (!_hud) _hud = [[PeachProfilerOverlayHUD alloc] init];
  NSString* pos = [_options[@"position"] isKindOfClass:NSString.class] ? _options[@"position"] : nil;
  if (pos.length) _hud.corner = pos;
  if ([_options[@"expanded"] isKindOfClass:NSNumber.class]) {
    _hud.expanded = [_options[@"expanded"] boolValue];
  }
  if (_window) {
    _window.hidden = NO;
    _window.hudView = _hud;
    [_hud placeInWindow:_window animated:NO];
  }
  [_hud updateWithSnapshot:PeachProfilerSnapshot()];
  if (!_timer) {
    _timer = [NSTimer timerWithTimeInterval:0.25 target:self selector:@selector(tick) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
  }
}

- (void)tick {
  if (!_visible || !_hud) return;
  const double t0 = CACurrentMediaTime();
  [self ensureWindow];
  if (_window && _hud.superview != _window) {
    _window.hudView = _hud;
    [_hud placeInWindow:_window animated:NO];
  }
  [_hud updateWithSnapshot:PeachProfilerSnapshot()];
  PeachProfilerRecordOverlaySelfTime(CACurrentMediaTime() - t0);
}

@end

void PeachProfilerInstallOverlay(void) {
  static PeachProfilerOverlayController* controller = nil;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    controller = [[PeachProfilerOverlayController alloc] init];
    PeachProfilerSetOverlayHandler(^(BOOL visible, NSDictionary* options) {
      [controller applyVisible:visible options:options];
    });
  });
}
