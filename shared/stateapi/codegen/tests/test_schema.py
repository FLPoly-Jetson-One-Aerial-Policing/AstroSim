import pathlib
from collections.abc import Callable

import pytest
from conftest import REAL_SCHEMA, mutate

from astrosim_stateapi_codegen.schema import Schema, SchemaError, load_schema

Loader = Callable[[str], Schema]


def test_loads_real_schema() -> None:
    schema = load_schema(REAL_SCHEMA)
    assert (schema.major, schema.minor) == (1, 0)
    assert tuple(s.name for s in schema.sections) == ("map", "weather")
    assert tuple(k.name for k in schema.kinds) == ("map.set", "state.reload", "weather.set")
    weather = schema.sections[1]
    assert [f.name for f in weather.fields] == ["wind_speed_mps", "wind_from_deg", "gust_speed_mps"]


def test_loads_valid_values(valid_toml: str, load_text: Loader) -> None:
    schema = load_text(valid_toml)
    wind = schema.sections[1].fields[0]
    assert (wind.min, wind.max, wind.default, wind.unit) == (0.0, 60.0, 0.0, "m/s")
    assert isinstance(wind.min, float)
    ident = schema.sections[0].fields[0]
    assert (ident.pattern, ident.max_len) == ("^[a-z0-9_-]+$", 64)
    assert schema.kinds[1].action == "reload"
    assert schema.kinds[0].replaces == "map"


@pytest.mark.parametrize(
    ("old", "new", "path"),
    [
        ('protocol = "1.0"\n', 'protocol = "1.0"\nextra = 1\n', "extra"),
        ('description = "Map."', 'description = "Map."\nextra = 1', "sections.map.extra"),
        ('unit = "deg"', 'unit = "deg"\nextra = 1', r"sections.weather.fields\[1\].extra"),
        ('replaces = "map"', 'replaces = "map"\nextra = 1', r"kinds\[0\].extra"),
    ],
)
def test_rejects_unknown_key(
    valid_toml: str, load_text: Loader, old: str, new: str, path: str
) -> None:
    with pytest.raises(SchemaError, match=path):
        load_text(mutate(valid_toml, old, new))


@pytest.mark.parametrize("bad", ['"1"', '"v1.0"', "1.0"])
def test_rejects_bad_protocol(valid_toml: str, load_text: Loader, bad: str) -> None:
    with pytest.raises(SchemaError, match="protocol"):
        load_text(mutate(valid_toml, '"1.0"', bad))


def test_rejects_bad_names(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"kinds\[0\].name"):
        load_text(mutate(valid_toml, 'name = "map.set"', 'name = "MapSet"'))
    with pytest.raises(SchemaError, match="sections.Map"):
        load_text(
            mutate(valid_toml, "[sections.map]", "[sections.Map]").replace(
                "sections.map.", "sections.Map."
            )
        )
    with pytest.raises(SchemaError, match=r"sections.weather.fields\[0\].name"):
        load_text(mutate(valid_toml, 'name = "wind_speed_mps"', 'name = "windSpeed"'))


def test_kind_needs_exactly_one_of_replaces_or_action(valid_toml: str, load_text: Loader) -> None:
    both = mutate(valid_toml, 'replaces = "map"', 'replaces = "map"\naction = "reload"')
    with pytest.raises(SchemaError, match=r"kinds\[0\]"):
        load_text(both)
    neither = mutate(valid_toml, 'replaces = "map"\n', "")
    with pytest.raises(SchemaError, match=r"kinds\[0\]"):
        load_text(neither)


def test_action_must_be_reload(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"kinds\[2\].action"):
        load_text(mutate(valid_toml, 'action = "reload"', 'action = "explode"'))


def test_replaces_must_name_a_section(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"kinds\[0\].replaces"):
        load_text(mutate(valid_toml, 'replaces = "map"', 'replaces = "nope"'))


def test_duplicate_kinds(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"kinds\[1\].name"):
        load_text(mutate(valid_toml, 'name = "weather.set"', 'name = "map.set"'))


def test_min_max_only_on_numbers(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"sections.map.fields\[0\].min"):
        load_text(mutate(valid_toml, "max_len = 64", "max_len = 64\nmin = 1"))
    with pytest.raises(SchemaError, match=r"sections.map.fields\[0\].max"):
        load_text(mutate(valid_toml, "max_len = 64", "max_len = 64\nmax = 1"))


