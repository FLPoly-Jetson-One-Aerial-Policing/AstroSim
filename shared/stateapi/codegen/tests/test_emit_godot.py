import pathlib
from collections.abc import Callable

from conftest import REAL_SCHEMA

from astrosim_stateapi_codegen import cli
from astrosim_stateapi_codegen.emit_godot import emit_godot
from astrosim_stateapi_codegen.schema import Schema, load_schema

OUT = pathlib.Path("out")
RESOURCES_HPP = OUT / "state_resources.hpp"
RESOURCES_CPP = OUT / "state_resources.cpp"
METHODS_INC = OUT / "state_link_methods.inc"
LINK_CPP = OUT / "state_link_gen.cpp"


def test_outputs_and_registration() -> None:
    files = emit_godot(load_schema(REAL_SCHEMA), OUT)
    assert set(files) == {RESOURCES_HPP, RESOURCES_CPP, METHODS_INC, LINK_CPP}
    assert cli.EMITTERS["godot_out"] is emit_godot
    assert all(text.endswith("\n") and "\r" not in text for text in files.values())
    assert all("Do not edit." in text.splitlines()[0] for text in files.values())


def test_deterministic() -> None:
    schema = load_schema(REAL_SCHEMA)
    assert emit_godot(schema, OUT) == emit_godot(schema, OUT)


def test_resource_classes_use_the_schema_godot_names() -> None:
    header = emit_godot(load_schema(REAL_SCHEMA), OUT)[RESOURCES_HPP]
    for expected in (
        "namespace astrosim::bindings {",
        "class AstroSimMapSettings : public godot::Resource {",
        "GDCLASS(AstroSimMapSettings, godot::Resource)",
        "class AstroSimWeather : public godot::Resource {",
        "class AstroSimSettings : public godot::Resource {",
        "static godot::Ref<AstroSimWeather> from_core(const stateapi::WeatherSettings& core);",
        "stateapi::WeatherSettings to_core() const;",
        "static godot::Ref<AstroSimSettings> from_core(const stateapi::Settings& core);",
        "godot::Ref<AstroSimMapSettings> get_map() const;",
        "godot::Ref<AstroSimWeather> get_weather() const;",
        "double get_wind_speed_mps() const;",
        "void set_wind_speed_mps(double value);",
        "godot::String get_id() const;",
        "void register_generated_types();",
    ):
        assert expected in header, expected
    assert header.index("class AstroSimWeather") < header.index("class AstroSimSettings")


def test_float_properties_get_range_hints_and_the_string_does_not() -> None:
    source = emit_godot(load_schema(REAL_SCHEMA), OUT)[RESOURCES_CPP]
    for expected in (
        "ASTRO_RW_PROP(AstroSimWeather, godot::Variant::FLOAT, wind_speed_mps, "
        'godot::PROPERTY_HINT_RANGE, "0,60,0.01");',
        "ASTRO_RW_PROP(AstroSimWeather, godot::Variant::FLOAT, wind_from_deg, "
        'godot::PROPERTY_HINT_RANGE, "0,360,0.01");',
        "ASTRO_RW_PROP(AstroSimWeather, godot::Variant::FLOAT, gust_speed_mps, "
        'godot::PROPERTY_HINT_RANGE, "0,60,0.01");',
        "ASTRO_RW_PROP(AstroSimMapSettings, godot::Variant::STRING, id);",
        "ASTRO_RW_PROP(AstroSimSettings, godot::Variant::OBJECT, map, "
        "godot::PROPERTY_HINT_RESOURCE_TYPE, "
        '"AstroSimMapSettings");',
        "GDREGISTER_CLASS(AstroSimMapSettings);",
        "GDREGISTER_CLASS(AstroSimWeather);",
        "GDREGISTER_CLASS(AstroSimSettings);",
        "void register_generated_types() {",
    ):
        assert expected in source, expected


def test_round_trip_assigns_the_core_value_unchanged() -> None:
    source = emit_godot(load_schema(REAL_SCHEMA), OUT)[RESOURCES_CPP]
    assert "out->value_ = core;" in source
    assert "return value_;" in source
    assert "value_.wind_speed_mps = value;" in source


def test_link_methods_declare_a_request_per_kind() -> None:
    inc = emit_godot(load_schema(REAL_SCHEMA), OUT)[METHODS_INC]
    for expected in (
        "int request_map_set(const godot::Ref<AstroSimMapSettings>& map);",
        "int request_weather_set(const godot::Ref<AstroSimWeather>& weather);",
        "int request_state_reload();",
        "static void bind_generated();",
        "void emit_change(const stateapi::ChangeEvent& event);",
    ):
        assert expected in inc, expected


