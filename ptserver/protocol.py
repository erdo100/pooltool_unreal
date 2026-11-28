"""Protocol v1 between ptserver (Python) and the Unreal front end.

The full specification, with every field, type and unit, is ``ue_port/CONTRACT.md``.
This module holds the names and the small helpers both the server core and the
handler modules use, so that no message type or error code is spelled twice.

Every message is a JSON object sent as one WebSocket text message. It has a ``type``.
A request carries an ``id`` (a positive integer chosen by its sender); the answer
carries the same number as ``re``. A message with ``binary_follows: n`` is followed by
exactly ``n`` binary WebSocket messages that belong to it, with nothing in between.
"""

from __future__ import annotations

import json
import math
from collections.abc import Mapping
from typing import Any, Final

PROTOCOL_VERSION: Final = 1
"""The protocol version both sides send in ``hello`` and ``welcome``."""

HOST: Final = "127.0.0.1"
"""The only address the server binds to."""

PORT_LINE_PREFIX: Final = "PTSERVER_PORT="
"""``python -m ptserver`` prints exactly one stdout line: this prefix and the port."""

CLIENT_HEADER: Final = "X-PtServer-Client"
"""A handshake header Unreal sends (wave E): a web page cannot add headers to a WebSocket
handshake, so a browser-like ``Origin`` is accepted only with it (CONTRACT.md 2)."""

MAX_MESSAGE_BYTES: Final = 256 * 1024 * 1024
"""Largest WebSocket message either side must accept (an RGB 4K frame is 25 MB)."""

# Envelope keys. A handler never uses these names for its own fields.
TYPE: Final = "type"
ID: Final = "id"
RE: Final = "re"
BINARY_FOLLOWS: Final = "binary_follows"
MORE: Final = "more"
"""``true`` on every part of an answer in several messages except the last."""
ENVELOPE_KEYS: Final = frozenset({TYPE, ID, RE, BINARY_FOLLOWS, MORE})


class Mode:
    """How Unreal was started; sent in ``hello`` and on Unreal's command line."""

    GAME: Final = "game"
    VIEWER: Final = "viewer"
    EXPORT: Final = "export"


MODES: Final = frozenset({Mode.GAME, Mode.VIEWER, Mode.EXPORT})


class MsgType:
    """Every message type of protocol v1."""

    HELLO: Final = "hello"
    WELCOME: Final = "welcome"
    READY: Final = "ready"
    NEW_GAME: Final = "new_game"
    STATE: Final = "state"
    PLACE_CUE_BALL: Final = "place_cue_ball"
    CALL_SHOT: Final = "call_shot"
    SHOOT: Final = "shoot"
    SHOT: Final = "shot"
    SHOW: Final = "show"
    RENDER_FRAMES: Final = "render_frames"
    FRAMES: Final = "frames"
    REPLAY: Final = "replay"
    ACK: Final = "ack"
    ERROR: Final = "error"


SENT_BY_UNREAL: Final = frozenset(
    {
        MsgType.HELLO,
        MsgType.NEW_GAME,
        MsgType.PLACE_CUE_BALL,
        MsgType.CALL_SHOT,
        MsgType.SHOOT,
        MsgType.REPLAY,
        MsgType.FRAMES,
        MsgType.ACK,
        MsgType.ERROR,
    }
)
"""Message types Unreal sends to Python."""

SENT_BY_PYTHON: Final = frozenset(
    {
        MsgType.WELCOME,
        MsgType.READY,
        MsgType.STATE,
        MsgType.SHOT,
        MsgType.SHOW,
        MsgType.RENDER_FRAMES,
        MsgType.ACK,
        MsgType.ERROR,
    }
)
"""Message types Python sends to Unreal."""

MESSAGE_TYPES: Final = SENT_BY_UNREAL | SENT_BY_PYTHON


class ErrorCode:
    """Values of ``code`` in an ``error`` message."""

    BAD_MESSAGE: Final = "bad_message"
    """Not a JSON object, no ``type``, or the announced binary messages are missing."""
    UNKNOWN_TYPE: Final = "unknown_type"
    """No handler for this ``type``."""
    PROTOCOL_MISMATCH: Final = "protocol_mismatch"
    """``hello`` named another protocol version; the server closes the connection."""
    INVALID_FIELD: Final = "invalid_field"
    """A field is missing, has the wrong type, or is out of range."""
    NOT_ALLOWED: Final = "not_allowed"
    """Valid message at the wrong time: before ``hello``, before ``new_game``, in
    the wrong mode, or after the game is over."""
    NOT_FOUND: Final = "not_found"
    """The message names something that does not exist (a shot index, a ball)."""
    INTERNAL: Final = "internal"
    """The handler raised; the connection stays open."""


ERROR_CODES: Final = frozenset(
    {
        ErrorCode.BAD_MESSAGE,
        ErrorCode.UNKNOWN_TYPE,
        ErrorCode.PROTOCOL_MISMATCH,
        ErrorCode.INVALID_FIELD,
        ErrorCode.NOT_ALLOWED,
        ErrorCode.NOT_FOUND,
        ErrorCode.INTERNAL,
    }
)


