# State API code generator

`generate.py` reads the one hand-written definition of the state API messages, [../schema/kinds.toml](../schema/kinds.toml), checks it, and writes everything that depends on it: C++, Godot and Go code, the kinds tables in [../STATE_API.md](../STATE_API.md) and golden test files. Nothing else declares a message kind, a field or a constraint. For how to add a kind, see [Adding a message kind and its effect](../STATE_API.md#11-adding-a-message-kind-and-its-effect).

It needs Python 3.11 or newer and nothing else: the generator uses only the standard library (`tomllib` for reading the schema). The tools in [Checks](#checks) are for development and CI only.

## Layout

| Path | What it is |
|-|-|
| `generate.py` | Entry point. Run it as `python3 -I generate.py ...` (the `-I` ignores the environment and the current directory, so nothing but the standard library and this package is imported) |
| `astrosim_stateapi_codegen/cli.py` | The command line: options, the `EMITTERS` table, writing and `--check` |
| `astrosim_stateapi_codegen/schema.py` | Reads and validates the schema into the `Schema`, `Section`, `Field` and `Kind` classes |
| `astrosim_stateapi_codegen/hashing.py` | The schema hash |
| `astrosim_stateapi_codegen/naming.py` | `snake_case` to `camelCase`, `PascalCase` and Go initialisms (`map_id` to `MapID`) |
| `astrosim_stateapi_codegen/emit_cpp.py` | The C++ structs, validation, JSON codec and kind registry |
| `astrosim_stateapi_codegen/emit_godot.py` | The Godot `Resource` classes, request methods and signals |
| `astrosim_stateapi_codegen/emit_go.py` | The Go types, decoding, validation and `Handlers` |
| `astrosim_stateapi_codegen/emit_docs.py` | The generated block of `STATE_API.md` |
| `astrosim_stateapi_codegen/emit_testdata.py` | The golden JSON files |
| `tests/` | One test file per module, plus `conftest.py` with a small valid schema |
| `pyproject.toml` | Package metadata, the pinned dev tools and the Black, Ruff, mypy and pytest settings |

An emitter is a function `emit(schema, target) -> dict[Path, str]` that returns the text of every file it owns and writes nothing. `cli.py` does the writing and the `--check` comparison. To add an output, write the emitter and register it in `EMITTERS` under the name of its command line option.

## Running it

```sh
python3 -I shared/stateapi/codegen/generate.py --schema shared/stateapi/schema/kinds.toml [outputs] [--check]
```

| Option | Output |
|-|-|
| `--schema PATH` | The schema to read. Required |
| `--cpp-out DIR` | `astrosim/stateapi/generated/kinds.hpp` and `kinds.cpp` under `DIR` |
| `--godot-out DIR` | `state_resources.hpp`, `state_resources.cpp`, `state_link_methods.inc` and `state_link_gen.cpp` in `DIR` |
| `--go-out FILE` | One Go file, `orchestrator/internal/stateapi/kinds_gen.go` |
| `--docs FILE` | A markdown file whose block between `<!-- BEGIN GENERATED: kinds -->` and `<!-- END GENERATED: kinds -->` is rewritten; the rest is kept. Missing, repeated or misordered markers are an error |
| `--testdata-out DIR` | `snapshot.json`, `request.<kind>.json` and `event.change.<kind>.json` in `DIR` |
| `--check` | Write nothing. Print `out of date: <path>` for every output that differs from what the generator would write, and exit 1 if there is any |

Only the outputs you name are produced. The exit status is 0 on success, 1 when `--check` finds a stale output, and 2 for a schema or docs error (the message names the offending TOML path) or when two outputs would write the same file.

Output is deterministic: sorted, with no timestamps, `\n` line ends and a trailing newline. Running it twice gives identical bytes, which is what makes `--check` reliable.

## What is generated when

| Output | When | Committed |
|-|-|-|
| C++ (`--cpp-out`) | At build time, by a CMake `add_custom_command` in `shared/stateapi/CMakeLists.txt`, into the build directory. It reruns when the schema or any generator file changes | No |
| Godot (`--godot-out`) | At build time, by `display/gdextension/cmake/extension.cmake`, into the `godot_gen` build directory | No |
| Go (`--go-out`) | By hand, with `go generate ./internal/stateapi/` in `orchestrator/` or the command in the STATE_API guide, because `go build` cannot run a generator | `orchestrator/internal/stateapi/kinds_gen.go` |
| Docs (`--docs`) | By hand | The block in `shared/stateapi/STATE_API.md` |
| Golden files (`--testdata-out`) | By hand | `shared/stateapi/testdata/*.json` |

CI (the `stateapi-codegen` job) runs the three committed outputs with `--check` and fails when one is stale. The command that writes all three is in the guide; add `--check` to it to verify.

## The schema

`kinds.toml` has three top-level keys; any other key is an error. Unknown keys anywhere in the schema are an error naming their path.

```toml
protocol = "1.0"

[sections.<name>]            # one table per section
description = "..."
godot_class = "AstroSim..."

[[sections.<name>.fields]]   # one or more fields per section
name = "..."
type = "..."
# ... see the field keys below

[[kinds]]                    # one or more kinds
name = "section.verb"
description = "..."
replaces = "<section name>"  # or: action = "reload"
```

### Names

A name (a section, a field or an enum value) is lowercase `snake_case`: words of lowercase letters and digits, starting with a letter, joined by single underscores (`wind_speed_mps`). No leading, trailing or doubled underscore. The generator derives the other spellings: `windSpeedMps` on the wire, `WindSpeedMps` in Go and C++ type names (Go writes the whole words `id`, `url`, `http` and `api` in capitals: `map_id` is `MapID`).

Two names that derive the same identifier in any language are an error: two fields or enum values of one section, two sections, two kinds, or any two of the generated types (`<Section>Settings`, the kinds, enum types).

### Top level

| Key | Type | Meaning |
|-|-|-|
| `protocol` | string `"MAJOR.MINOR"` | The protocol version, two non-negative integers without leading zeros. See the versioning rules in the guide |
| `sections` | table of tables | The settings, one table per section. At least one |
| `kinds` | array of tables | The message kinds. At least one |

### Section

| Key | Type | Meaning |
|-|-|-|
| `description` | non-empty string | What the section holds. Appears in the docs and in the generated comments |
| `godot_class` | string | The name of the Godot `Resource` class for the section. Must match `^AstroSim[A-Z][A-Za-z0-9]*$`, be unique among the sections, and not be a class the extension already registers (`AstroSimState`, `AstroSimFcTelemetry`, `AstroSimEngineLink`, `AstroSimFcLink`, `AstroSimAircraft`, `AstroSimStateLink`, `AstroSimSettings`) |
| `fields` | array of tables | The settings. At least one. Field names are unique within the section |

### Field

| Key | Type | Required | Meaning and constraints |
|-|-|-|-|
| `name` | name | yes | The snake_case field name. Unique within its section |
| `type` | string | yes | One of `bool`, `int`, `float`, `string`, `enum` |
| `description` | non-empty string | yes | Appears in the docs, the comments and Godot's property help |
| `default` | a value of the type | yes | The value in a fresh state. Must satisfy every constraint below |
| `example` | a value of the type | yes | The value used in the golden files. Must satisfy every constraint below |
| `unit` | non-empty string | no | For example `m/s`. Documentation only |
| `min`, `max` | number | no | Inclusive bounds. Only on `int` and `float`; an integer for `int`. Finite. `min` must not exceed `max` |
| `pattern` | string | no | Only on `string`. See below |
| `max_len` | integer of at least 1 | **yes, on `string`** | Only on `string`. The longest length, **counted in UTF-8 bytes** in every language (Python `len(value.encode("utf-8"))`, C++ `std::string::size()`, Go `len(string)`) |
| `values` | non-empty list of names | **yes, on `enum`** | Only on `enum`. The allowed values; no repeats. Each is a snake_case name, and their generated identifiers must not collide |

`default` and `example` need the right type: a `float` accepts an integer literal and a TOML float, an `int` only an integer, and a `bool` only `true` or `false`. A number must be finite. Floats are never `NaN` or infinite, on the wire or in memory: `validate()` in every language rejects them.

#### Patterns

A `pattern` is matched against the **whole** value (Python `re.fullmatch`, C++ `std::regex_match` with ECMAScript syntax, Go `regexp`), and must be written anchored, `^...$`. The three engines agree only on a subset, so the generator rejects the rest at generation time:

- Allowed: literal characters, escaped metacharacters (`\.`), character classes `[a-z0-9_-]`, alternation `|`, groups `( )` and `(?: )`, and the greedy or lazy quantifiers `*`, `+`, `?` and `{m,n}`.
- Forbidden: backreferences; lookahead and lookbehind; named groups, atomic groups and other `(?` constructs than `(?:`; possessive quantifiers; inline flags; `\A`, `\Z`, `\z`, `\b`, `\B`, `\p{...}`; the classes `\d \D \w \W \s \S`; POSIX bracket classes such as `[[:alpha:]]`; negated classes `[^...]`; a bare `.` outside a character class.
- The pattern must be pure ASCII. The engines treat non-ASCII input differently under `.`, negation and the shorthand classes, so write explicit ASCII ranges (`[a-z0-9_-]`) instead.

### Kind

| Key | Type | Meaning |
|-|-|-|
| `name` | string | The wire name: two or more snake_case words joined by dots, such as `weather.set`. Unique. The generated types are named after it (`WeatherSet`, `OnWeatherSet`, `request_weather_set`) |
| `description` | non-empty string | Appears in the docs and the comments |
| `replaces` | string | The name of a section. The kind replaces that whole section and its signal is `<section>_changed` |
| `action` | string | Only `"reload"`: a kind that changes no setting and makes the server rebroadcast the whole state |

A kind has exactly one of `replaces` and `action`.

### Hash

`schemaHash` is the lowercase hex SHA-256 of `json.dumps(parsed_toml, sort_keys=True, separators=(",", ":"), ensure_ascii=True)`, the parsed TOML as JSON. It does not depend on formatting or comments, only on the content.

## Checks

The generator and its tests are held to a strict Python gate in CI (the `stateapi-codegen` job). To run the same checks locally, from `shared/stateapi/codegen`, with Python 3.11 or newer and Go on the path (the emitter tests compile the generated Go with `go vet` and check it with `gofmt`):

```sh
python3 -m venv /tmp/stateapi-venv           # any location outside the repository
. /tmp/stateapi-venv/bin/activate
python3 -m pip install '.[dev]'              # the pinned black, ruff, mypy, pytest and pytest-cov

black --check .
ruff check .
mypy --strict astrosim_stateapi_codegen generate.py tests
python3 -X dev -W error -m pytest            # branch coverage must be at least 95 %
```

`black .` fixes the formatting. `pytest` fails on any warning and below 95 % branch coverage (set in `pyproject.toml`). Then, from the repository root, the drift check: the command in the [guide](../STATE_API.md#regenerate-commands) with `--check` added must exit 0.

When you change the schema, tests that pin the real `kinds.toml` (for example the expected file list of the golden files) change with it; the guide lists them.
