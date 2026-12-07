/// @file
/// @brief Unit tests for the ENU/FLU to Godot frame conversion.
#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <random>

#include "core/frames.hpp"

using namespace astrosim::display;

namespace {

const double kH = std::sqrt(0.5);
constexpr double kTol = 1e-6;

void expectNear(const Vec3& a, const Vec3& b, double tol = kTol) {
  EXPECT_NEAR(a.x, b.x, tol);
  EXPECT_NEAR(a.y, b.y, tol);
  EXPECT_NEAR(a.z, b.z, tol);
}

void expectNear(const Quat& a, const Quat& b, double tol = kTol) {
  EXPECT_NEAR(a.x, b.x, tol);
  EXPECT_NEAR(a.y, b.y, tol);
  EXPECT_NEAR(a.z, b.z, tol);
  EXPECT_NEAR(a.w, b.w, tol);
}

/// @brief Compares two rotations, treating q and -q as equal.
void expectSameRotation(const Quat& a, const Quat& b, double tol = kTol) {
  const double dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
  const double s = dot < 0 ? -1.0 : 1.0;
  expectNear(a, Quat{s * b.x, s * b.y, s * b.z, s * b.w}, tol);
}

/// @brief Inverse of fluToGodotLocal.
Vec3 fluFromGodotLocal(const Vec3& g) {
  return {-g.z, -g.x, g.y};
}

Quat conj(const Quat& q) {
  return {-q.x, -q.y, -q.z, q.w};
}

}  // namespace

TEST(Frames, PositionVelocityAndBodyVectors) {
  expectNear(enuToGodot(1234.5, -678.25, 90.125), {1234.5, 90.125, 678.25});
  expectNear(enuToGodot(1.5, -2.5, 3.5), {1.5, 3.5, 2.5});
  expectNear(fluToGodotLocal(0.01, -0.02, 0.03), {0.02, 0.03, -0.01});
}

TEST(Frames, IdentityEnuQuatPointsNoseEast) {
  const Quat q = enuQuatToGodot(0, 0, 0, 1);
  expectNear(q, {0, -kH, 0, kH});
  expectNear(rotate(q, {0, 0, -1}), {1, 0, 0});
}

TEST(Frames, NorthFacingBodyIsGodotIdentity) {
  // Yaw +90 deg about Up turns the East-pointing nose to North, which is Godot -Z.
  expectNear(enuQuatToGodot(0, 0, kH, kH), {0, 0, 0, 1});
}

TEST(Frames, DegenerateInputsGiveIdentity) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  expectNear(enuQuatToGodot(0, 0, 0, 0), {0, 0, 0, 1});
  expectNear(enuQuatToGodot(nan, 0, 0, 1), {0, 0, 0, 1});
  expectNear(enuQuatToGodot(0, 0, 0, std::numeric_limits<double>::infinity()), {0, 0, 0, 1});
}

TEST(Frames, NormalizesOnlyWhenFarFromUnit) {
  expectSameRotation(enuQuatToGodot(0, 0, 0, 2), enuQuatToGodot(0, 0, 0, 1));
  const Quat q = enuQuatToGodot(0, 0, 0, 1.0005);  // within tolerance: left alone
  EXPECT_NEAR(q.w, kH * 1.0005, 1e-12);
}

TEST(Frames, MultiplyAndRotateBasics) {
  const Quat yaw90{0, 0, kH, kH};
  expectNear(rotate(yaw90, {1, 0, 0}), {0, 1, 0});
  expectNear(multiply(yaw90, yaw90), {0, 0, 1, 0});
  EXPECT_TRUE(isFinite(Vec3{1, 2, 3}));
  EXPECT_FALSE(isFinite(Vec3{1, std::numeric_limits<double>::infinity(), 3}));
  EXPECT_FALSE(isFinite(Quat{0, 0, std::numeric_limits<double>::quiet_NaN(), 1}));
}

TEST(Frames, RotationConjugationProperty) {
  std::mt19937 rng(12345);
  std::normal_distribution<double> n(0.0, 1.0);
  const Quat qw{-kH, 0, 0, kH};
  const Quat qb{-0.5, 0.5, 0.5, 0.5};
  for (int i = 0; i < 300; ++i) {
    Quat q{n(rng), n(rng), n(rng), n(rng)};
    const double norm = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    q = {q.x / norm, q.y / norm, q.z / norm, q.w / norm};
    const Vec3 v{n(rng), n(rng), n(rng)};

    const Quat g = enuQuatToGodot(q.x, q.y, q.z, q.w);
    const Vec3 enu = rotate(q, fluFromGodotLocal(v));
    expectNear(rotate(g, v), enuToGodot(enu.x, enu.y, enu.z), 1e-9);
    expectSameRotation(g, multiply(multiply(qw, q), conj(qb)), 1e-9);
  }
}
