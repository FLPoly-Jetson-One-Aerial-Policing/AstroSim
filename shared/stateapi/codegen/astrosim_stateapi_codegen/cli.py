"""Command line interface: validate the schema and run the registered emitters."""

import argparse
import sys
from collections.abc import Callable, Sequence
from pathlib import Path

from astrosim_stateapi_codegen.emit_cpp import emit_cpp
from astrosim_stateapi_codegen.emit_docs import DocsError, emit_docs
from astrosim_stateapi_codegen.emit_go import emit_go
from astrosim_stateapi_codegen.emit_godot import emit_godot
from astrosim_stateapi_codegen.emit_testdata import emit_testdata
from astrosim_stateapi_codegen.schema import Schema, SchemaError, load_schema

Emitter = Callable[[Schema, Path], dict[Path, str]]

# Output option name -> emitter. An emitter returns {output path: file text}; this module
# does the writing and the --check comparison. Later tasks add theirs here.
EMITTERS: dict[str, Emitter] = {
    "cpp_out": emit_cpp,
    "docs": emit_docs,
    "godot_out": emit_godot,
    "go_out": emit_go,
    "testdata_out": emit_testdata,
}

_OUTPUT_OPTIONS: tuple[tuple[str, str], ...] = (
    ("cpp_out", "directory for the generated C++"),
    ("godot_out", "directory for the generated Godot extension sources"),
    ("go_out", "file for the generated Go"),
    ("docs", "markdown file whose generated block is rewritten"),
    ("testdata_out", "directory for the golden JSON files"),
)


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="generate.py", description=__doc__)
    parser.add_argument("--schema", type=Path, required=True, help="path to kinds.toml")
    for dest, text in _OUTPUT_OPTIONS:
        parser.add_argument(f"--{dest.replace('_', '-')}", dest=dest, type=Path, help=text)
    parser.add_argument(
        "--check",
        action="store_true",
        help="write nothing; exit 1 listing every output that differs",
    )
    return parser


def _differs(path: Path, text: str) -> bool:
    return not path.is_file() or path.read_bytes() != text.encode("utf-8")


def main(argv: Sequence[str] | None = None) -> int:
    """Run the generator and return the process exit code.

    Returns:
        0 on success, 1 when ``--check`` finds a stale output, 2 for a schema or docs error or when
        two emitters write the same path.
    """
    args = _parser().parse_args(argv)
    try:
        schema = load_schema(args.schema)
    except SchemaError as err:
        sys.stderr.write(f"error: {err}\n")
        return 2
    outputs: dict[Path, str] = {}
    for name, emitter in EMITTERS.items():
        target: Path | None = getattr(args, name)
        if target is not None:
            try:
                emitted = emitter(schema, target)
            except DocsError as err:
                sys.stderr.write(f"error: {err}\n")
                return 2
            for path, text in emitted.items():
                if path in outputs:
                    sys.stderr.write(f"error: more than one emitter writes {path}\n")
                    return 2
                outputs[path] = text
    if args.check:
        stale = [path for path, text in sorted(outputs.items()) if _differs(path, text)]
        for path in stale:
            sys.stderr.write(f"out of date: {path}\n")
        return 1 if stale else 0
    for path, text in outputs.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode("utf-8"))
    return 0
