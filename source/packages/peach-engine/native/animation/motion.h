#ifndef PEACH_MOTION_H_
#define PEACH_MOTION_H_

#include <stdint.h>

#include <cmath>
#include <span>
#include <vector>
#include "bezier.h"

// the animation graph curves of engine/animation-graph.ts, sampled the way
// sampleNativeAnimationGraph and isNativeAnimationGraphSettled do, operation
// for operation.
namespace peach_motion {

constexpr int kSpring = 0;
constexpr int kTimed = 1;
constexpr int kLinearLoop = 2;
constexpr int kFormSheetSettle = 3;
constexpr int kStepped = 4;
constexpr int kCssKeyframes = 5;
constexpr int kCssKeyframeHeader = 9;
constexpr int kCssKeyframeStride = 6;
constexpr int kCssLinearStops = -2;
constexpr int kLeafParams = 9;

// matches INTERFACE_ROTATION_MS in settings/interface-rotation.ts.
inline double interfaceRotationDurationMs(double angle) {
  return 290.0 * std::abs(angle) / 90.0;
}

inline double interfaceRotationProgress(double fraction) {
  return sampleCubicBezierEasing(fraction, .42, 0, .58, 1);
}

// react-native SpringAnimation.js closed form (rn-spring.ts evaluateRNSpringAt),
// and its velocity when asked
class RNSpringCurve {
 public:
  RNSpringCurve(double from, double stiffness, double damping, double mass,
                double initialVelocity, double to, bool allowsOverdamping = false);
  double sample(double time, double* velocity) const;