def test_min_max_must_be_numbers_ordered_and_integral_for_int(
    valid_toml: str, load_text: Loader
) -> None:
    with pytest.raises(SchemaError, match=r"fields\[0\].min"):
        load_text(mutate(valid_toml, "min = 0", 'min = "0"'))
    with pytest.raises(SchemaError, match=r"fields\[0\].min"):
        load_text(mutate(valid_toml, "min = 0", "min = 70"))
    as_int = mutate(valid_toml, 'type = "float"', 'type = "int"')
    with pytest.raises(SchemaError, match=r"fields\[0\].default"):
        load_text(as_int)  # default 0.0 is not an integer
    int_ok = mutate(as_int, "default = 0.0", "default = 0").replace(
        "example = 7.5", "example = 7", 1
    )
    assert load_text(int_ok).sections[1].fields[0].max == 60
    with pytest.raises(SchemaError, match=r"fields\[0\].max"):
        load_text(mutate(int_ok, "max = 60", "max = 60.5"))


def test_pattern_and_max_len_only_on_strings(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"sections.weather.fields\[0\].pattern"):
        load_text(mutate(valid_toml, "max = 60", 'max = 60\npattern = "x"'))
    with pytest.raises(SchemaError, match=r"sections.weather.fields\[0\].max_len"):
        load_text(mutate(valid_toml, "max = 60", "max = 60\nmax_len = 3"))


def test_string_requires_max_len(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"sections.map.fields\[0\].max_len"):
        load_text(mutate(valid_toml, "max_len = 64\n", ""))
    with pytest.raises(SchemaError, match=r"sections.map.fields\[0\].max_len"):
        load_text(mutate(valid_toml, "max_len = 64", "max_len = 0"))


def test_pattern_must_compile(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"sections.map.fields\[0\].pattern"):
        load_text(mutate(valid_toml, 'pattern = "^[a-z0-9_-]+$"', 'pattern = "("'))


ENUM_FIELD = """
[[sections.map.fields]]
name = "mode"
type = "enum"
description = "Mode."
default = "a"
example = "b"
values = ["a", "b"]
"""


def test_enum_requires_values(valid_toml: str, load_text: Loader) -> None:
    ok = valid_toml.replace("[sections.weather]", ENUM_FIELD + "\n[sections.weather]", 1)
    assert load_text(ok).sections[0].fields[1].values == ("a", "b")
    with pytest.raises(SchemaError, match=r"sections.map.fields\[1\].values"):
        load_text(mutate(ok, 'values = ["a", "b"]\n', ""))
    with pytest.raises(SchemaError, match=r"sections.map.fields\[1\].values"):
        load_text(mutate(ok, 'values = ["a", "b"]', "values = []"))
    with pytest.raises(SchemaError, match=r"sections.map.fields\[1\].values"):
        load_text(mutate(ok, 'values = ["a", "b"]', 'values = ["a", "a"]'))
    with pytest.raises(SchemaError, match=r"sections.map.fields\[1\].values\[1\]"):
        load_text(mutate(ok, 'values = ["a", "b"]', 'values = ["a", "B"]'))
    with pytest.raises(SchemaError, match=r"sections.map.fields\[1\].default"):
        load_text(mutate(ok, 'default = "a"', 'default = "z"'))
    with pytest.raises(SchemaError, match=r"sections.map.fields\[1\].example"):
        load_text(mutate(ok, 'example = "b"', "example = 1"))


def test_values_only_on_enum(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"sections.map.fields\[0\].values"):
        load_text(mutate(valid_toml, "max_len = 64", 'max_len = 64\nvalues = ["a"]'))


@pytest.mark.parametrize(
    ("old", "new", "path"),
    [
        ("default = 0.0\nexample = 7.5", "default = 61.0\nexample = 7.5", "default"),
        ("default = 0.0\nexample = 7.5", "default = 0.0\nexample = -1.0", "example"),
        ('default = "default"', 'default = "Bad Id"', "default"),
        ('example = "campus"', 'example = "' + "a" * 65 + '"', "example"),
        ('default = "default"', "default = 5", "default"),
        ("default = 0.0\nexample = 7.5", 'default = "x"\nexample = 7.5', "default"),
        ("default = 0.0\nexample = 7.5", "default = true\nexample = 7.5", "default"),
    ],
)
def test_default_and_example_must_satisfy_constraints(
    valid_toml: str, load_text: Loader, old: str, new: str, path: str
) -> None:
    with pytest.raises(SchemaError, match=rf"fields\[\d\].{path}"):
        load_text(mutate(valid_toml, old, new))


