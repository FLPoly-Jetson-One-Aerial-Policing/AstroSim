#include "bindings/register_types.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/godot.hpp>

#include "bindings/astrosim_aircraft.hpp"
#include "bindings/astrosim_engine_link.hpp"
#include "bindings/astrosim_fc_link.hpp"
#include "bindings/astrosim_fc_telemetry.hpp"
#include "bindings/astrosim_state.hpp"
#include "bindings/astrosim_state_link.hpp"

namespace astrosim::bindings {

void initialize(godot::ModuleInitializationLevel level) {
  if (level != godot::MODULE_INITIALIZATION_LEVEL_SCENE) return;
  GDREGISTER_CLASS(AstroSimState);
  GDREGISTER_CLASS(AstroSimFcTelemetry);
  GDREGISTER_CLASS(AstroSimEngineLink);
  GDREGISTER_CLASS(AstroSimFcLink);
  GDREGISTER_CLASS(AstroSimAircraft);
  register_generated_types();
  GDREGISTER_CLASS(AstroSimStateLink);
}

void uninitialize(godot::ModuleInitializationLevel) {}

}  // namespace astrosim::bindings

extern "C" {

/// Entry symbol named in astrosim.gdextension.
GDExtensionBool GDE_EXPORT astrosim_library_init(GDExtensionInterfaceGetProcAddress get_proc_address,
                                                 GDExtensionClassLibraryPtr library,
                                                 GDExtensionInitialization* initialization) {
  godot::GDExtensionBinding::InitObject init(get_proc_address, library, initialization);
  init.register_initializer(astrosim::bindings::initialize);
  init.register_terminator(astrosim::bindings::uninitialize);
  init.set_minimum_library_initialization_level(godot::MODULE_INITIALIZATION_LEVEL_SCENE);
  return init.init();
}
}
