"""Read reviewed pixel shader packages from an installed Windows XIV archive."""
import struct
import zlib


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def section(data, offset, size):
    require(0 <= offset <= len(data) and 0 <= size <= len(data) - offset, 'section out of bounds')
    return data[offset:offset + size]


def read_package(game, package):
    idx = game / 'sqpack/ffxiv/050000.win32.index2'
    data = idx.read_bytes()
    require(data.startswith(b'SqPack\0\0\0'), 'not a Windows SqPack index')
    header, = struct.unpack_from('<I', data, 12)
    off, size = struct.unpack_from('<II', data, header + 8)
    key = package if isinstance(package, int) else ~zlib.crc32(package) & 0xffffffff
    matches = [ent for crc, ent in struct.iter_unpack('<II', section(data, off, size)) if crc == key]
    require(len(matches) == 1 and not matches[0] & 1, 'package absent or ambiguous in index2')
    ent = matches[0]
    base = (ent & ~15) * 8
    with idx.with_suffix(f'.dat{(ent >> 1) & 7}').open('rb') as f:
        f.seek(base)
        h, kind, total, _, _, blocks = struct.unpack('<6I', f.read(24))
        require(kind == 2 and 0 < blocks <= (h - 24) // 8 and total <= 64 * 1024**2,
                'unsupported file header or oversized shader package')
        table = f.read(blocks * 8)
        require(len(table) == blocks * 8, 'truncated block table')
        out = bytearray()
        for rel, span, expected in struct.iter_unpack('<IHH', table):
            f.seek(base + h + rel)
            bh, _, compressed, raw = struct.unpack('<4I', f.read(16))
            stored = raw if compressed == 32000 else compressed
            require(raw == expected and 16 <= bh <= span - stored and len(out) + raw <= total,
                    'bad block lengths')
            f.seek(base + h + rel + bh)
            chunk = f.read(stored)
            require(len(chunk) == stored, 'truncated block')
            if compressed != 32000:
                inflater = zlib.decompressobj(-15)
                chunk = inflater.decompress(chunk, raw + 1)
                require(inflater.eof and not inflater.unused_data, 'bad deflate stream')
            require(len(chunk) == raw, 'block size mismatch')
            out.extend(chunk)
    require(len(out) == total, 'package length mismatch')
    return out


def pixels(pkg):
    magic, version, platform, size, blobs, strings, vs, ps = struct.unpack_from('<4sI4s5I', pkg)
    require((magic, version, platform) == (b'ShPk', 0x0e01, b'DX11'), 'unsupported ShPk layout')
    require(size == len(pkg) and 0x58 <= blobs < strings <= size, 'bad ShPk header')
    cursor = 0x58  # v0x0e01 shader records, vertex then pixel; resource entries are 16 bytes
    for i in range(vs + ps):
        start, length, cb, samp, uav, tex, _ = struct.unpack_from('<II4HI', pkg, cursor)
        cursor += 20 + 16 * (cb + samp + uav + tex)
        require(cursor <= blobs and start + length <= strings - blobs, 'bad shader record')
        if i >= vs:
            yield bytes(section(pkg, blobs + start, length))