def test_bool_for_int_and_int_for_float(valid_toml: str, load_text: Loader) -> None:
    int_field = mutate(valid_toml, 'type = "float"', 'type = "int"')
    int_field = mutate(int_field, "default = 0.0", "default = true")
    with pytest.raises(SchemaError, match=r"fields\[0\].default"):
        load_text(int_field)
    assert (
        load_text(mutate(valid_toml, "default = 0.0", "default = 3")).sections[1].fields[0].default
        == 3.0
    )


def test_bool_field(valid_toml: str, load_text: Loader) -> None:
    bool_field = """
[[sections.map.fields]]
name = "flag"
type = "bool"
description = "Flag."
default = false
example = true
"""
    ok = valid_toml.replace("[sections.weather]", bool_field + "\n[sections.weather]", 1)
    assert load_text(ok).sections[0].fields[1].example is True
    with pytest.raises(SchemaError, match=r"sections.map.fields\[1\].default"):
        load_text(mutate(ok, "default = false", "default = 0"))


def test_float_bounds_must_be_finite(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"fields\[0\].max"):
        load_text(mutate(valid_toml, "max = 60", "max = inf"))
    with pytest.raises(SchemaError, match=r"fields\[0\].min"):
        load_text(mutate(valid_toml, "min = 0", "min = nan"))


def test_non_finite_default_is_rejected(valid_toml: str, load_text: Loader) -> None:
    no_bounds = mutate(valid_toml, "min = 0\nmax = 60\ndefault = 0.0", "default = nan")
    with pytest.raises(SchemaError, match=r"fields\[0\].default"):
        load_text(no_bounds)


def test_duplicate_field_names(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"sections.weather.fields\[1\].name"):
        load_text(mutate(valid_toml, 'name = "wind_from_deg"', 'name = "wind_speed_mps"'))


def test_missing_required_things(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"fields\[0\].default"):
        load_text(mutate(valid_toml, 'default = "default"\n', ""))
    with pytest.raises(SchemaError, match=r"fields\[0\].type"):
        load_text(mutate(valid_toml, 'type = "string"', 'type = "blob"'))
    with pytest.raises(SchemaError, match=r"sections.map.description"):
        load_text(mutate(valid_toml, 'description = "Map."', 'description = ""'))
    with pytest.raises(SchemaError, match=r"sections.map.fields"):
        load_text(valid_toml.replace("[[sections.map.fields]]", "[sections.map.fields]", 1))
    with pytest.raises(SchemaError, match="kinds"):
        load_text(valid_toml.split("[[kinds]]")[0])
    with pytest.raises(SchemaError, match="sections"):
        load_text('protocol = "1.0"\nsections = {}\n[[kinds]]\nname = "a.b"\n')
    with pytest.raises(SchemaError, match=r"sections.map: must be a table"):
        load_text('protocol = "1.0"\n[sections]\nmap = 3\n')


def test_unreadable_or_malformed_file(tmp_path: pathlib.Path, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match="cannot read"):
        load_schema(tmp_path / "missing.toml")
    with pytest.raises(SchemaError, match="invalid TOML"):
        load_text("not = [valid")


@pytest.mark.parametrize("name", ["_a", "a_", "a__b", "a_b_"])
def test_rejects_leading_trailing_and_doubled_underscores(
    valid_toml: str, load_text: Loader, name: str
) -> None:
    with pytest.raises(SchemaError, match=r"sections.weather.fields\[0\].name"):
        load_text(mutate(valid_toml, 'name = "wind_speed_mps"', f'name = "{name}"'))
    with pytest.raises(SchemaError, match=r"kinds\[0\].name"):
        load_text(mutate(valid_toml, 'name = "map.set"', f'name = "map.{name}"'))


def test_rejects_colliding_kind_identifiers(valid_toml: str, load_text: Loader) -> None:
    # kind_ident("a_b.set") == kind_ident("a.b_set")
    extra = (
        '\n[[kinds]]\nname = "a_b.set"\ndescription = "x"\nreplaces = "map"\n'
        '\n[[kinds]]\nname = "a.b_set"\ndescription = "y"\nreplaces = "map"\n'
    )
    with pytest.raises(SchemaError, match=r"kinds\[4\].name"):
        load_text(valid_toml + extra)


