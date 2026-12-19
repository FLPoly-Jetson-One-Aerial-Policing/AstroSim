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