def test_link_binds_methods_and_per_section_signals() -> None:
    source = emit_godot(load_schema(REAL_SCHEMA), OUT)[LINK_CPP]
    for expected in (
        'godot::D_METHOD("request_map_set", "map"), &AstroSimStateLink::request_map_set',
        'godot::D_METHOD("request_weather_set", "weather"), '
        "&AstroSimStateLink::request_weather_set",
        'godot::D_METHOD("request_state_reload"), &AstroSimStateLink::request_state_reload',
        'ADD_SIGNAL(godot::MethodInfo("map_changed", '
        'godot::PropertyInfo(godot::Variant::OBJECT, "map", godot::PROPERTY_HINT_RESOURCE_TYPE, '
        '"AstroSimMapSettings"), godot::PropertyInfo(godot::Variant::INT, "revision"), '
        'godot::PropertyInfo(godot::Variant::STRING, "source")));',
        'ADD_SIGNAL(godot::MethodInfo("weather_changed", ',
        "std::get_if<stateapi::MapSet>(&event.change)",
        'emit_signal("weather_changed", AstroSimWeather::from_core(',
        "stateapi::validate(change)",
        "stateapi::Change change = stateapi::StateReload{};",
        "return enqueue_request(std::move(change));",
        'return reject_request("request_map_set", errors);',
    ):
        assert expected in source, expected
    assert "state_changed" not in source  # state.reload replaces no section, so it has no signal
    assert "state_reload_changed" not in source


EVERY_TYPE = """
[[sections.map.fields]]
name = "mode"
type = "enum"
description = "Mode."
default = "calm"
example = "storm"
values = ["calm", "storm"]

[[sections.map.fields]]
name = "count"
type = "int"
description = "Count."
min = 1
max = 9
default = 1
example = 2

[[sections.map.fields]]
name = "floor"
type = "int"
description = "Only a lower bound."
min = 0
default = 1
example = 2

[[sections.map.fields]]
name = "ceiling"
type = "float"
description = "Only an upper bound."
max = 5.5
default = 1.0
example = 2.0

[[sections.map.fields]]
name = "free"
type = "float"
description = "No bounds."
default = 1.0
example = 2.0

[[sections.map.fields]]
name = "on"
type = "bool"
description = "Switch."
default = true
example = false
"""


def test_every_field_type(valid_toml: str, load_text: Callable[[str], Schema]) -> None:
    text = valid_toml.replace("[sections.weather]", EVERY_TYPE + "\n[sections.weather]", 1)
    files = emit_godot(load_text(text), OUT)
    header, source = files[RESOURCES_HPP], files[RESOURCES_CPP]
    assert "bool get_on() const;" in header
    assert "int64_t get_count() const;" in header
    assert "int64_t get_mode() const;" in header
    for expected in (
        "ASTRO_RW_PROP(AstroSimMapSettings, godot::Variant::BOOL, on);",
        "ASTRO_RW_PROP(AstroSimMapSettings, godot::Variant::INT, count, "
        'godot::PROPERTY_HINT_RANGE, "1,9,1");',
        'godot::PROPERTY_HINT_RANGE, "0,0,1,or_greater");',
        'godot::PROPERTY_HINT_RANGE, "5.5,5.5,0.01,or_less");',
        "ASTRO_RW_PROP(AstroSimMapSettings, godot::Variant::FLOAT, free);",
        "ASTRO_RW_PROP(AstroSimMapSettings, godot::Variant::INT, mode, "
        'godot::PROPERTY_HINT_ENUM, "calm:0,storm:1");',
        "value_.mode = static_cast<stateapi::MapMode>(value);",
        "return static_cast<int64_t>(value_.mode);",
    ):
        assert expected in source, expected


def test_change_branches_use_distinct_variable_names() -> None:
    source = emit_godot(load_schema(REAL_SCHEMA), OUT)[LINK_CPP]
    emit = source[source.index("void AstroSimStateLink::emit_change") :]
    assert "const auto* map_set_message = std::get_if<stateapi::MapSet>" in emit
    assert "} else if (const auto* weather_set_message = std::get_if<stateapi::WeatherSet>" in emit
    assert "from_core(weather_set_message->value)" in emit
    assert "const auto* message" not in emit  # one shared name shadows under MSVC /W4 /WX (C4456)