def test_rejects_colliding_field_identifiers(valid_toml: str, load_text: Loader) -> None:
    # "wind_1" and "wind1" differ in snake_case but share the identifiers wind1 and Wind1.
    extra = (
        '\n[[sections.map.fields]]\nname = "wind_1"\ntype = "bool"\ndescription = "x"\n'
        "default = false\nexample = true\n"
        '\n[[sections.map.fields]]\nname = "wind1"\ntype = "bool"\ndescription = "x"\n'
        "default = false\nexample = true\n"
    )
    text = valid_toml.replace("[sections.weather]", extra + "\n[sections.weather]", 1)
    with pytest.raises(SchemaError, match=r"sections.map.fields\[2\].name"):
        load_text(text)


def test_rejects_colliding_section_identifiers(valid_toml: str, load_text: Loader) -> None:
    section = (
        '\n[sections.wind_1]\ndescription = "x"\n[[sections.wind_1.fields]]\nname = "f"\n'
        'type = "bool"\ndescription = "x"\ndefault = false\nexample = true\n'
        '\n[sections.wind1]\ndescription = "x"\n[[sections.wind1.fields]]\nname = "f"\n'
        'type = "bool"\ndescription = "x"\ndefault = false\nexample = true\n'
    )
    text = mutate(valid_toml, "[[kinds]]", section + "\n[[kinds]]")
    with pytest.raises(SchemaError, match=r"sections.wind1"):
        load_text(text)


@pytest.mark.parametrize(
    "pattern",
    [
        "[a-z]+",  # not anchored
        "^[a-z]+",
        "[a-z]+$",
        "^[a-z]+\\$",  # the final $ is escaped
        "^(a)\\1$",  # backreference
        "^(?=a)a$",  # lookahead
        "^(?<=a)b$",  # lookbehind
        "^(?P<n>a)$",  # named group
        "^(?<n>a)$",
        "^(?>a)$",  # atomic group
        "^a++$",  # possessive
        "^a*+$",
        "^a?+$",
        "^a{1,2}+$",
        "^(?i)a$",  # inline flag
        "^\\Aa$",
        "^a\\Z$",
        "^a\\z$",
        "^\\ba$",
        "^a\\B$",
        "^\\p{L}$",
        "^\\P{L}$",
        "^\\k<n>$",
        "^\\d+$",  # classes whose meaning differs between Unicode and byte engines
        "^\\D+$",
        "^\\w+$",
        "^\\W+$",
        "^\\s+$",
        "^\\S+$",
        "^[[:alpha:]]+$",  # POSIX bracket class
        "^[a[:digit:]]+$",
        "^.+$",  # . matches different things per engine
        "^a.b$",
        "^[^a]+$",  # a negated class matches a byte, a code point or a rune per engine
        "^[^\\n]+$",
        "^[a-z]\u00e9$",  # non-ASCII
        "^caf\u00e9$",
    ],
)
def test_rejects_non_portable_patterns(valid_toml: str, load_text: Loader, pattern: str) -> None:
    text = mutate(valid_toml, 'pattern = "^[a-z0-9_-]+$"', f"pattern = '{pattern}'")
    with pytest.raises(SchemaError, match=r"sections.map.fields\[0\].pattern"):
        load_text(text)


@pytest.mark.parametrize(
    ("pattern", "sample"),
    [
        ("^(?:ab|cd)+$", "abcd"),
        ("^[a-z0-9_-]{1,8}$", "a-1"),
        ("^a\\.b$", "a.b"),
        ("^[+*]+$", "+*"),
        ("^a+?$", "aa"),
        ("^a\\\\$", "a\\"),
        ("^[a-z0-9_.-]+$", "a.b"),  # . inside a class is a literal
        ("^a\\.+$", "a.."),
    ],
)
def test_accepts_portable_patterns(
    valid_toml: str, load_text: Loader, pattern: str, sample: str
) -> None:
    text = mutate(valid_toml, 'pattern = "^[a-z0-9_-]+$"', f"pattern = '{pattern}'")
    text = mutate(text, 'default = "default"', f"default = '{sample}'")
    text = mutate(text, 'example = "campus"', f"example = '{sample}'")
    assert load_text(text).sections[0].fields[0].pattern == pattern


