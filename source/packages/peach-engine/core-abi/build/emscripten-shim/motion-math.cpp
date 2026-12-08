#include <cmath>

// motion.cpp's EM_JS math, which calls the browser's Math in wasm, on the render thread
extern "C" double peach_motion_pow(double value, double exponent) { return std::pow(value, exponent); }
extern "C" double peach_motion_cbrt(double value) { return std::cbrt(value); }
extern "C" double peach_motion_exp(double value) { return std::exp(value); }
extern "C" double peach_motion_sin(double value) { return std::sin(value); }
extern "C" double peach_motion_cos(double value) { return std::cos(value); }
extern "C" double peach_motion_log(double value) { return std::log(value); }
extern "C" double peach_motion_atan(double value) { return std::atan(value); }
extern "C" double peach_motion_hypot(double x, double y) { return std::hypot(x, y); }
