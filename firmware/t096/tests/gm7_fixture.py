"""Independent G7V4 known answers from frozen GM7 field examples. MIT, Jonathan Yantis."""
import hashlib
import hmac


def current_wire(raw, key):
    assert raw[:5] == b'G7V3\x03'
    body = bytearray(raw[:-16])
    body[:5] = b'G7V4\x04'
    if body[5] in (1, 2, 3):
        body.extend(bytes.fromhex("00000080"))  # unknown time zone
    body[6:8] = (len(body) + 16).to_bytes(2, 'big')
    context = b'\x01' + body[12:20][::-1] + body[20:24][::-1]
    return bytes(body) + hmac.new(key, b'PTOBTZ04' + context + body, hashlib.sha256).digest()[:16]
