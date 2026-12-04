"""Names in generated code, made one way everywhere."""

import re

_WORD_SPLIT = re.compile(r"[^0-9A-Za-z]+")


def pascal(text: str) -> str:
    """PascalCase of any identifier-like text: note_id → NoteId, X-Request-Id → XRequestId,
    notes/{public_id} → NotesPublicId. The first letter of each word is raised, the rest kept."""
    return "".join(w[:1].upper() + w[1:] for w in _WORD_SPLIT.split(text) if w)


def camel(snake: str) -> str:
    """camelCase of a snake_case name: public_id → publicId, user_cache → userCache."""
    parts = snake.split("_")
    return parts[0] + "".join(p.capitalize() for p in parts[1:])