 private:
  double to_, displacement_, velocity_, decay_, frequency_, slope_;
  bool underdamped_;
  double fastDecay_ = 0, fastWeight_ = 0;
};

double rnSpringAt(double from, double stiffness, double damping, double mass,
                  double initialVelocity, double to, double t, double* velocity);

// a leaf's params: spring anchor, from, to, stiffness, damping, mass,
// initialVelocity, restMs, anchorOffsetMs; timed anchor, from, to, durationMs,
// x1, y1, x2, y2;
// stepped anchor, from, to, durationMs, intervals, firstJump, jumps;
// linearLoop anchor, anchorValue, from, to, periodMs. settled is true once the
// sample can no longer change.
// formSheetSettle: anchor, from, to, stiffness, damping, initialVelocity,
// restDistance, restSpeed, firstRestMs. timed and loop leaves append zero. unlike RN springs,
// overdamping is preserved.
double sampleLinearEasing(std::span<const double> points, double progress, bool before = false);
size_t cssKeyframeParamCount(std::span<const double>);
double sampleWebKeyframes(const double*, double time, const double* easing, bool steps,
                          std::span<const double> linear);
double sampleLeaf(int kind, const double* params, double epochMs, bool* settled);
double sampleGraphLeaf(int kind, const double* params, double epochMs, bool* settled);
bool leafSettled(int kind, const double* params, double epochMs);

// the horizontal text loupe's retained model and spring presentation. the
// caller keeps 16 doubles: initialized, filter tick, model x/y, presented
// x/y, velocity x/y, spring from x/y, spring velocity x/y, spring epoch,
// spring target x/y, and whether another frame can move it.
constexpr int kLoupeStateSize = 16;
void stepLoupe(double* state, double x, double y, double epochMs);

// an extrapolation side of react-native's interpolate
constexpr int kExtend = 0;
constexpr int kClamp = 1;
constexpr int kIdentity = 2;

double interpolateAnimationGraph(double input, const double* inputRange, const double* outputRange,
                                 int length, bool clamp);

// react-native AnimatedInterpolation: findRange's segment, then interpolate
// with each side's extrapolation. length is at least 1.
double interpolate(double input, const double* inputRange, const double* outputRange,
                   int length, int left, int right);

// react-native-reanimated src/interpolation.ts interpolate: the binary-searched
// segment, then extrapolation judged on the output side. length is at least 2.
double reanimatedInterpolate(double input, const double* inputRange, const double* outputRange,
                             int length, int left, int right);

// uikit's scroll offset rounding as native-scroll-momentum.ts roundToIosPixel: the whole point,
// then the nearest device pixel inside it, each rounded like Math.round
double roundToIosPixel(double value, double scale);
double roundFrameValue(double value, double scale);

// android's scroll event offset as native-scroll-momentum.ts androidScrollEventOffset: the applied
// offset on whole device pixels, then PixelUtil's float division by the density
double androidScrollEventOffset(double value, double scale);

// react-native iOS RCTInterpolationAnimatedNode over colors, as the shell's
// interpolateBinding runs it: findRange's segment extends on both sides, each
// channel of the r, g, b, a (0-255) stops rounds like Math.round and keeps its
// low byte, and the result packs 0xAARRGGBB as an unsigned number
double interpolateColor(double input, const double* inputRange, const double* stops,
                        int length);

// native-anim-mirror.ts writeMirrorColorChannel: r, g and b (0-255) and a
// times 255 each round like Math.round and keep their low byte, packed
// 0xAARRGGBB as an unsigned number
double packColor(double r, double g, double b, double a);

// a react-native Animated drive: engine/native-animation-graph.ts's
// NativeAnimationGraphNode tree over its values, stepped frame by frame the
// way createNativeAnimationGraphRunner steps it, operation for operation.
constexpr int kDriveTiming = 0;
constexpr int kDriveSpring = 1;
constexpr int kDriveDecay = 2;
constexpr int kDriveDelay = 3;
constexpr int kDriveLoop = 4;
constexpr int kDriveSequence = 5;
constexpr int kDriveParallel = 6;
// a reanimated CSS keyframes animation (CSSAnimation in reanimated's
// Common/cpp/reanimated/CSS): the root of its drive, never a child
constexpr int kDriveCss = 7;

struct DriveNode {
  int type = 0;
  int value = 0;        // a leaf's value index
  int flag = 0;         // a spring's overshoot clamping, a loop's reset before iteration
  int frameCount = -1;  // a timing's frame table length, or -1: linear
  int param = 0;        // its first number in Drive::params
  int firstKid = 0;     // its children in Drive::kids
  int kidCount = 0;
  bool exactPeriod = false;  // a timing loop can reduce its period in binary64
  bool started = false;
  bool fromCurrent = false;
  double from = 0;       // acquired when the leaf starts, retained for loop reset
  double start = 0;      // a timing's, decay's, delay's or fast loop's start; a spring's last time
  double frameTime = 0;  // a spring's accumulated clamped time
  int count = 0;  // a loop's iterations done, a fast loop's current loop, a sequence's index
};

// react-native RCTFrameAnimation's 60 Hz step
constexpr double kFrameMs = 1000.0 / 60.0;

// an easing of CSSKeyframesConfig or the animation's timing function
// (EasingConfigs.h): linear, cubicBezier (x1, y1, x2, y2), or steps and
// linear stops (pointsX, then pointsY)
struct CssEasing {
  int kind = 0;
  double offset = 0;  // a keyframe easing's fromOffset
  int first = 0;      // its numbers in CssRun::numbers
  int count = 0;      // its point count, or 4 for a cubicBezier
};

// one numeric leaf of the animated style: its keyframes as (offset, value)
// pairs in CssRun::numbers, and the value it resets to (the style's own, or
// the property default)
struct CssTrack {
  int value = 0;  // its index in Drive::values
  int kind = 0;   // ValueInterpolator, a transform operation, or its CSSAngle
  int first = 0;
  int count = 0;
  double reset = 0;
};

// AnimationProgressProvider's state over one run
struct CssRun {
  double start = 0;  // the creation timestamp, epoch ms, past any paused time
  double duration = 0;
  double delay = 0;
  double iterations = 1;  // -1: infinite
  int direction = 0;
  int fill = 0;
  unsigned iteration = 1;
  double previousIterations = 0;
  std::vector<CssEasing> easings;  // the animation's own, then per keyframe
  std::vector<CssTrack> tracks;
  std::vector<double> numbers;
};

struct Drive {
  bool absolutePhase = false;  // the runner's absoluteLowPriorityLoopPhase
  CssRun css;                  // a kDriveCss root's run
  std::vector<DriveNode> nodes;  // preorder, the root first
  std::vector<int> kids;
  std::vector<uint8_t> kidDone;  // a parallel's finished children
  std::vector<double> params;
  std::vector<double> values;
};

// reads the root node and its subtree (the layout at peach_anim_drive_create),
// advancing both cursors, then constructs the runner: each leaf writes its from
// into its value, in creation order
void buildDrive(Drive& drive, const int32_t*& ints, const double*& doubles);

struct DriveScalar {
  double value = 0, offset = 0;
  bool offsetValue = false;
  double read() const { return offsetValue ? value + offset : value; }
  void write(double next) { value = offsetValue ? next - offset : next; }
};

// one runner step at now; true once the root finished
bool stepDrive(Drive& drive, double now, DriveScalar* const* external = nullptr);
void resetDrive(Drive& drive, bool resetValues, DriveScalar* const* external = nullptr);

}  // namespace peach_motion

#endif  // PEACH_MOTION_H_
