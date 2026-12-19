"""Golden JSON files shared by the C++, Go and Godot test suites."""

import json
from pathlib import Path

from astrosim_stateapi_codegen.naming import camel
from astrosim_stateapi_codegen.schema import Scalar, Schema, Section

_SOURCE = "golden"


def _dump(value: object) -> str:
    return json.dumps(value, indent=2, sort_keys=True) + "\n"


def _settings(section: Section, *, example: bool) -> dict[str, Scalar]:
    return {camel(f.name): (f.example if example else f.default) for f in section.fields}


def emit_testdata(schema: Schema, out_dir: Path) -> dict[Path, str]:
    """Return the golden snapshot plus a request and a change event per kind."""
    sections = {s.name: s for s in schema.sections}
    files: dict[Path, str] = {
        out_dir
        / "snapshot.json": _dump(
            {
                "protocol": schema.protocol,
                "schemaHash": schema.schema_hash,
                "epoch": "golden-epoch",
                "revision": 0,
                "settings": {camel(s.name): _settings(s, example=False) for s in schema.sections},
            }
        )
    }
    for kind in schema.kinds:
        payload = _settings(sections[kind.replaces], example=True) if kind.replaces else {}
        files[out_dir / f"request.{kind.name}.json"] = _dump(
            {"kind": kind.name, "source": _SOURCE, "baseRevision": 7, "payload": payload}
        )
        files[out_dir / f"event.change.{kind.name}.json"] = _dump(
            {"revision": 8, "kind": kind.name, "source": _SOURCE, "payload": payload}
        )
    return files
