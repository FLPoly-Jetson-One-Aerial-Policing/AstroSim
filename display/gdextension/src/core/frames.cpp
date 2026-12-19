#include "core/frames.hpp"

#include <cmath>

namespace astrosim::display {

namespace {
const double kH = std::sqrt(0.5);
}

Vec3 enuToGodot(double e, double n, double u) {
  return {e, u, -n};
}

Vec3 fluToGodotLocal(double f, double l, double u) {
  return {-l, u, -f};
}

Quat enuQuatToGodot(double x, double y, double z, double w) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(w)) return {};
  const double norm = std::sqrt(x * x + y * y + z * z + w * w);
  if (norm < 1e-12) return {};
  if (std::abs(norm - 1.0) > 1e-3) {
    x /= norm;
    y /= norm;
    z /= norm;
    w /= norm;
  }
  return {kH * (x - y), kH * (z - w), kH * (-x - y), kH * (w + z)};
}

Quat multiply(const Quat& a, const Quat& b) {
  return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
          a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

Vec3 rotate(const Quat& q, const Vec3& v) {
  // t = 2 (u x v); v' = v + w t + u x t
  const Vec3 t{2 * (q.y * v.z - q.z * v.y), 2 * (q.z * v.x - q.x * v.z), 2 * (q.x * v.y - q.y * v.x)};
  return {v.x + q.w * t.x + (q.y * t.z - q.z * t.y), v.y + q.w * t.y + (q.z * t.x - q.x * t.z),
          v.z + q.w * t.z + (q.x * t.y - q.y * t.x)};
}

bool isFinite(const Vec3& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool isFinite(const Quat& q) {
  return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w);
}

}  // namespace astrosim::display
