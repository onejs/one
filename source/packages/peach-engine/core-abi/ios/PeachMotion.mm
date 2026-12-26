#import "PeachMotion.h"
#import "PeachDiagnostics.h"
#import <UIKit/UIKit.h>
#include "../../native/animation/kernel.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

using namespace peach_kernel_ir;

namespace {
struct Expression {
  int source = -1;
  double scale = 0, offset = 0;
  bool valid = false;
};
}

@implementation PeachMotion {
  CAPropertyAnimation* _animation;
  __weak CALayer* _layer;
  double _start;
  BOOL _mounted;
  BOOL _finished;
  BOOL _diagnosticActive;
  uint64_t _diagnosticGeneration;
  NSString* _key;
}

+ (instancetype)motion:(const peach_kernel*)kernel output:(uint32_t)output {
  return [self motion:kernel property:PEACH_MOTION_TRANSLATE_Y outputs:&output count:1];
}

+ (instancetype)motion:(const peach_kernel*)kernel property:(peach_motion_property)property
                outputs:(const uint32_t*)outputs count:(uint32_t)count {
  NSString* path;
  switch (property) {
    case PEACH_MOTION_TRANSLATE_X: path = @"transform.translation.x"; break;
    case PEACH_MOTION_TRANSLATE_Y: path = @"transform.translation.y"; break;
    case PEACH_MOTION_TRANSLATE_Z: path = @"transform.translation.z"; break;
    case PEACH_MOTION_SCALE_X: path = @"transform.scale.x"; break;
    case PEACH_MOTION_SCALE_Y: path = @"transform.scale.y"; break;
    case PEACH_MOTION_SCALE_Z: path = @"transform.scale.z"; break;
    case PEACH_MOTION_ROTATE_X: path = @"transform.rotation.x"; break;
    case PEACH_MOTION_ROTATE_Y: path = @"transform.rotation.y"; break;
    case PEACH_MOTION_ROTATE_Z: path = @"transform.rotation.z"; break;
    case PEACH_MOTION_OPACITY: path = @"opacity"; break;
    case PEACH_MOTION_BACKGROUND_COLOR: path = @"backgroundColor"; break;
    case PEACH_MOTION_BORDER_COLOR: path = @"borderColor"; break;
    case PEACH_MOTION_SHADOW_COLOR: path = @"shadowColor"; break;
    case PEACH_MOTION_LAYOUT_X: path = @"position.x"; break;
    case PEACH_MOTION_LAYOUT_Y: path = @"position.y"; break;
    case PEACH_MOTION_LAYOUT_WIDTH: path = @"bounds.size.width"; break;
    case PEACH_MOTION_LAYOUT_HEIGHT: path = @"bounds.size.height"; break;
    default: return nil;
  }
  const BOOL color = property >= PEACH_MOTION_BACKGROUND_COLOR && property <= PEACH_MOTION_SHADOW_COLOR;
  if (!outputs || count != (color ? 4u : 1u)) return nil;
  std::vector<Expression> expressions(kernel->count);
  for (size_t i = 0; i < kernel->count; ++i) {
    const auto& code = kernel->code[i];
    Expression value;
    if (code.op == kConst) value = {-1, 0, code.imm, true};
    else if (code.op == kInput && code.a == kTime) value = {-2, 1, -code.imm, true};
    else if (code.op == kLeaf && code.c == kTime) value = {int(i), 1, 0, true};
    else if (code.op == kSampledCurve) {
      const auto& clock = expressions[code.a];
      if (clock.valid && clock.source == -2 && clock.scale == 1) value = {int(i), 1, 0, true};
    } else if (code.op == kInterpolate) {
      const auto& input = expressions[code.a];
      if (input.valid && input.source >= 0 && input.scale != 0 && kernel->code[input.source].op == kLeaf &&
          kernel->code[input.source].a == peach_motion::kTimed)
        value = {int(i), 1, 0, true};
    } else if (code.op == kNeg) {
      value = expressions[code.a]; value.scale *= -1; value.offset *= -1;
    } else if (code.op == kAdd || code.op == kSub || code.op == kMul || code.op == kDiv) {
      const auto& a = expressions[code.a];
      const auto& b = expressions[code.b];
      if (a.valid && b.valid) {
        if ((code.op == kAdd || code.op == kSub) && (a.source == b.source || a.source == -1 || b.source == -1)) {
          const double sign = code.op == kSub ? -1 : 1;
          value = {a.source == -1 ? b.source : a.source, a.scale + sign * b.scale, a.offset + sign * b.offset, true};
        } else if (code.op == kMul && (a.source == -1 || b.source == -1)) {
          const auto& variable = a.source == -1 ? b : a;
          const double factor = a.source == -1 ? a.offset : b.offset;
          value = {variable.source, variable.scale * factor, variable.offset * factor, true};
        } else if (code.op == kDiv && b.source == -1 && b.offset != 0)
          value = {a.source, a.scale / b.offset, a.offset / b.offset, true};
      }
    }
    expressions[i] = value;
  }
  int driving = -1;
  for (uint32_t channel = 0; channel < count; ++channel) {
    if (outputs[channel] >= kernel->count) return nil;
    const auto& value = expressions[outputs[channel]];
    if (!value.valid || value.source == -2 || !std::isfinite(value.scale) || !std::isfinite(value.offset)) return nil;
    if (value.source >= 0) {
      if (driving >= 0 && driving != value.source) return nil;
      driving = value.source;
    }
  }
  if (driving < 0) return nil;
  const auto& source = kernel->code[driving];
  const auto project = [&](double value) -> id {
    double channels[4];
    for (uint32_t channel = 0; channel < count; ++channel) {
      const auto& expression = expressions[outputs[channel]];
      channels[channel] = value * expression.scale + expression.offset;
    }
    if (!color) return @(channels[0]);
    return (__bridge id)[UIColor colorWithRed:channels[0] green:channels[1] blue:channels[2] alpha:channels[3]].CGColor;
  };
  CAPropertyAnimation* animation;
  double start;
  const BOOL stepped = source.op == kLeaf && source.a == peach_motion::kStepped;
  NSString* fillMode = stepped ? kCAFillModeForwards : kCAFillModeBoth;
  if (source.op == kSampledCurve) {
    if (source.c < 2) return nil;
    CAKeyframeAnimation* frames = [CAKeyframeAnimation animationWithKeyPath:path];
    NSMutableArray* values = [NSMutableArray arrayWithCapacity:source.c];
    NSMutableArray<NSNumber*>* times = [NSMutableArray arrayWithCapacity:source.c];
    for (int i = 0; i < source.c; ++i) {
      [values addObject:project(kernel->pool[source.b + i])];
      [times addObject:@(double(i) / (source.c - 1))];
    }
    frames.values = values;
    frames.keyTimes = times;
    frames.calculationMode = kCAAnimationLinear;
    frames.duration = source.imm * (source.c - 1) / 1000;
    start = -expressions[source.a].offset / 1000;
    animation = frames;
  } else if (source.op == kInterpolate) {
    // a timed clock read through interpolation stops: keyframes at every stop the
    // clock crosses reproduce a linear clock exactly; an eased clock is sampled.
    const auto& input = expressions[source.a];
    const double* p = kernel->pool + kernel->code[input.source].b;
    const double* stops = kernel->pool + source.b;
    const int left = int(source.imm) / 4, right = int(source.imm) % 4;
    if (source.c < 1 || p[3] <= 0 || p[1] == p[2] || left > peach_motion::kClamp ||
        right > peach_motion::kClamp) return nil;
    const BOOL linear = p[4] == 0 && p[5] == 0 && p[6] == 1 && p[7] == 1;
    std::vector<double> times{0, 1};
    if (linear) {
      for (int i = 0; i < source.c; ++i) {
        const double clock = (stops[i] - input.offset) / input.scale;
        const double at = (clock - p[1]) / (p[2] - p[1]);
        if (at > 0 && at < 1) times.push_back(at);
      }
    } else {
      for (int i = 1; i < 64; ++i) times.push_back(i / 64.0);
    }
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    CAKeyframeAnimation* frames = [CAKeyframeAnimation animationWithKeyPath:path];
    NSMutableArray* values = [NSMutableArray arrayWithCapacity:times.size()];
    NSMutableArray<NSNumber*>* keyTimes = [NSMutableArray arrayWithCapacity:times.size()];
    for (double at : times) {
      bool settled = false;
      const double clock = peach_motion::sampleLeaf(peach_motion::kTimed, p, p[0] + at * p[3], &settled);
      [values addObject:project(peach_motion::interpolate(clock * input.scale + input.offset, stops,
                                                          stops + source.c, source.c, left, right))];
      [keyTimes addObject:@(at)];
    }
    frames.values = values;
    frames.keyTimes = keyTimes;
    frames.calculationMode = kCAAnimationLinear;
    frames.duration = p[3] / 1000;
    start = p[0] / 1000;
    animation = frames;
  } else if (source.a == peach_motion::kCssKeyframes) {
    const double* p = kernel->pool + source.b;
    const int count = int(p[7]);
    const int direction = int(p[3]);
    const bool reverse = direction & 1, alternate = direction & 2;
    if (p[8] || p[1] <= 0 || p[2] == 0 || p[2] > FLT_MAX) return nil;
    CAKeyframeAnimation* frames = [CAKeyframeAnimation animationWithKeyPath:path];
    NSMutableArray* values = [NSMutableArray arrayWithCapacity:count];
    NSMutableArray<NSNumber*>* times = [NSMutableArray arrayWithCapacity:count];
    NSMutableArray<CAMediaTimingFunction*>* curves = [NSMutableArray arrayWithCapacity:count - 1];
    for (int i = 0; i < count; ++i) {
      const int index = reverse ? count - 1 - i : i;
      const double* stop = p + peach_motion::kCssKeyframeHeader + index * peach_motion::kCssKeyframeStride;
      [values addObject:project(stop[1])];
      [times addObject:@(reverse ? 1 - stop[0] : stop[0])];
      if (i == count - 1) break;
      const double* curve = reverse ? stop - peach_motion::kCssKeyframeStride : stop;
      if (curve[2] < 0 || (property == PEACH_MOTION_OPACITY &&
          (curve[3] < 0 || curve[3] > 1 || curve[5] < 0 || curve[5] > 1))) return nil;
      [curves addObject:reverse
        ? [CAMediaTimingFunction functionWithControlPoints:1 - curve[4] :1 - curve[5] :1 - curve[2] :1 - curve[3]]
        : [CAMediaTimingFunction functionWithControlPoints:curve[2] :curve[3] :curve[4] :curve[5]]];
    }
    frames.values = values;
    frames.keyTimes = times;
    frames.timingFunctions = curves;
    frames.calculationMode = kCAAnimationLinear;
    frames.duration = p[1] / 1000;
    frames.autoreverses = alternate;
    frames.repeatCount = p[2] < 0 ? HUGE_VALF : p[2] / (alternate ? 2 : 1);
    NSString* modes[] = {kCAFillModeRemoved, kCAFillModeBackwards, kCAFillModeForwards, kCAFillModeBoth};
    fillMode = modes[int(p[4])];
    start = p[0] / 1000;
    animation = frames;
  } else if (stepped) {
    const double* p = kernel->pool + source.b;
    if (p[3] <= 0 || p[4] > 4096) return nil;
    const NSUInteger intervals = static_cast<NSUInteger>(p[4]);
    const BOOL finalJump = intervals - 1 + p[5] < p[6];
    // core animation's forwards fill needs a nonempty terminal segment.
    const double last = finalJump ? 0.9999 : 1;
    CAKeyframeAnimation* frames = [CAKeyframeAnimation animationWithKeyPath:path];
    NSMutableArray* values = [NSMutableArray arrayWithCapacity:intervals + finalJump];
    NSMutableArray<NSNumber*>* times = [NSMutableArray arrayWithCapacity:intervals + finalJump + 1];
    for (NSUInteger i = 0; i < intervals; ++i) {
      const double progress = std::min(p[6], i + p[5]) / p[6];
      [values addObject:project(p[1] + (p[2] - p[1]) * progress)];
      [times addObject:@(last * double(i) / intervals)];
    }
    if (finalJump) {
      [values addObject:project(p[2])];
      [times addObject:@(last)];
    }
    [times addObject:@1];
    frames.values = values;
    frames.keyTimes = times;
    frames.calculationMode = kCAAnimationDiscrete;
    frames.duration = (p[3] / 1000) / last;
    start = p[0] / 1000;
    animation = frames;
  } else {
    const double* p = kernel->pool + source.b;
    CABasicAnimation* basic;
    start = p[0] / 1000;
    if (source.a == peach_motion::kTimed) {
      if (p[3] <= 0 || p[4] < 0 || p[4] > 1 || p[6] < 0 || p[6] > 1) return nil;
      basic = [CABasicAnimation animationWithKeyPath:path];
      basic.duration = p[3] / 1000;
      basic.timingFunction = [CAMediaTimingFunction functionWithControlPoints:p[4] :p[5] :p[6] :p[7]];
    } else if (source.a == peach_motion::kSpring || source.a == peach_motion::kFormSheetSettle) {
      const BOOL sheet = source.a == peach_motion::kFormSheetSettle;
      const double mass = sheet ? 1 : p[5];
      const double duration = sheet ? p[8] : p[7];
      if (p[1] == p[2] || p[3] <= 0 || p[4] < 0 || mass <= 0 || duration <= 0) return nil;
      CASpringAnimation* spring = [CASpringAnimation animationWithKeyPath:path];
      spring.mass = mass;
      spring.stiffness = p[3];
      spring.damping = p[4];
      spring.allowsOverdamping = sheet;
      spring.initialVelocity = (sheet ? p[5] : p[6]) / (p[2] - p[1]);
      spring.duration = duration / 1000;
      start += sheet ? 0 : p[8] / 1000;
      basic = spring;
    } else if (source.a == peach_motion::kLinearLoop) {
      if (p[4] <= 0 || p[2] == p[3]) return nil;
      basic = [CABasicAnimation animationWithKeyPath:path];
      basic.duration = p[4] / 1000;
      basic.repeatCount = HUGE_VALF;
      basic.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionLinear];
      start -= (p[1] - p[2]) / (p[3] - p[2]) * basic.duration;
    } else return nil;
    basic.fromValue = project(source.a == peach_motion::kLinearLoop ? p[2] : p[1]);
    basic.toValue = project(source.a == peach_motion::kLinearLoop ? p[3] : p[2]);
    animation = basic;
  }
  if (!std::isfinite(start) || !std::isfinite(animation.duration)) return nil;
  PeachMotion* motion = [PeachMotion new];
  motion->_animation = animation;
  motion->_start = start;
  motion->_key = [NSString stringWithFormat:@"peach.motion.%u", property];
  animation.fillMode = fillMode;
  animation.removedOnCompletion = NO;
  animation.additive = property >= PEACH_MOTION_LAYOUT_X;
  return motion;
}

