"""The generated kinds and fields tables inside ``STATE_API.md``."""

from pathlib import Path

from astrosim_stateapi_codegen.naming import camel, kind_ident
from astrosim_stateapi_codegen.schema import Field, Kind, Scalar, Schema, Section

BEGIN = "<!-- BEGIN GENERATED: kinds -->"
END = "<!-- END GENERATED: kinds -->"


class DocsError(ValueError):
    """The documentation file cannot be read or does not contain exactly one generated block."""


def _cell(text: str) -> str:
    return text.replace("|", "\\|")


def _scalar(value: Scalar) -> str:
    """Render a default as it appears on the wire."""
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, str):
        return f'"{value}"'
    return repr(value)


def _constraint(field: Field) -> str:
    if field.type == "enum":
        return "one of " + ", ".join(f"`{value}`" for value in field.values)
    if field.type == "string":
        parts = [f"pattern `{field.pattern}`"] if field.pattern is not None else []
        parts.append(f"at most {field.max_len} bytes")
        return _cell(", ".join(parts))
    if field.min is not None and field.max is not None:
        return f"{field.min} to {field.max}"
    if field.min is not None:
        return f"at least {field.min}"
    if field.max is not None:
        return f"at most {field.max}"
    return ""


def _field_row(field: Field) -> str:
    cells = (
        f"`{camel(field.name)}`",
        field.type,
        _cell(field.unit or ""),
        f"`{_cell(_scalar(field.default))}`",
        _constraint(field),
        _cell(field.description),
    )
    return "|" + "".join(f" {cell} |" if cell else " |" for cell in cells)


def _godot_members(kind: Kind) -> tuple[str, str]:
    """The ``AstroSimStateLink`` method and signal of ``kind``, as written in the Godot docs."""
    method = f"request_{kind_ident(kind.name)}"
    if kind.replaces:
        return (
            f"`{method}({kind.replaces})`",
            f"`{kind.replaces}_changed({kind.replaces}, revision, source)`",
        )
    return f"`{method}()`", "`state_reloaded(settings)`" if kind.action == "reload" else ""


def _kind_row(kind: Kind) -> str:
    effect = f"replaces `{kind.replaces}`" if kind.replaces else f"action `{kind.action}`"
    method, signal = _godot_members(kind)
    cells = (f"`{kind.name}`", effect, method, signal, _cell(kind.description))
    return "|" + "".join(f" {cell} |" if cell else " |" for cell in cells)


def _section_lines(section: Section) -> list[str]:
    lines = [
        f"#### Section `{section.name}`",
        "",
        f"{section.description} Key `{camel(section.name)}` in `settings`; "
        f"Godot class `{section.godot_class}`.",
        "",
        "| JSON name | Type | Unit | Default | Range or pattern | Description |",
        "|-|-|-|-|-|-|",
    ]
    lines.extend(_field_row(field) for field in section.fields)
    lines.append("")
    return lines


def _block(schema: Schema) -> str:
    lines = [
        BEGIN,
        "<!-- Generated from schema/kinds.toml by codegen/generate.py. Do not edit by hand. -->",
        "",
        f"Protocol `{schema.protocol}`, schema hash `{schema.schema_hash}`.",
        "",
        "### Kinds",
        "",
        "| Kind | Replaces or action | Godot method | Godot signal | Description |",
        "|-|-|-|-|-|",
    ]
    lines.extend(_kind_row(kind) for kind in schema.kinds)
    lines += ["", "### Settings sections", ""]
    for section in schema.sections:
        lines.extend(_section_lines(section))
    lines.append(END)
    return "\n".join(lines)


def _split(text: str, path: Path) -> tuple[str, str]:
    """Return the text before the BEGIN marker and after the END marker."""
    for marker in (BEGIN, END):
        if text.count(marker) > 1:
            raise DocsError(f"{path}: more than one {marker}")
        if marker not in text:
            raise DocsError(f"{path}: missing {marker}")
    head, _, rest = text.partition(BEGIN)
    if END not in rest:
        raise DocsError(f"{path}: {END} comes before {BEGIN}")
    return head, rest.partition(END)[2]


def emit_docs(schema: Schema, docs_path: Path) -> dict[Path, str]:
    """Return ``docs_path`` with the generated block rebuilt from the schema.

    Raises:
        DocsError: The file cannot be read, or lacks exactly one BEGIN and one END marker in order.
    """
    try:
        text = docs_path.read_text(encoding="utf-8")
    except OSError as err:
        raise DocsError(f"{docs_path}: cannot read ({err})") from err
    head, tail = _split(text, docs_path)
    return {docs_path: head + _block(schema) + tail}
