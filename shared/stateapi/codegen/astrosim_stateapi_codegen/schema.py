"""Loading and validation of the state API schema (``kinds.toml``)."""

import math
import pathlib
import re
import tomllib
from dataclasses import dataclass, replace
from typing import Any, Literal, cast

from astrosim_stateapi_codegen.hashing import schema_hash

FieldType = Literal["bool", "int", "float", "string", "enum"]
Scalar = bool | int | float | str

_FIELD_TYPES: tuple[str, ...] = ("bool", "int", "float", "string", "enum")
_NAME = re.compile(r"^[a-z][a-z0-9_]*$")
_KIND_NAME = re.compile(r"^[a-z][a-z0-9_]*(\.[a-z][a-z0-9_]*)+$")
_PROTOCOL = re.compile(r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$")
_TOP_KEYS = frozenset({"protocol", "sections", "kinds"})
_SECTION_KEYS = frozenset({"description", "fields"})
_FIELD_KEYS = frozenset(
    {
        "name",
        "type",
        "description",
        "default",
        "example",
        "unit",
        "min",
        "max",
        "pattern",
        "max_len",
        "values",
    }
)
_KIND_KEYS = frozenset({"name", "description", "replaces", "action"})


class SchemaError(ValueError):
    """The schema is invalid; the message names the offending TOML path."""


@dataclass(frozen=True)
class Field:
    """One typed setting inside a section."""

    name: str
    type: FieldType
    description: str
    default: Scalar
    example: Scalar
    unit: str | None
    min: int | float | None
    max: int | float | None
    pattern: str | None
    max_len: int | None
    values: tuple[str, ...]


@dataclass(frozen=True)
class Section:
    """A group of fields that is replaced as a unit."""

    name: str
    description: str
    fields: tuple[Field, ...]


@dataclass(frozen=True)
class Kind:
    """A message kind: replaces one section, or triggers an action."""

    name: str
    description: str
    replaces: str | None
    action: Literal["reload"] | None


@dataclass(frozen=True)
class Schema:
    """The validated schema."""

    protocol: str
    major: int
    minor: int
    sections: tuple[Section, ...]
    kinds: tuple[Kind, ...]
    schema_hash: str


def _fail(path: str, message: str) -> SchemaError:
    return SchemaError(f"{path}: {message}")


def _join(path: str, key: str) -> str:
    return f"{path}.{key}" if path else key


def _table(value: object, path: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        raise _fail(path, "must be a table")
    return cast("dict[str, Any]", value)


def _check_keys(table: dict[str, Any], allowed: frozenset[str], path: str) -> None:
    for key in sorted(table):
        if key not in allowed:
            raise _fail(_join(path, key), "unknown key")


def _text(table: dict[str, Any], key: str, path: str) -> str:
    value = table.get(key)
    if not isinstance(value, str) or not value.strip():
        raise _fail(_join(path, key), "must be a non-empty string")
    return value


def _optional_text(table: dict[str, Any], key: str, path: str) -> str | None:
    if key not in table:
        return None
    return _text(table, key, path)


def _is_int(value: object) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _is_number(value: object) -> bool:
    return isinstance(value, float) or _is_int(value)


def _parse_protocol(raw: dict[str, Any]) -> tuple[str, int, int]:
    protocol = raw.get("protocol")
    match = _PROTOCOL.match(protocol) if isinstance(protocol, str) else None
    if match is None or not isinstance(protocol, str):
        raise _fail("protocol", 'must be a string like "1.0"')
    return protocol, int(match.group(1)), int(match.group(2))


def _bound(table: dict[str, Any], key: str, ftype: str, path: str) -> int | float | None:
    if key not in table:
        return None
    where = _join(path, key)
    if ftype not in ("int", "float"):
        raise _fail(where, "is only allowed on int and float fields")
    value = table[key]
    if not _is_number(value):
        raise _fail(where, "must be a number")
    if isinstance(value, float) and not math.isfinite(value):
        raise _fail(where, "must be finite")
    if ftype == "int":
        if not _is_int(value):
            raise _fail(where, "must be an integer for an int field")
        return int(value)
    return float(value)


def _parse_values(table: dict[str, Any], ftype: str, path: str) -> tuple[str, ...]:
    where = _join(path, "values")
    if ftype != "enum":
        if "values" in table:
            raise _fail(where, "is only allowed on enum fields")
        return ()
    values = table.get("values")
    if not isinstance(values, list) or not values:
        raise _fail(where, "must be a non-empty list of strings")
    for index, item in enumerate(values):
        if not isinstance(item, str) or not _NAME.match(item):
            raise _fail(f"{where}[{index}]", "must be a lower snake_case string")
    if len(set(values)) != len(values):
        raise _fail(where, "must not repeat a value")
    return tuple(values)


def _check_number(value: object, field: Field, path: str) -> int | float:
    if field.type == "int" and not _is_int(value):
        raise _fail(path, "must be an integer")
    if field.type == "float" and not _is_number(value):
        raise _fail(path, "must be a number")
    assert isinstance(value, int | float)  # noqa: S101  # narrowed by the checks above
    number: int | float = float(value) if field.type == "float" else value
    if not math.isfinite(number):
        raise _fail(path, "must be finite")
    if field.min is not None and number < field.min:
        raise _fail(path, f"must be >= min ({field.min})")
    if field.max is not None and number > field.max:
        raise _fail(path, f"must be <= max ({field.max})")
    return number


def _check_value(value: object, field: Field, path: str) -> Scalar:
    """Check that ``value`` satisfies the field's type and constraints; return it normalised."""
    if field.type == "bool":
        if not isinstance(value, bool):
            raise _fail(path, "must be a bool")
        return value
    if field.type in ("int", "float"):
        return _check_number(value, field, path)
    if not isinstance(value, str):
        raise _fail(path, "must be a string")
    if field.type == "enum":
        if value not in field.values:
            raise _fail(path, f"must be one of {list(field.values)}")
        return value
    if field.max_len is not None and len(value) > field.max_len:
        raise _fail(path, f"must be at most max_len ({field.max_len}) characters")
    if field.pattern is not None and re.search(field.pattern, value) is None:
        raise _fail(path, f"must match pattern {field.pattern!r}")
    return value


def _parse_string_constraints(
    table: dict[str, Any], ftype: str, path: str
) -> tuple[str | None, int | None]:
    pattern_path = _join(path, "pattern")
    len_path = _join(path, "max_len")
    if ftype != "string":
        for key in ("pattern", "max_len"):
            if key in table:
                raise _fail(_join(path, key), "is only allowed on string fields")
        return None, None
    pattern = None
    if "pattern" in table:
        pattern = _text(table, "pattern", path)
        try:
            re.compile(pattern)
        except re.error as err:
            raise _fail(pattern_path, f"is not a valid regular expression ({err})") from err
    max_len = table.get("max_len")
    if max_len is None:
        raise _fail(len_path, "is required on string fields")
    if not _is_int(max_len) or max_len < 1:
        raise _fail(len_path, "must be a positive integer")
    return pattern, int(max_len)


def _parse_field(raw: object, path: str) -> Field:
    table = _table(raw, path)
    _check_keys(table, _FIELD_KEYS, path)
    name = _text(table, "name", path)
    if not _NAME.match(name):
        raise _fail(_join(path, "name"), "must be lower snake_case")
    ftype = table.get("type")
    if not isinstance(ftype, str) or ftype not in _FIELD_TYPES:
        raise _fail(_join(path, "type"), f"must be one of {list(_FIELD_TYPES)}")
    description = _text(table, "description", path)
    lower = _bound(table, "min", ftype, path)
    upper = _bound(table, "max", ftype, path)
    if lower is not None and upper is not None and lower > upper:
        raise _fail(_join(path, "min"), "must not exceed max")
    pattern, max_len = _parse_string_constraints(table, ftype, path)
    values = _parse_values(table, ftype, path)
    for key in ("default", "example"):
        if key not in table:
            raise _fail(_join(path, key), "is required")
    draft = Field(
        name=name,
        type=cast("FieldType", ftype),
        description=description,
        default="",
        example="",
        unit=_optional_text(table, "unit", path),
        min=lower,
        max=upper,
        pattern=pattern,
        max_len=max_len,
        values=values,
    )
    default = _check_value(table["default"], draft, _join(path, "default"))
    example = _check_value(table["example"], draft, _join(path, "example"))
    return replace(draft, default=default, example=example)


def _parse_section(name: str, raw: object, path: str) -> Section:
    if not _NAME.match(name):
        raise _fail(path, "section name must be lower snake_case")
    table = _table(raw, path)
    _check_keys(table, _SECTION_KEYS, path)
    description = _text(table, "description", path)
    raw_fields = table.get("fields")
    fields_path = _join(path, "fields")
    if not isinstance(raw_fields, list) or not raw_fields:
        raise _fail(fields_path, "must be a non-empty array of tables")
    fields: list[Field] = []
    seen: set[str] = set()
    for index, item in enumerate(raw_fields):
        field = _parse_field(item, f"{fields_path}[{index}]")
        if field.name in seen:
            raise _fail(f"{fields_path}[{index}].name", f"duplicate field name {field.name!r}")
        seen.add(field.name)
        fields.append(field)
    return Section(name=name, description=description, fields=tuple(fields))


def _parse_kind(raw: object, path: str, section_names: frozenset[str]) -> Kind:
    table = _table(raw, path)
    _check_keys(table, _KIND_KEYS, path)
    name = _text(table, "name", path)
    if not _KIND_NAME.match(name):
        raise _fail(_join(path, "name"), 'must look like "section.verb" in lower snake_case')
    description = _text(table, "description", path)
    replaces = _optional_text(table, "replaces", path)
    action = table.get("action")
    if (replaces is None) == (action is None):
        raise _fail(path, "needs exactly one of replaces or action")
    if replaces is not None and replaces not in section_names:
        raise _fail(_join(path, "replaces"), f"must name a section, one of {sorted(section_names)}")
    if action is not None and action != "reload":
        raise _fail(_join(path, "action"), 'must be "reload"')
    return Kind(
        name=name,
        description=description,
        replaces=replaces,
        action="reload" if action is not None else None,
    )


def _parse(raw: dict[str, Any]) -> Schema:
    _check_keys(raw, _TOP_KEYS, "")
    protocol, major, minor = _parse_protocol(raw)
    raw_sections = _table(raw.get("sections"), "sections")
    sections = tuple(
        sorted(
            (_parse_section(n, s, f"sections.{n}") for n, s in raw_sections.items()),
            key=lambda s: s.name,
        )
    )
    if not sections:
        raise _fail("sections", "must declare at least one section")
    raw_kinds = raw.get("kinds")
    if not isinstance(raw_kinds, list) or not raw_kinds:
        raise _fail("kinds", "must be a non-empty array of tables")
    names = frozenset(s.name for s in sections)
    kinds: list[Kind] = []
    for index, item in enumerate(raw_kinds):
        kind = _parse_kind(item, f"kinds[{index}]", names)
        if any(kind.name == other.name for other in kinds):
            raise _fail(f"kinds[{index}].name", f"duplicate kind {kind.name!r}")
        kinds.append(kind)
    return Schema(
        protocol=protocol,
        major=major,
        minor=minor,
        sections=sections,
        kinds=tuple(sorted(kinds, key=lambda k: k.name)),
        schema_hash=schema_hash(raw),
    )


def load_schema(path: pathlib.Path) -> Schema:
    """Read, validate and hash the schema at ``path``.

    Raises:
        SchemaError: The file cannot be read or parsed, or breaks a schema rule. The message
            names the offending TOML path.
    """
    try:
        raw = tomllib.loads(path.read_text(encoding="utf-8"))
    except OSError as err:
        raise SchemaError(f"{path}: cannot read ({err})") from err
    except tomllib.TOMLDecodeError as err:
        raise SchemaError(f"{path}: invalid TOML ({err})") from err
    return _parse(raw)
