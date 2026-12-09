"""Check the linked images themselves before producing a deterministic release archive."""
from pathlib import Path
from sys import argv
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo
import pefile

work, contract = Path(argv[1]), argv[2].encode() + b'\0'
loader, impl = work / 'Mugishade.addon64', work / 'Mugishade.impl.dll'
for path, exports in ((loader, {'AddonInit', 'AddonUninit', 'DESCRIPTION', 'NAME'}), (impl, {'MugiOpenV1'})):
    with pefile.PE(str(path)) as pe:
        assert pe.is_dll() and pe.FILE_HEADER.Machine == 0x8664 and pe.OPTIONAL_HEADER.Magic == 0x20b
        table = pe.DIRECTORY_ENTRY_EXPORT
        assert pe.get_string_at_rva(table.struct.Name) == path.name.encode()
        symbols = {s.name.decode(): s.address for s in table.symbols}
        assert symbols.keys() == exports and contract in path.read_bytes()
        if path == loader:
            name = pe.get_qword_at_rva(symbols['NAME']) - pe.OPTIONAL_HEADER.ImageBase
            assert pe.get_string_at_rva(name) == b'Mugishade addon64'
            assert (impl.name + '\0').encode('utf-16le') in path.read_bytes()
        print(path.name, 'AMD64 DLL;', ', '.join(sorted(symbols)))

with ZipFile(work / 'Mugishade-addon64.zip', 'w') as z:
    for path in [loader, impl, Path('README.md'), Path('reshade_shaders/Shaders/MugiGroundMist.fx'), Path('build_spell_fragments.py'), Path('sqpack.py'), Path('src/stage_trace.inc'), Path('src/spell_moment.hlsl'), Path('src/moment.cso'), *sorted(Path('notices').glob('*.txt'))]:
        info = ZipInfo(path.name if path.parent == work else path.as_posix())
        info.create_system = 3
        info.external_attr = 0o100644 << 16
        z.writestr(info, path.read_bytes(), compress_type=ZIP_DEFLATED, compresslevel=9)
