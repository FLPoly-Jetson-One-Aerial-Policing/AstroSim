import pathlib
from collections.abc import Callable

import pytest
from conftest import REAL_SCHEMA

from astrosim_stateapi_codegen import cli
from astrosim_stateapi_codegen.emit_docs import BEGIN, END, DocsError, emit_docs
from astrosim_stateapi_codegen.schema import Schema, load_schema

PAGE = f"intro text\n\n{BEGIN}\nstale\n{END}\n\noutro text\n"


def _emit(page: str, tmp_path: pathlib.Path, schema: Schema | None = None) -> str:
    target = tmp_path / "STATE_API.md"
    target.write_text(page, encoding="utf-8")
    files = emit_docs(schema or load_schema(REAL_SCHEMA), target)
    assert list(files) == [target]
    return files[target]


def test_block_is_replaced_and_the_rest_is_untouched(tmp_path: pathlib.Path) -> None:
    text = _emit(PAGE, tmp_path)
    assert text.startswith(f"intro text\n\n{BEGIN}\n")
    assert text.endswith(f"\n{END}\n\noutro text\n")
    assert "stale" not in text


def test_kinds_table(tmp_path: pathlib.Path) -> None:
    text = _emit(PAGE, tmp_path)
    assert "| Kind | Replaces or action | Godot method | Godot signal | Description |" in text
    assert (
        "| `map.set` | replaces `map` | `request_map_set(map)` "
        "| `map_changed(map, revision, source)` | Replace the map settings. |"
    ) in text
    assert (
        "| `state.reload` | action `reload` | `request_state_reload()` "
        "| `state_reloaded(settings)` |"
    ) in text
    assert text.index("`map.set`") < text.index("`state.reload`") < text.index("`weather.set`")


def test_fields_tables(tmp_path: pathlib.Path) -> None:
    text = _emit(PAGE, tmp_path)
    assert "| JSON name | Type | Unit | Default | Range or pattern | Description |" in text
    assert "| `windSpeedMps` | float | m/s | `0.0` | 0.0 to 60.0 | Mean wind speed. |" in text
    assert (
        '| `id` | string | | `"default"` | pattern `^[a-z0-9_-]+$`, at most 64 bytes '
        "| Identifier of the map to load. |" in text
    )
    assert "Key `weather` in `settings`; Godot class `AstroSimWeather`." in text
    schema = load_schema(REAL_SCHEMA)
    assert f"`{schema.protocol}`" in text
    assert f"`{schema.schema_hash}`" in text


def test_every_field_type_renders(
    tmp_path: pathlib.Path, load_text: Callable[[str], Schema], valid_toml: str
) -> None:
    extra = """
[sections.misc]
description = "Misc."
godot_class = "AstroSimMisc"

[[sections.misc.fields]]
name = "armed"
type = "bool"
description = "Pipe | inside."
default = false
example = true

[[sections.misc.fields]]
name = "count"
type = "int"
description = "Count."
min = 1
default = 1
example = 2

[[sections.misc.fields]]
name = "level"
type = "int"
description = "Level."
max = 9
default = 1
example = 2

[[sections.misc.fields]]
name = "mode"
type = "enum"
description = "Mode."
values = ["fast", "slow"]
default = "fast"
example = "slow"

[[sections.misc.fields]]
name = "label"
type = "string"
description = "Label."
max_len = 8
default = "a"
example = "b"
"""
    text = _emit(PAGE, tmp_path, load_text(valid_toml + extra))
    assert "| `armed` | bool | | `false` | | Pipe \\| inside. |" in text
    assert "| `count` | int | | `1` | at least 1 | Count. |" in text
    assert "| `level` | int | | `1` | at most 9 | Level. |" in text
    assert '| `mode` | enum | | `"fast"` | one of `fast`, `slow` | Mode. |' in text
    assert '| `label` | string | | `"a"` | at most 8 bytes | Label. |' in text


@pytest.mark.parametrize(
    ("page", "message"),
    [
        ("no markers\n", "BEGIN"),
        (f"{BEGIN}\nx\n", "END"),
        (f"{END}\nx\n{BEGIN}\n", "before"),
        (f"{BEGIN}\n{BEGIN}\n{END}\n", "more than one"),
        (f"{BEGIN}\n{END}\n{END}\n", "more than one"),
    ],
)
def test_marker_errors(tmp_path: pathlib.Path, page: str, message: str) -> None:
    with pytest.raises(DocsError, match=message):
        _emit(page, tmp_path)


def test_missing_file_is_an_error(tmp_path: pathlib.Path) -> None:
    with pytest.raises(DocsError, match="cannot read"):
        emit_docs(load_schema(REAL_SCHEMA), tmp_path / "nope.md")


def test_deterministic_and_idempotent(tmp_path: pathlib.Path) -> None:
    first = _emit(PAGE, tmp_path)
    assert _emit(PAGE, tmp_path) == first
    assert _emit(first, tmp_path) == first
    assert first.endswith("\n")
    assert "\r" not in first


def test_registered_and_cli_reports_marker_errors(
    tmp_path: pathlib.Path,
    capsys: pytest.CaptureFixture[str],
    write_schema: Callable[[str], pathlib.Path],
    valid_toml: str,
) -> None:
    assert cli.EMITTERS["docs"] is emit_docs
    page = tmp_path / "page.md"
    page.write_text("no markers\n", encoding="utf-8")
    assert cli.main(["--schema", str(write_schema(valid_toml)), "--docs", str(page)]) == 2
    assert "BEGIN" in capsys.readouterr().err
    page.write_text(PAGE, encoding="utf-8")
    assert cli.main(["--schema", str(write_schema(valid_toml)), "--docs", str(page)]) == 0
    assert "`map.set`" in page.read_text(encoding="utf-8")
