#pragma once
/**
 * @file astrosim_aircraft.hpp
 * @brief AstroSimAircraft: Node3D that follows the aircraft state of an AstroSimEngineLink.
 */
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/node_path.hpp>

namespace astrosim::bindings {

/// @brief Moves itself (and its children) to the latest engine state, optionally extrapolating between updates.
class AstroSimAircraft : public godot::Node3D {
  GDCLASS(AstroSimAircraft, godot::Node3D)

 public:
  void _ready() override;
  void _process(double delta) override;

  void set_link(const godot::NodePath& path) { link_ = path; }
  godot::NodePath get_link() const { return link_; }
  void set_extrapolate(bool v) { extrapolate_ = v; }
  bool get_extrapolate() const { return extrapolate_; }
  void set_max_extrapolation(double v) { max_extrapolation_ = v; }
  double get_max_extrapolation() const { return max_extrapolation_; }
  void set_apply_rotation(bool v) { apply_rotation_ = v; }
  bool get_apply_rotation() const { return apply_rotation_; }

 protected:
  static void _bind_methods();

 private:
  godot::NodePath link_;
  bool extrapolate_ = true;
  double max_extrapolation_ = 0.05;
  bool apply_rotation_ = true;
};

}  // namespace astrosim::bindings
