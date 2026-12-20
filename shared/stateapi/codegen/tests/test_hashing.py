import re
import tomllib
from collections.abc import Callable

from conftest import mutate

from astrosim_stateapi_codegen.hashing import schema_hash
from astrosim_stateapi_codegen.schema import Schema


def test_is_64_lowercase_hex(valid_toml: str) -> None:
    assert re.fullmatch(r"[0-9a-f]{64}", schema_hash(tomllib.loads(valid_toml)))


def test_independent_of_key_order_and_whitespace(valid_toml: str) -> None:
    reordered = mutate(
        valid_toml,
        'name = "map.set"\ndescription = "Set the map."\nreplaces = "map"\n',
        '  replaces   =   "map"   # comment\n\n\ndescription = "Set the map."\nname = "map.set"\n',
    )
    assert reordered != valid_toml
    assert schema_hash(tomllib.loads(reordered)) == schema_hash(tomllib.loads(valid_toml))


def test_changes_when_a_default_changes(valid_toml: str) -> None:
    changed = mutate(valid_toml, 'default = "default"', 'default = "other"')
    assert schema_hash(tomllib.loads(changed)) != schema_hash(tomllib.loads(valid_toml))


def test_schema_carries_the_hash(valid_toml: str, load_text: Callable[[str], Schema]) -> None:
    assert load_text(valid_toml).schema_hash == schema_hash(tomllib.loads(valid_toml))