- (void)mount:(CALayer*)layer {
  if (_finished) {
    // the display link can still have the pre-animation model when CA finishes.
    // commit the absolute destination before removing its presentation.
    if (_layer == layer && !_animation.additive) {
      if ([_animation isKindOfClass:CABasicAnimation.class]) {
        CABasicAnimation* basic = (CABasicAnimation*)_animation;
        [layer setValue:basic.toValue forKeyPath:basic.keyPath];
      } else if ([_animation isKindOfClass:CAKeyframeAnimation.class] &&
          ([_animation.fillMode isEqualToString:kCAFillModeForwards] ||
           [_animation.fillMode isEqualToString:kCAFillModeBoth])) {
        CAKeyframeAnimation* frames = (CAKeyframeAnimation*)_animation;
        const BOOL returnsToStart = frames.autoreverses &&
            std::isfinite(frames.repeatCount) && std::fmod(frames.repeatCount, 1.0) == 0.0;
        if (id dest = returnsToStart ? frames.values.firstObject : frames.values.lastObject)
          [layer setValue:dest forKeyPath:frames.keyPath];
      }
    }
    [self cancel];
    return;
  }
  if (_mounted && _layer == layer) return;
  [self cancel];
  _layer = layer;
  _mounted = YES;
  if (NSString* path = _animation.keyPath; [path hasPrefix:@"transform."] || [path hasPrefix:@"sublayerTransform."]) {
    NSString* component = [path substringFromIndex:[path rangeOfString:@"."].location];
    NSString* target = [layer.delegate conformsToProtocol:@protocol(PeachSublayerTransform)] ? @"sublayerTransform" : @"transform";
    _animation.keyPath = [target stringByAppendingString:component];
  }
  _animation.delegate = self;
  _animation.beginTime = [layer convertTime:_start fromLayer:nil];
  [_animation setValue:@(++_diagnosticGeneration) forKey:@"peachDiagnosticGeneration"];
  _diagnosticActive = YES;
  PeachDiagnosticAnimation(true);
  [layer addAnimation:_animation forKey:_key];
  _animation.delegate = nil;
}

- (void)animationDidStop:(CAAnimation*)animation finished:(BOOL)finished {
  if (!_mounted || [[animation valueForKey:@"peachDiagnosticGeneration"] unsignedLongLongValue] != _diagnosticGeneration) return;
  if (_diagnosticActive) {
    _diagnosticActive = NO;
    PeachDiagnosticAnimation(false);
  }
  if (finished) {
    _finished = YES;
    if (self.completed) self.completed();
  }
}

- (void)cancel {
  [_layer removeAnimationForKey:_key];
  if (_diagnosticActive) {
    _diagnosticActive = NO;
    PeachDiagnosticAnimation(false);
  }
  _layer = nil;
  _mounted = NO;
}
- (void)dealloc { [self cancel]; }
@end