def test_default_must_fully_match_pattern(valid_toml: str, load_text: Loader) -> None:
    text = mutate(valid_toml, 'pattern = "^[a-z0-9_-]+$"', 'pattern = "^[a-z]+$"')
    with pytest.raises(SchemaError, match=r"fields\[0\].example"):
        load_text(
            mutate(text, 'default = "default"', 'default = "abc"').replace(
                'example = "campus"', 'example = "ab\\n"', 1
            )
        )


def test_max_len_counts_utf8_bytes(valid_toml: str, load_text: Loader) -> None:
    text = mutate(valid_toml, 'pattern = "^[a-z0-9_-]+$"\n', "")
    text = mutate(text, "max_len = 64", "max_len = 3")
    text = mutate(text, 'default = "default"', 'default = "ab"')
    text = mutate(text, 'example = "campus"', 'example = "\u00e9a"')  # 3 bytes: fits
    assert load_text(text).sections[0].fields[0].example == "\u00e9a"
    over = mutate(text, 'example = "\u00e9a"', 'example = "\u00e9\u00e9"')  # 2 chars, 4 bytes
    with pytest.raises(SchemaError, match=r"fields\[0\].example.*bytes"):
        load_text(over)


ENUM_SECTION = (
    '\n[sections.{section}]\ndescription = "x"\ngodot_class = "AstroSim{klass}"\n'
    '[[sections.{section}.fields]]\nname = "{field}"\n'
    'type = "enum"\ndescription = "x"\nvalues = {values}\ndefault = "a"\nexample = "a"\n'
)


def with_section(valid_toml: str, section: str, field: str, values: str = '["a", "b"]') -> str:
    klass = section.title().replace("_", "")
    block = ENUM_SECTION.format(section=section, klass=klass, field=field, values=values)
    return mutate(valid_toml, "[[kinds]]", block + "\n[[kinds]]")


def test_rejects_enum_values_with_the_same_identifier(valid_toml: str, load_text: Loader) -> None:
    text = with_section(valid_toml, "mode", "level", '["a", "calm_1", "calm1"]')
    with pytest.raises(SchemaError, match=r"sections.mode.fields\[0\].values\[2\]"):
        load_text(text)


def test_accepts_distinct_enum_values(valid_toml: str, load_text: Loader) -> None:
    assert load_text(with_section(valid_toml, "mode", "level", '["a", "calm_1", "calm_2"]'))


ENUM_BLOCK = (
    '\n[[sections.{section}.fields]]\nname = "{field}"\ntype = "enum"\ndescription = "x"\n'
    'values = ["a"]\ndefault = "a"\nexample = "a"\n'
)


def with_field(valid_toml: str, section: str, field: str) -> str:
    block = ENUM_BLOCK.format(section=section, field=field)
    return mutate(valid_toml, "[[kinds]]", block + "\n[[kinds]]")


def test_rejects_colliding_enum_type_names(valid_toml: str, load_text: Loader) -> None:
    # Section map, field mode_x and section map_mode, field x both generate MapModeX.
    text = with_section(valid_toml, "map_mode", "x")
    text = mutate(
        text,
        "[sections.map_mode]",
        ENUM_BLOCK.format(section="map", field="mode_x") + "\n[sections.map_mode]",
    )
    with pytest.raises(SchemaError, match=r"sections\.map_mode\.fields\[0\]\.name"):
        load_text(text)


def test_rejects_enum_type_colliding_with_settings_type(valid_toml: str, load_text: Loader) -> None:
    # Section map, field settings generates MapSettings, the section's own struct.
    text = mutate(
        valid_toml,
        "[sections.weather]",
        ENUM_BLOCK.format(section="map", field="settings") + "\n[sections.weather]",
    )
    with pytest.raises(SchemaError, match=r"sections\.map\.fields\[1\]\.name"):
        load_text(text)


def test_rejects_enum_type_colliding_with_kind_type(valid_toml: str, load_text: Loader) -> None:
    # Section weather, field set generates WeatherSet, the type of the weather.set kind.
    with pytest.raises(SchemaError, match=r"sections\.weather\.fields\[2\]\.name"):
        load_text(with_field(valid_toml, "weather", "set"))


def test_accepts_distinct_enum_type_names(valid_toml: str, load_text: Loader) -> None:
    assert load_text(with_field(valid_toml, "weather", "mode"))