class ProtocolError(Exception):
    """Raise in a handler to answer the request with an ``error`` message."""

    def __init__(self, code: str, message: str) -> None:
        super().__init__(f"{code}: {message}")
        self.code = code
        self.message = message


class RemoteError(Exception):
    """The other side answered a request with an ``error`` message."""

    def __init__(self, code: str, message: str) -> None:
        super().__init__(f"{code}: {message}")
        self.code = code
        self.message = message


def encode(msg: Mapping[str, Any]) -> str:
    """Serialize a message for a WebSocket text frame

    NaN and infinity are refused, since they are not JSON and Unreal's reader
    rejects them.
    """
    if not isinstance(msg.get(TYPE), str):
        raise TypeError(f"message without a string 'type': {msg!r}")
    return json.dumps(msg, separators=(",", ":"), allow_nan=False)


def decode(text: str | bytes) -> dict[str, Any]:
    """Parse a WebSocket text frame into a message dict

    Raises:
        ProtocolError: ``bad_message`` if it is not a JSON object with a string type,
            or if ``id``, ``re`` or ``binary_follows`` are not non-negative integers.
    """
    try:
        msg = json.loads(text)
    except (ValueError, UnicodeDecodeError) as exc:
        raise ProtocolError(ErrorCode.BAD_MESSAGE, f"not JSON: {exc}") from exc
    if not isinstance(msg, dict):
        raise ProtocolError(ErrorCode.BAD_MESSAGE, "a message must be a JSON object")
    if not isinstance(msg.get(TYPE), str) or not msg[TYPE]:
        raise ProtocolError(ErrorCode.BAD_MESSAGE, "a message needs a string 'type'")
    for key in (ID, RE, BINARY_FOLLOWS):
        if key in msg and not _is_count(msg[key]):
            raise ProtocolError(
                ErrorCode.BAD_MESSAGE, f"'{key}' must be a non-negative integer"
            )
    if MORE in msg and not isinstance(msg[MORE], bool):
        raise ProtocolError(ErrorCode.BAD_MESSAGE, f"'{MORE}' must be a boolean")
    return msg


def make(message_type: str, **fields: Any) -> dict[str, Any]:
    """Build a message of ``message_type`` with ``fields`` (envelope keys included)"""
    return {TYPE: message_type, **fields}


def reply(
    request: Mapping[str, Any], message_type: str, **fields: Any
) -> dict[str, Any]:
    """Build the answer to ``request``: a message carrying ``re`` = the request's id"""
    msg = make(message_type, **fields)
    if request.get(ID) is not None:
        msg[RE] = request[ID]
    return msg


def error(code: str, message: str, re: int | None = None) -> dict[str, Any]:
    """Build an ``error`` message, answering request ``re`` if given"""
    msg: dict[str, Any] = {TYPE: MsgType.ERROR, "code": code, "message": message}
    if re is not None:
        msg[RE] = re
    return msg


def require(msg: Mapping[str, Any], name: str, kind: type | tuple[type, ...]) -> Any:
    """Return field ``name`` of ``msg``, checked against ``kind``

    ``bool`` is never accepted where a number is asked for. ``float`` accepts integers
    too, since JSON does not tell them apart, and refuses NaN and infinity.

    Raises:
        ProtocolError: ``invalid_field`` if the field is missing or of another type.
    """
    if name not in msg:
        raise ProtocolError(ErrorCode.INVALID_FIELD, f"missing field '{name}'")
    return _checked(msg, name, msg[name], kind)


def optional(
    msg: Mapping[str, Any], name: str, kind: type | tuple[type, ...], default: Any
) -> Any:
    """Like :func:`require`, but a missing field or ``null`` gives ``default``"""
    value = msg.get(name)
    if value is None:
        return default
    return _checked(msg, name, value, kind)


def _checked(
    msg: Mapping[str, Any], name: str, value: Any, kind: type | tuple[type, ...]
) -> Any:
    kinds = kind if isinstance(kind, tuple) else (kind,)
    if float in kinds and isinstance(value, int) and not isinstance(value, bool):
        value = float(value)
    ok = isinstance(value, kinds) and not (
        isinstance(value, bool) and bool not in kinds
    )
    if ok and isinstance(value, float) and not math.isfinite(value):
        ok = False
    if not ok:
        names = " or ".join(k.__name__ for k in kinds)
        raise ProtocolError(
            ErrorCode.INVALID_FIELD,
            f"field '{name}' of '{msg.get(TYPE)}' must be {names}, got {value!r}",
        )
    return value


def _is_count(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


__all__ = [
    "BINARY_FOLLOWS",
    "CLIENT_HEADER",
    "ERROR_CODES",
    "HOST",
    "ID",
    "MAX_MESSAGE_BYTES",
    "MESSAGE_TYPES",
    "MODES",
    "MORE",
    "PORT_LINE_PREFIX",
    "PROTOCOL_VERSION",
    "RE",
    "SENT_BY_PYTHON",
    "SENT_BY_UNREAL",
    "TYPE",
    "ErrorCode",
    "Mode",
    "MsgType",
    "ProtocolError",
    "RemoteError",
    "decode",
    "encode",
    "error",
    "make",
    "optional",
    "reply",
    "require",
]
