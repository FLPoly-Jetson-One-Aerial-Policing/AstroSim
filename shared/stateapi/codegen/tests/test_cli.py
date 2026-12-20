import pathlib
from collections.abc import Callable

import pytest

from astrosim_stateapi_codegen import cli
from astrosim_stateapi_codegen.schema import Schema


def test_valid_schema_exits_zero(
    valid_toml: str, write_schema: Callable[[str], pathlib.Path]
) -> None:
    assert cli.main(["--schema", str(write_schema(valid_toml))]) == 0


def test_invalid_schema_exits_two_naming_the_path(
    valid_toml: str,
    write_schema: Callable[[str], pathlib.Path],
    capsys: pytest.CaptureFixture[str],
) -> None:
    path = write_schema(valid_toml + "\nbogus = 1\n")
    assert cli.main(["--schema", str(path)]) == 2
    assert "bogus" in capsys.readouterr().err


def _fake(target_file: str, text: str) -> cli.Emitter:
    def emit(_schema: Schema, out: pathlib.Path) -> dict[pathlib.Path, str]:
        return {out / target_file: text}

    return emit


def test_emitter_output_is_written(
    valid_toml: str,
    write_schema: Callable[[str], pathlib.Path],
    tmp_path: pathlib.Path,
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    monkeypatch.setitem(cli.EMITTERS, "cpp_out", _fake("sub/a.txt", "hello\n"))
    out = tmp_path / "out"
    assert cli.main(["--schema", str(write_schema(valid_toml)), "--cpp-out", str(out)]) == 0
    assert (out / "sub" / "a.txt").read_bytes() == b"hello\n"


def test_emitter_not_run_without_its_option(
    valid_toml: str,
    write_schema: Callable[[str], pathlib.Path],
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    def boom(_schema: Schema, _out: pathlib.Path) -> dict[pathlib.Path, str]:
        raise AssertionError("must not run")

    monkeypatch.setitem(cli.EMITTERS, "go_out", boom)
    assert cli.main(["--schema", str(write_schema(valid_toml))]) == 0


def test_check_reports_difference_and_writes_nothing(
    valid_toml: str,
    write_schema: Callable[[str], pathlib.Path],
    tmp_path: pathlib.Path,
    monkeypatch: pytest.MonkeyPatch,
    capsys: pytest.CaptureFixture[str],
) -> None:
    monkeypatch.setitem(cli.EMITTERS, "cpp_out", _fake("a.txt", "new\n"))
    out = tmp_path / "out"
    out.mkdir()
    (out / "a.txt").write_text("old\n", encoding="utf-8")
    args = ["--schema", str(write_schema(valid_toml)), "--cpp-out", str(out), "--check"]
    assert cli.main(args) == 1
    assert str(out / "a.txt") in capsys.readouterr().err
    assert (out / "a.txt").read_text(encoding="utf-8") == "old\n"


def test_check_flags_a_missing_file_without_creating_it(
    valid_toml: str,
    write_schema: Callable[[str], pathlib.Path],
    tmp_path: pathlib.Path,
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    monkeypatch.setitem(cli.EMITTERS, "cpp_out", _fake("a.txt", "x\n"))
    out = tmp_path / "out"
    args = ["--schema", str(write_schema(valid_toml)), "--cpp-out", str(out), "--check"]
    assert cli.main(args) == 1
    assert not out.exists()


def test_check_passes_when_equal(
    valid_toml: str,
    write_schema: Callable[[str], pathlib.Path],
    tmp_path: pathlib.Path,
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    monkeypatch.setitem(cli.EMITTERS, "cpp_out", _fake("a.txt", "same\n"))
    out = tmp_path / "out"
    out.mkdir()
    (out / "a.txt").write_bytes(b"same\n")
    args = ["--schema", str(write_schema(valid_toml)), "--cpp-out", str(out), "--check"]
    assert cli.main(args) == 0


def test_two_emitters_writing_the_same_path_is_an_error(
    valid_toml: str,
    write_schema: Callable[[str], pathlib.Path],
    tmp_path: pathlib.Path,
    monkeypatch: pytest.MonkeyPatch,
    capsys: pytest.CaptureFixture[str],
) -> None:
    monkeypatch.setitem(cli.EMITTERS, "cpp_out", _fake("a.txt", "one\n"))
    monkeypatch.setitem(cli.EMITTERS, "testdata_out", _fake("a.txt", "two\n"))
    out = tmp_path / "out"
    args = ["--schema", str(write_schema(valid_toml)), "--cpp-out", str(out)]
    args += ["--testdata-out", str(out)]
    assert cli.main(args) == 2
    assert str(out / "a.txt") in capsys.readouterr().err
    assert not out.exists()
