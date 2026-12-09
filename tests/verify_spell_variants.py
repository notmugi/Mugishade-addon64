"""Developer regression only: compare runtime output to the old reference builder.
Usage: python3 tests/verify_spell_variants.py GAME OLD_CACHE
No files from the game or cache are stored in the project.
"""
import ctypes as C
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import zlib

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root))
from sqpack import pixels, read_package

game, cache = map(Path, sys.argv[1:])
b = cache.read_bytes()
assert b[:4] == b'MPF3'
n, = struct.unpack_from('<I', b, 4)
rows = struct.iter_unpack('<4I', b[8:8+16*n])
expected = {}
family_bits = bytearray((n+3)//4)
for idx, (offset, size, crc, family) in enumerate(rows):
    if size:
        expected[crc] = (offset, size, family)
        family_bits[idx//4] |= family << (2*(idx%4))
text = (root/'src/spell_families.inc').read_text().split('\n', 1)[1]
assert bytes(map(int, re.findall(r'\d+', text))) == family_bits
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    (tmp/'compare.cpp').write_text('''#include "spell_patch.hpp"
extern "C" bool compare(const void *src, size_t n, unsigned f, const void *ref, size_t m){
    auto v=spell_patch::make(src,n,f);return m && m==v.size() && !memcmp(ref,v.data(),m);
}\n''')
    lib = tmp/'compare.so'
    subprocess.run(['c++','-std=c++17','-shared','-fPIC','-O2','-I',str(root/'src'),str(tmp/'compare.cpp'),'-o',str(lib)], check=True)
    compare = C.CDLL(str(lib)).compare
    compare.argtypes = [C.c_void_p,C.c_size_t,C.c_uint,C.c_void_p,C.c_size_t]
    compare.restype = C.c_bool
    seen = set()
    for name in ['model','lightmodel','powder','shape']:
        for s in pixels(read_package(game, f'shader/sm5/shpk/apricot_{name}.shpk'.encode())):
            crc = zlib.crc32(s)
            if crc not in expected or crc in seen: continue
            off, size, family = expected[crc]
            assert compare(s,len(s),family,b[off:off+size],size), hex(crc)
            seen.add(crc)
    assert seen == set(expected)
    print(f'{len(seen)} runtime variants match the reference byte-for-byte.')
