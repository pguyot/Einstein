#!/usr/bin/env python3
"""Check the chunks, CRCs, and pixel data size of an 8-bit grayscale PNG file."""
import struct
import sys
import zlib

data = open(sys.argv[1], "rb").read()
assert data[:8] == b"\x89PNG\r\n\x1a\n", "signature"
pos, chunks = 8, []
while pos < len(data):
    length, kind = struct.unpack(">I4s", data[pos:pos + 8])
    body = data[pos + 8:pos + 8 + length]
    crc, = struct.unpack(">I", data[pos + 8 + length:pos + 12 + length])
    assert crc == zlib.crc32(kind + body), "CRC"
    chunks.append((kind, body))
    pos += 12 + length
assert [kind for kind, _ in chunks] == [b"IHDR", b"IDAT", b"IEND"], "chunks"
width, height, depth, color = struct.unpack(">IIBB", chunks[0][1][:10])
assert (depth, color) == (8, 0), "format"
assert len(zlib.decompress(chunks[1][1])) == (width + 1) * height, "size"
