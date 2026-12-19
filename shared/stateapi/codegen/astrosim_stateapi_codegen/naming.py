"""Identifier conversions between the snake_case schema names and each target language."""


def camel(snake: str) -> str:
    """Convert ``wind_speed_mps`` to ``windSpeedMps``."""
    head, *rest = snake.split("_")
    return head + "".join(part.capitalize() for part in rest)


def pascal(snake: str) -> str:
    """Convert ``wind_speed_mps`` to ``WindSpeedMps``."""
    return "".join(part.capitalize() for part in snake.split("_"))


def kind_ident(kind: str) -> str:
    """Convert a kind name such as ``map.set`` to the identifier ``map_set``."""
    return kind.replace(".", "_")


def kind_pascal(kind: str) -> str:
    """Convert a kind name such as ``map.set`` to ``MapSet``."""
    return pascal(kind_ident(kind))


# Whole snake words that Go style writes in capitals.
_GO_INITIALISMS = frozenset({"id", "url", "http", "api"})


def go_pascal(snake: str) -> str:
    """Convert ``wind_speed_mps`` to ``WindSpeedMps`` and ``map_id`` to ``MapID`` (Go style)."""
    return "".join(
        part.upper() if part in _GO_INITIALISMS else part.capitalize() for part in snake.split("_")
    )
