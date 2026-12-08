#pragma once

namespace peach_scene {

inline double determinant4(const double* m) {
  const double s0 = m[0] * m[5] - m[1] * m[4];
  const double s1 = m[0] * m[6] - m[2] * m[4];
  const double s2 = m[0] * m[7] - m[3] * m[4];
  const double s3 = m[1] * m[6] - m[2] * m[5];
  const double s4 = m[1] * m[7] - m[3] * m[5];
  const double s5 = m[2] * m[7] - m[3] * m[6];
  const double c5 = m[10] * m[15] - m[11] * m[14];
  const double c4 = m[9] * m[15] - m[11] * m[13];
  const double c3 = m[9] * m[14] - m[10] * m[13];
  const double c2 = m[8] * m[15] - m[11] * m[12];
  const double c1 = m[8] * m[14] - m[10] * m[12];
  const double c0 = m[8] * m[13] - m[9] * m[12];
  return s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
}

inline bool transformPlaneFacesAway(const double* m, double determinant) {
  const double cofactor =
      m[0] * (m[4] * m[8] - m[5] * m[7]) -
      m[1] * (m[3] * m[8] - m[5] * m[6]) +
      m[2] * (m[3] * m[7] - m[4] * m[6]);
  return (cofactor * determinant) < 0.0;
}

}  // namespace peach_scene
