"""Static check of a local cache: compare actual disassembly against each game family.
python3 tests/spell_cache.py GAME CACHE vkd3d-compiler
"""
import re, struct, subprocess, sys, zlib
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from sqpack import pixels, read_package

game, cache, compiler = map(Path, sys.argv[1:])
b = cache.read_bytes()
assert b[:4] == b'MPF3'
n, = struct.unpack_from('<I', b, 4)
table = dict((crc, (off, size)) for off, size, crc, family in struct.iter_unpack('<4I', b[8:8+16*n]) if size)
cursor = 8+16*n
for off, size in sorted(table.values()):
    assert off == cursor and b[off:off+4] == b'DXBC' and struct.unpack_from('<I', b, off+24)[0] == size
    cursor += size
assert cursor == len(b)

def translate(data, target):
    return subprocess.run([compiler, '-x', 'dxbc-tpf', '-b', target], input=data, stdout=subprocess.PIPE, check=True).stdout

def body(data):
    return [line.strip() for line in translate(data, 'd3d-asm').decode().splitlines() if not line.startswith(('dcl_', 'ps_5_0')) and line.strip()]

for family in ('model', 'lightmodel', 'powder', 'shape'):
    shaders = [s for s in pixels(read_package(game, f'shader/sm5/shpk/apricot_{family}.shpk'.encode())) if zlib.crc32(s) in table]
    assert shaders, family
    for s in (shaders[0], shaders[len(shaders)//2], shaders[-1]):
        off, size = table[zlib.crc32(s)]; variant = b[off:off+size]
        orig, patched = body(s), body(variant)
        assert orig[-1] == patched[-1] == 'ret'
        i = len(orig)-1
        restore = re.fullmatch(r'mov o0.xyzw, (r\d+).xyzw', patched[i]); assert restore, patched[i]
        assert [re.sub(r'\bo0\b', restore[1], line) for line in orig[:-1]] == patched[:i]
        assert any(re.search(r'\bo2\.', line) for line in patched[i+1:]) and not any(re.search(r'\bo[01]\.', line) for line in patched[i+1:])
        t=s[s.index(b'ISGN')+8:]; semantic={'model':3,'lightmodel':3,'powder':2,'shape':4}[family]
        reg,= [v[4] for v in struct.iter_unpack('<6I',t[8:8+24*struct.unpack_from('<I',t)[0]]) if v[1]==semantic and t[v[0]:].startswith(b'TEXCOORD\0')]
        extra='\n'.join(patched[i+1:]);assert f'v{reg}.xyz' in extra and 't125.' in extra and 'dp3 ' in extra
        assert translate(variant, 'spirv-binary')[:4] == b'\x03\x02\x23\x07'
    print(f'{family}: original instructions and both game outputs preserved on three archive samples')
print(f'{len(table)} complete DXBC containers; no rendering performed')
