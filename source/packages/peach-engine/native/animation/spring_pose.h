#pragma once
#include <cstdint>
#include <optional>

namespace peach::shell {
struct SpringPose {
  double value;
  double velocity;
};
void setEngineScalarPairIfIdle(int first, double firstValue, int second, double secondValue);
double engineScalarValue(int scalar);
std::optional<double> engineScalarStyleValue(uint32_t identity, bool layout);
void changeEngineScalarPresentationCount(int scalar, int delta);
double sampleEngineScalar(int scalar, bool render);
double sampleEngineInterpolation(int interpolation, double value);
void setEngineScalar(int scalar, double value);
void writeEngineScalarRaw(int scalar, double value);
bool engineScalarIdle(int scalar);
void seedEngineScalar(int scalar, double value);
void cancelEngineScalarAnimation(int scalar);
SpringPose engineSpringPose(int scalar, double now);
std::optional<double> advanceEngineSpring(int scalar, double now);
}
