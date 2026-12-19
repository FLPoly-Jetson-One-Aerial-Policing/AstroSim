"""Canonical hash of the parsed schema."""

import hashlib
import json


def schema_hash(raw: dict[str, object]) -> str:
    """Return the lowercase hex SHA-256 of the canonical JSON form of the parsed TOML."""
    canonical = json.dumps(raw, sort_keys=True, separators=(",", ":"), ensure_ascii=True)
    return hashlib.sha256(canonical.encode("ascii")).hexdigest()
