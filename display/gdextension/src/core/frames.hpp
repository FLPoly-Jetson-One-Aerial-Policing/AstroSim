#pragma once
/**
 * @file frames.hpp
 * @brief Coordinate-frame conversion from AstroSim (ENU world, FLU body) to Godot.
 *
 * World: ENU (x East, y North, z Up) to Godot (X East, Y Up, Z = -North). Body: FLU (x Forward, y Left, z Up) to
 * Godot node-local axes (X right, Y up, -Z forward). Standard C++20 only, no godot-cpp.
 */

namespace astrosim::display {

/// @brief Double-precision 3-vector.
struct Vec3 {
  double x = 0;  ///< X component.
  double y = 0;  ///< Y component.
  double z = 0;  ///< Z component.

  /// @brief Member-wise equality.
  friend bool operator==(const Vec3&, const Vec3&) = default;
};

/// @brief Double-precision quaternion (x, y, z, w), Hamilton convention.
struct Quat {
  double x = 0;  ///< Vector part X.
  double y = 0;  ///< Vector part Y.
  double z = 0;  ///< Vector part Z.
  double w = 1;  ///< Scalar part.

  /// @brief Member-wise equality.
  friend bool operator==(const Quat&, const Quat&) = default;
};

/**
 * @brief Convert a world ENU vector to Godot world.
 * @param e East component.
 * @param n North component.
 * @param u Up component.
 * @return (e, u, -n).
 */
Vec3 enuToGodot(double e, double n, double u);

/**
 * @brief Convert a body FLU vector to Godot node-local axes.
 * @param f Forward component.
 * @param l Left component.
 * @param u Up component.
 * @return (-l, u, -f).
 */
Vec3 fluToGodotLocal(double f, double l, double u);

/**
 * @brief Convert a body-to-world ENU attitude quaternion to a Godot node rotation.
 * @param x Quaternion x.
 * @param y Quaternion y.
 * @param z Quaternion z.
 * @param w Quaternion w.
 * @return The rotation, normalized only if its norm deviates from 1 by more than 1e-3; identity if the input norm
 *         is about 0 or any component is non-finite.
 */
Quat enuQuatToGodot(double x, double y, double z, double w);

/**
 * @brief Hamilton product.
 * @param a Left operand.
 * @param b Right operand.
 * @return a * b.
 */
Quat multiply(const Quat& a, const Quat& b);

/**
 * @brief Rotate a vector by a unit quaternion.
 * @param q Rotation.
 * @param v Vector.
 * @return q v q*.
 */
Vec3 rotate(const Quat& q, const Vec3& v);

/**
 * @brief Finite check.
 * @param v Vector.
 * @return True if every component is finite.
 */
bool isFinite(const Vec3& v);

/**
 * @brief Finite check.
 * @param q Quaternion.
 * @return True if every component is finite.
 */
bool isFinite(const Quat& q);

}  // namespace astrosim::display
