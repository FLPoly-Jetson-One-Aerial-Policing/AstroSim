import pathlib
from collections.abc import Callable

import pytest

from astrosim_stateapi_codegen.schema import Schema, load_schema

REAL_SCHEMA = pathlib.Path(__file__).resolve().parents[2] / "schema" / "kinds.toml"

VALID = """\
protocol = "1.0"

[sections.map]
description = "Map."
godot_class = "AstroSimMapSettings"

[[sections.map.fields]]
name = "id"
type = "string"
description = "Map id."
default = "default"
example = "campus"
pattern = "^[a-z0-9_-]+$"
max_len = 64

[sections.weather]
description = "Weather."
godot_class = "AstroSimWeather"

[[sections.weather.fields]]
name = "wind_speed_mps"
type = "float"
description = "Wind speed."
unit = "m/s"
min = 0
max = 60
default = 0.0
example = 7.5

[[sections.weather.fields]]
name = "wind_from_deg"
type = "float"
description = "Wind direction."
unit = "deg"
min = 0
max = 360
default = 0.0
example = 270.0

[[kinds]]
name = "map.set"
description = "Set the map."
replaces = "map"

[[kinds]]
name = "weather.set"
description = "Set the weather."
replaces = "weather"

[[kinds]]
name = "state.reload"
description = "Reload."
action = "reload"
"""


@pytest.fixture
def valid_toml() -> str:
    return VALID


@pytest.fixture
def write_schema(tmp_path: pathlib.Path) -> Callable[[str], pathlib.Path]:
    def write(text: str) -> pathlib.Path:
        path = tmp_path / "kinds.toml"
        path.write_text(text, encoding="utf-8")
        return path

    return write


@pytest.fixture
def load_text(write_schema: Callable[[str], pathlib.Path]) -> Callable[[str], Schema]:
    def load(text: str) -> Schema:
        return load_schema(write_schema(text))

    return load


def mutate(text: str, old: str, new: str) -> str:
    """Replace ``old`` with ``new`` in ``text``, failing loudly if ``old`` is absent."""
    assert old in text, old
    return text.replace(old, new, 1)
