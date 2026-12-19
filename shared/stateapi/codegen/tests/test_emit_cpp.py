import pathlib
from collections.abc import Callable

from conftest import REAL_SCHEMA

from astrosim_stateapi_codegen import cli
from astrosim_stateapi_codegen.emit_cpp import cpp_string, emit_cpp
from astrosim_stateapi_codegen.schema import Schema, load_schema

OUT = pathlib.Path("out")
HPP = OUT / "astrosim" / "stateapi" / "generated" / "kinds.hpp"
CPP = OUT / "astrosim" / "stateapi" / "generated" / "kinds.cpp"


def test_outputs_and_registration() -> None:
    files = emit_cpp(load_schema(REAL_SCHEMA), OUT)
    assert set(files) == {HPP, CPP}
    assert cli.EMITTERS["cpp_out"] is emit_cpp
    assert all(text.endswith("\n") and "\r" not in text for text in files.values())


def test_header_declares_the_real_schema() -> None:
    schema = load_schema(REAL_SCHEMA)
    header = emit_cpp(schema, OUT)[HPP]
    for expected in (
        "namespace astrosim::stateapi {",
        'inline constexpr std::string_view kProtocol = "1.0";',
        "inline constexpr int kProtocolMajor = 1;",
        "inline constexpr int kProtocolMinor = 0;",
        f'inline constexpr std::string_view kSchemaHash = "{schema.schema_hash}";',
        "struct MapSettings {",
        '  std::string id = "default";',
        "struct WeatherSettings {",
        "  double wind_speed_mps = 0.0;",
        "  double wind_from_deg = 0.0;",
        "  double gust_speed_mps = 0.0;",
        "struct Settings {",
        "  MapSettings map;",
        "  WeatherSettings weather;",
        "struct MapSet {",
        'static constexpr std::string_view kName = "map.set";',
        "  MapSettings value;",
        'static constexpr std::string_view kName = "state.reload";',
        "  WeatherSettings value;",
        "using Change = std::variant<MapSet, StateReload, WeatherSet>;",
        "std::vector<std::string> validate(const MapSettings& value);",
        "std::vector<std::string> validate(const WeatherSettings& value);",
        "std::vector<std::string> validate(const Change& change);",
        "nlohmann::json to_json(const MapSettings& value);",
        "nlohmann::json to_json(const Settings& value);",
        "nlohmann::json payload_to_json(const Change& change);",
        "std::string_view kind_name(const Change& change);",
        "Result<MapSettings> map_settings_from_json(const nlohmann::json& json, Decode mode",
        "Result<Change> change_from_json(std::string_view kind, const nlohmann::json& payload, ",
        "void apply(Settings& settings, const Change& change);",
        "bool bumps_revision(const Change& change);",
        "#include <nlohmann/json.hpp>",
        '#include "astrosim/stateapi/result.hpp"',
    ):
        assert expected in header, expected
    assert header.count("operator==(") == 6


def test_source_validation_messages() -> None:
    source = emit_cpp(load_schema(REAL_SCHEMA), OUT)[CPP]
    assert '"windSpeedMps: not a finite number"' in source
    assert "std::isfinite(value.wind_speed_mps)" in source
    assert (
        '"windSpeedMps: " + number_text(value.wind_speed_mps) + " is above the maximum 60"'
        in source
    )
    assert '" is below the minimum 0"' in source
    assert "static const std::regex kPattern" in source
    assert "std::regex_match(value.id, kPattern)" in source
    assert "value.id.size() > 64" in source
    assert 'json.find("windSpeedMps")' in source
    assert "return Error{ErrorCode::UnknownKind" in source
    assert "ErrorCode::InvalidPayload" in source


def test_deterministic() -> None:
    schema = load_schema(REAL_SCHEMA)
    assert emit_cpp(schema, OUT) == emit_cpp(schema, OUT)


ENUM_FIELDS = """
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
min = -3
max = 5000000000
default = 1
example = 2
"""


def test_enum_and_int_fields(valid_toml: str, load_text: Callable[[str], Schema]) -> None:
    text = valid_toml.replace("[sections.weather]", ENUM_FIELDS + "\n[sections.weather]", 1)
    files = emit_cpp(load_text(text), OUT)
    header, source = files[HPP], files[CPP]
    assert "enum class MapMode {" in header
    assert "  Calm," in header
    assert "  Storm," in header
    assert "std::string_view to_string(MapMode value);" in header
    assert "bool from_string(std::string_view text, MapMode& value);" in header
    assert "  MapMode mode = MapMode::Calm;" in header
    assert "  std::int64_t count = 1;" in header
    assert "#include <cstdint>" in header
    assert 'case MapMode::Storm:\n      return "storm";' in source
    assert "5000000000LL" in source
    assert (
        'errors.push_back("count: " + std::to_string(value.count) + " is below the minimum -3");'
        in source
    )
    assert "from_string(field.get<std::string>(), result.mode)" in source


def test_cpp_string_escaping() -> None:
    assert cpp_string('a"b\\c\n\t\r') == '"a\\"b\\\\c\\n\\t\\r"'
    assert cpp_string("\x01é") == '"\\001\\303\\251"'


def test_uses_result_ok_not_has_value() -> None:
    source = emit_cpp(load_schema(REAL_SCHEMA), OUT)[CPP]
    assert "!parsed.ok()" in source
    assert "has_value" not in source


def test_decode_modes() -> None:
    files = emit_cpp(load_schema(REAL_SCHEMA), OUT)
    header, source = files[HPP], files[CPP]
    assert "enum class Decode { Strict, Lenient };" in header
    assert (
        "Result<WeatherSettings> weather_settings_from_json("
        "const nlohmann::json& json, Decode mode = Decode::Strict);"
    ) in header
    assert "Result<Settings> settings_from_json(const nlohmann::json& json, Decode mode" in header
    assert "const nlohmann::json& payload, Decode mode = Decode::Strict);" in header
    assert "if (mode == Decode::Strict) {" in source
    assert "weather_settings_from_json(*it, mode)" in source
    assert "weather_settings_from_json(payload, mode)" in source
    assert "mode == Decode::Strict && (!payload.is_object() || !payload.empty())" in source


def test_pattern_is_skipped_when_the_string_is_too_long() -> None:
    source = emit_cpp(load_schema(REAL_SCHEMA), OUT)[CPP]
    assert (
        'errors.push_back("id: longer than 64 bytes");\n  } else {\n    {\n'
        "      static const std::regex kPattern"
    ) in source
