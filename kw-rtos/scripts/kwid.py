"""The one 32-bit id function of kw-rtos (export keys, compatible ids). Build host only."""
import hashlib


def id32(text: bytes) -> int:
    """First four bytes of SHA-256, little endian."""
    return int.from_bytes(hashlib.sha256(text).digest()[:4], 'little')