def test_rejects_fields_with_the_same_go_identifier(valid_toml: str, load_text: Loader) -> None:
    text = mutate(
        valid_toml,
        "[sections.weather]",
        '[[sections.map.fields]]\nname = "i_d"\ntype = "bool"\ndescription = "x"\n'
        "default = false\nexample = true\n\n[sections.weather]",
    )
    with pytest.raises(SchemaError, match=r"sections\.map\.fields\[1\]\.name"):
        load_text(text)


def test_rejects_enum_types_that_collide_only_in_go(valid_toml: str, load_text: Loader) -> None:
    # Section weather, field id is WeatherId in C++ but WeatherID in Go, as is weather_i, field d.
    text = with_section(with_field(valid_toml, "weather", "id"), "weather_i", "d")
    with pytest.raises(SchemaError, match=r"sections\.weather_i\.fields\[0\]\.name"):
        load_text(text)


@pytest.mark.parametrize(
    "bad", ["Map", "AstroSim", "AstroSimmap", "AstroSim_Map", "AstroSimMap!", "astroSimMap"]
)
def test_rejects_a_malformed_godot_class(valid_toml: str, load_text: Loader, bad: str) -> None:
    text = mutate(valid_toml, 'godot_class = "AstroSimMapSettings"', f'godot_class = "{bad}"')
    with pytest.raises(SchemaError, match=r"sections\.map\.godot_class"):
        load_text(text)


def test_requires_a_godot_class(valid_toml: str, load_text: Loader) -> None:
    text = mutate(valid_toml, 'godot_class = "AstroSimMapSettings"\n', "")
    with pytest.raises(SchemaError, match=r"sections\.map\.godot_class"):
        load_text(text)


@pytest.mark.parametrize(
    "name",
    [
        "AstroSimState",
        "AstroSimFcTelemetry",
        "AstroSimEngineLink",
        "AstroSimFcLink",
        "AstroSimAircraft",
        "AstroSimStateLink",
        "AstroSimSettings",
    ],
)
def test_rejects_a_godot_class_that_is_already_registered(
    valid_toml: str, load_text: Loader, name: str
) -> None:
    text = mutate(valid_toml, 'godot_class = "AstroSimMapSettings"', f'godot_class = "{name}"')
    with pytest.raises(SchemaError, match=r"sections\.map\.godot_class.*already a Godot class"):
        load_text(text)


def test_rejects_a_godot_class_used_twice(valid_toml: str, load_text: Loader) -> None:
    text = mutate(
        valid_toml, 'godot_class = "AstroSimWeather"', 'godot_class = "AstroSimMapSettings"'
    )
    with pytest.raises(SchemaError, match=r"sections\.weather\.godot_class.*used by section 'map'"):
        load_text(text)


def test_loads_the_godot_class(valid_toml: str, load_text: Loader) -> None:
    schema = load_text(valid_toml)
    assert [s.godot_class for s in schema.sections] == ["AstroSimMapSettings", "AstroSimWeather"]


def _rename_map_section(text: str, name: str) -> str:
    return text.replace("sections.map", f"sections.{name}").replace(
        'replaces = "map"', f'replaces = "{name}"'
    )


def test_rejects_a_section_whose_signal_is_hand_written(valid_toml: str, load_text: Loader) -> None:
    with pytest.raises(SchemaError, match=r"sections\.connection.*hand-written signal"):
        load_text(_rename_map_section(valid_toml, "connection"))


@pytest.mark.parametrize(
    "name", ["script", "resource_name", "resource_path", "resource_local_to_scene"]
)
def test_rejects_a_section_named_like_a_resource_property(
    valid_toml: str, load_text: Loader, name: str
) -> None:
    with pytest.raises(SchemaError, match=rf"sections\.{name}.*Godot Resource property"):
        load_text(_rename_map_section(valid_toml, name))


@pytest.mark.parametrize(
    "name", ["script", "resource_name", "resource_path", "resource_local_to_scene"]
)
def test_rejects_a_field_named_like_a_resource_property(
    valid_toml: str, load_text: Loader, name: str
) -> None:
    text = mutate(valid_toml, 'name = "id"', f'name = "{name}"')
    with pytest.raises(SchemaError, match=r"sections\.map\.fields\[0\]\.name.*Resource property"):
        load_text(text)


def test_the_other_signal_names_cannot_collide_with_a_section_signal(
    valid_toml: str, load_text: Loader
) -> None:
    # state_reloaded and request_finished do not end in _changed, so no section can derive them.
    assert "state" in [s.name for s in load_text(_rename_map_section(valid_toml, "state")).sections]
