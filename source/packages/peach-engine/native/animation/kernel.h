#ifndef PEACH_KERNEL_H_
#define PEACH_KERNEL_H_

#include <stddef.h>
#include <stdint.h>

#include <cmath>
#include <vector>

#include "motion.h"

// a kernel (specs/peach/kernels.md): a pure function of host inputs that every runner evaluates
// alike. its instructions come in dependency order, each reading only earlier ones, and every
// instruction's f64 value is addressable by its index. the pool holds the tables leaves,
// interpolations and sampled curves read. packages/one-runtime/src/kernel/kernel.ts builds and encodes the same ir.
// motion.cpp runs it here, beside the samplers and math imports it shares.
namespace peach_kernel_ir {

enum Op : int32_t {
  kConst = 0,  // imm
  kInput = 1,  // input a minus imm: on kTime, a clock anchored at imm
  kAdd = 2,
  kSub = 3,
  kMul = 4,
  kDiv = 5,  // a / b, or 0 when b is 0
  kMin = 6,  // Math.min and Math.max, with their signed zeros and NaN
  kMax = 7,
  kGt = 8,  // 1 or 0
  kGte = 9,
  kSelect = 10,  // a != 0 ? b : c
  kExp = 11,
  kSin = 12,
  kCos = 13,
  kPresentationSpring = 14,  // a's elapsed ms on a spring of response b and damping c
  kNeg = 15,
  kSqrt = 16,
  kAbs = 17,
  kSampledCurve = 18,  // pool b's c samples, imm ms apart, at a's elapsed ms
  kQuotient = 19,      // a / b
  kPow = 20,
  kCbrt = 21,
  kLeaf = 22,  // a motion.h leaf of kind a over pool b's kLeafParams, on input c's clock
  // a over the c stops at pool b, then their c outputs; imm is each side's extrapolation,
  // left times 4 plus right
  kInterpolate = 23,
  kMod = 24,  // ((a % imm) + imm) % imm
  // a over the c stops at pool b, then r, g, b, a (0-255) per stop, packed 0xAARRGGBB
  // (motion.h interpolateColor)
  kInterpolateColor = 25,
  // kInterpolate's operands, as react-native-reanimated's interpolate (motion.h
  // reanimatedInterpolate); c is at least 2
  kReanimatedInterpolate = 26,
  // a on uikit's scroll offset grid for screen scale imm (motion.h roundToIosPixel)
  kIosPixelRound = 27,
  // a as android's scroll event reports an offset at screen density imm (motion.h
  // androidScrollEventOffset)
  kAndroidEventRound = 28,
};

// the input slots a host fills before each run: slot 0 is the host clock in epoch ms, and the
// slots after it are the inputs the kernel's binding names, which its transport says
constexpr int32_t kTime = 0;

struct Instruction {
  int32_t op = 0;
  int32_t a = 0;
  int32_t b = 0;
  int32_t c = 0;
  double imm = 0;
};

// an instruction as run executes it: its value goes to `out`, and an interpolation's sides are
// unpacked into c (count), d (left) and imm (right)
constexpr int32_t kGraphInterpolationStep = -1;

struct Step {
  int32_t op = 0;
  int32_t out = 0;
  int32_t a = 0;
  int32_t b = 0;
  int32_t c = 0;
  int32_t d = 0;
  double imm = 0;
};

struct Kernel {
  std::vector<Instruction> code;
  std::vector<double> pool;
  // compile's run form: the input reads, the steps of every other instruction whose value
  // depends on an input, and every instruction's value as of the last run, with the input-free
  // ones folded in once
  std::vector<Step> reads;
  std::vector<Step> steps;
  std::vector<double> values;
};

// the form every transport carries: the instruction count, the pool count, five words an
// instruction (op, a, b, c, imm), then the pool
constexpr size_t kHeaderWords = 2;
constexpr size_t kInstructionWords = 5;

// whether every instruction reads only earlier ones, the pool and the first `inputs` slots, and
// names a known op, so a kernel from outside the engine never aborts run; when it does, builds
// the run form
bool validCode(const Kernel& kernel, int inputs);
bool compile(Kernel& kernel, int inputs = 1, bool graph = false);
// the words of one encoded kernel at `words`, at most `length`, compiled into `out`; 0, leaving
// `out` empty, when they encode no valid kernel
size_t read(const double* words, size_t length, Kernel& out, int inputs = 1);
double presentationSpring(double elapsedMs, double response, double damping);
double sampledCurve(const double* samples, size_t count, double elapsedMs, double frameMs);

// a step whose op evaluate leaves out of line: the math imports, leaves and curves
double evaluateOutOfLine(const Step& s, const double* v, const double* pool, const double* inputs,
                         bool* settled);

__attribute__((always_inline)) inline double evaluate(const Step& s, const double* v, const double* pool, const double* inputs,
                       bool* settled) {
  switch (s.op) {
    case kConst: return s.imm;
    case kAdd: return v[s.a] + v[s.b];
    case kSub: return v[s.a] - v[s.b];
    case kMul: return v[s.a] * v[s.b];
    case kDiv: return v[s.b] == 0 ? 0 : v[s.a] / v[s.b];
    case kMin: {
      const double a = v[s.a], b = v[s.b];
      return a < b ? a : b < a ? b : a == b ? (std::signbit(a) ? a : b) : NAN;
    }
    case kMax: {
      const double a = v[s.a], b = v[s.b];
      return a > b ? a : b > a ? b : a == b ? (std::signbit(a) ? b : a) : NAN;
    }
    case kGt: return v[s.a] > v[s.b] ? 1 : 0;
    case kGte: return v[s.a] >= v[s.b] ? 1 : 0;
    case kSelect: return v[s.a] != 0 ? v[s.b] : v[s.c];
    case kNeg: return -v[s.a];
    case kSqrt: return std::sqrt(v[s.a]);
    case kAbs: return std::abs(v[s.a]);
    case kQuotient: return v[s.a] / v[s.b];
    case kGraphInterpolationStep:
      return peach_motion::interpolateAnimationGraph(v[s.a], pool + s.b, pool + s.b + s.c, s.c,
                                                     s.d == peach_motion::kClamp);
    case kInterpolate:
      return peach_motion::interpolate(v[s.a], pool + s.b, pool + s.b + s.c, s.c, s.d,
                                       static_cast<int>(s.imm));
    case kMod: return std::fmod(std::fmod(v[s.a], s.imm) + s.imm, s.imm);
    case kInterpolateColor:
      return peach_motion::interpolateColor(v[s.a], pool + s.b, pool + s.b + s.c, s.c);
    case kIosPixelRound: return peach_motion::roundToIosPixel(v[s.a], s.imm);
    case kAndroidEventRound: return peach_motion::androidScrollEventOffset(v[s.a], s.imm);
    case kReanimatedInterpolate:
      return peach_motion::reanimatedInterpolate(v[s.a], pool + s.b, pool + s.b + s.c, s.c, s.d,
                                                 static_cast<int>(s.imm));
    default: return evaluateOutOfLine(s, v, pool, inputs, settled);
  }
}

// every instruction's value at `inputs`, the slots it was compiled for, into kernel.values;
// clears `settled` when a leaf still moves. inline, with evaluate, so a host's frame loop carries
// it: a call per kernel cost small entry kernels more than the stack program they replaced
__attribute__((always_inline)) inline void run(Kernel& kernel, const double* inputs, bool* settled = nullptr) {
  double* v = kernel.values.data();
  const double* pool = kernel.pool.data();
  for (const Step& s : kernel.reads) v[s.out] = inputs[s.a] - s.imm;
  for (const Step& s : kernel.steps) v[s.out] = evaluate(s, v, pool, inputs, settled);
}

}  // namespace peach_kernel_ir

#endif  // PEACH_KERNEL_H_
