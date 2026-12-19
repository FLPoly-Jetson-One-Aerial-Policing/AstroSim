import json
import pathlib

from conftest import REAL_SCHEMA

from astrosim_stateapi_codegen import cli
from astrosim_stateapi_codegen.emit_testdata import emit_testdata
from astrosim_stateapi_codegen.schema import load_schema

OUT = pathlib.Path("out")


def test_file_set() -> None:
    files = emit_testdata(load_schema(REAL_SCHEMA), OUT)
    assert sorted(path.name for path in files) == [
        "event.change.map.set.json",
        "event.change.state.reload.json",
        "event.change.weather.set.json",
        "request.map.set.json",
        "request.state.reload.json",
        "request.weather.set.json",
        "snapshot.json",
    ]
    assert all(path.parent == OUT for path in files)


def test_request_weather_set_exact() -> None:
    files = emit_testdata(load_schema(REAL_SCHEMA), OUT)
    assert files[OUT / "request.weather.set.json"] == (
        "{\n"
        '  "baseRevision": 7,\n'
        '  "kind": "weather.set",\n'
        '  "payload": {\n'
        '    "gustSpeedMps": 12.0,\n'
        '    "windFromDeg": 270.0,\n'
        '    "windSpeedMps": 7.5\n'
        "  },\n"
        '  "source": "golden"\n'
        "}\n"
    )


def test_event_and_reload_and_snapshot() -> None:
    schema = load_schema(REAL_SCHEMA)
    files = emit_testdata(schema, OUT)
    event = json.loads(files[OUT / "event.change.map.set.json"])
    assert event == {
        "revision": 8,
        "kind": "map.set",
        "source": "golden",
        "payload": {"id": "campus"},
    }
    reload_request = json.loads(files[OUT / "request.state.reload.json"])
    assert reload_request["payload"] == {}
    snapshot = json.loads(files[OUT / "snapshot.json"])
    assert snapshot == {
        "protocol": "1.0",
        "schemaHash": schema.schema_hash,
        "epoch": "golden-epoch",
        "revision": 0,
        "settings": {
            "map": {"id": "default"},
            "weather": {"gustSpeedMps": 0.0, "windFromDeg": 0.0, "windSpeedMps": 0.0},
        },
    }


def test_registered_and_deterministic() -> None:
    assert cli.EMITTERS["testdata_out"] is emit_testdata
    schema = load_schema(REAL_SCHEMA)
    assert emit_testdata(schema, OUT) == emit_testdata(schema, OUT)
    assert all(text.endswith("}\n") for text in emit_testdata(schema, OUT).values())
