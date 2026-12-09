"""Build a local-only MRT variant cache from this installation's retail DXBC.
Usage: python3 build_spell_fragments.py GAME moment.cso libvkd3d-shader.so OUTPUT
Never distribute the resulting game shader cache.
"""
import ctypes as C, struct as S, sys, zlib, re
from pathlib import Path
from sqpack import pixels,read_package
root,helper,lib,output=map(Path,sys.argv[1:]); lib=C.CDLL(str(lib.resolve()))
class Code(C.Structure):_fields_=[('data',C.c_void_p),('size',C.c_size_t)]
class Section(C.Structure):_fields_=[('tag',C.c_uint32),('code',Code)]
def chunks(b):return {b[o:o+4]:b[o+8:o+8+S.unpack_from('<I',b,o+4)[0]] for o, in S.iter_unpack('<I',b[32:32+4*S.unpack_from('<I',b,28)[0]])}
def instructions(b):
 w=list(S.unpack('<%dI'%(len(b)//4),b));assert w[:2]==[0x50,len(w)];i=2
 while i<len(w):
  n=w[i+1] if w[i]&2047==53 else w[i]>>24&127;assert n and i+n<=len(w);yield w[i:i+n];i+=n
def serialize(ch):
 buffers=[C.create_string_buffer(b) for b in ch.values()];sections=(Section*len(ch))(*(Section(int.from_bytes(k,'little'),Code(C.addressof(buf),len(b))) for (k,b),buf in zip(ch.items(),buffers)));out=Code();assert lib.vkd3d_shader_serialize_dxbc(len(ch),sections,C.byref(out),None)==0
 data=C.string_at(out.data,out.size);lib.vkd3d_shader_free_shader_code(C.byref(out));return data
h=list(instructions(chunks(helper.read_bytes())[b'SHEX']));hd=next(v for v in h if v[0]&2047==98);nt=next(v[1] for v in h if v[0]&2047==104);body=h[next(i for i,v in enumerate(h) if v[0]&2047==104)+1:-1];assert h[-1]==[0x0100003e] and hd[2:]==[0]
def patch(b,semantic):
 ch=chunks(b);a=list(instructions(ch[b'SHEX']));temps=next((v for v in a if v[0]&2047==104),None);sig=bytearray(ch[b'ISGN']);outs=bytearray(ch[b'OSGN']);n=S.unpack_from('<I',sig)[0]
 pos=next((i for i in range(8,8+24*n,24) if sig[S.unpack_from('<I',sig,i)[0]:].startswith(b'TEXCOORD\0') and S.unpack_from('<I',sig,i+4)[0]==semantic),None)
 if not temps or pos is None or sig[pos+20]&7!=7 or S.unpack_from('<II',outs)!=(2,8):return
 reg=S.unpack_from('<I',sig,pos+16)[0];resource=next(v for v in h if v[0]&2047==88);assert not any(v[0]&2047==88 and v[2]==125 for v in a)
 if any(v[0]&2047 in (63,53) for v in a) or sum(v[0]&2047==62 for v in a)!=1 or a[-1]!=[0x0100003e]:return
 if [S.unpack_from('<2I',outs,8+i*24+16) for i in range(2)]!=[(0,15),(1,15)]:return
 sig[pos+21]|=7;base=temps[1];temps[1]+=nt+1; color=base+nt;outdecl=next(v for v in a if v[0]&2047==101 and v[2]==0);decl=next((v for v in a if v[0]&2047 in (98,99,100) and v[2]==reg),None)
 if decl is None:a.insert(a.index(outdecl),hd[:2]+[reg])
 elif decl[0]!=hd[0]:return
 else:decl[1]|=0x70
 a.insert(a.index(outdecl),resource.copy())
 a.insert(a.index(temps),[outdecl[0],outdecl[1],2]);writes=0
 for v in a[a.index(temps)+1:-1]:
  # Standard single-destination instructions writing o0 (not indexed or extended).
  j=1
  while v[j-1]>>31:j+=1
  if len(v)>j+1 and v[j]&0xffffff0f==0x00102002 and v[j+1]==0:
   v[j]-=0x2000;v[j+1]=color;writes+=1
 if not writes:return
 tail=[]
 for raw in body:
  v=raw.copy();j=1
  while v[j-1]>>31:j+=1 # extended opcode tokens on ld_indexable
  while j<len(v):
   operand=j;t=v[j];k=t>>12&255;assert (t>>22&7)==0
   j+=1
   while v[j-1]>>31:j+=1 # extended operand modifiers, e.g. abs/neg
   if k==4:j+=1 if t&3==1 else 4;continue
   assert k in (0,1,2,7) and (t>>20&3)==1
   if k==0:v[j]+=base
   if k==1:
    if v[j]==0:v[j]=reg
    else:assert v[j]==1;v[operand]-=0x1000;v[j]=color
   if k==2:v[j]=2
   if k==7:assert v[j]==125
   j+=1
  tail+=v
 words=[0x50,0]+sum(a[:-1],[])+[0x05000036,0x001020f2,0,0x00100e46,color]+tail+a[-1];words[1]=len(words)
 rows=[list(S.unpack_from('<6I',outs,8+24*i)) for i in range(2)];assert all(outs[r[0]:].split(b'\0')[0].lower()==b'sv_target' for r in rows);rows.append(rows[0].copy());rows[2][1]=rows[2][4]=2
 for r in rows:r[0]=80
 return serialize({b'ISGN':bytes(sig),b'OSGN':S.pack('<20I',3,8,*sum(rows,[]))+b'SV_TARGET\0\xab\xab',b'SHEX':S.pack('<%dI'%len(words),*words)})
entries=Path(__file__).with_name('src').joinpath('stage_trace.inc').read_text().splitlines();ids={int(re.search(r'0x([0-9a-f]+)u,1u',s)[1],16):i for i,s in enumerate(entries) if s.endswith(',1u},')};table=[(0,0,0,0)]*len(entries);buf=bytearray();header=8+len(table)*16
for name in ('powder','shape','model','lightmodel'):
 for b in pixels(read_package(root,f'shader/sm5/shpk/apricot_{name}.shpk'.encode())):
  crc=zlib.crc32(b);i=ids.get(crc)
  if i is None or table[i][1]:continue
  expected='{%du,{%s},0x%08xu,1u},'%(len(b),','.join(map(str,b[4:20])),crc);assert entries[i]==expected
  family={'model':1,'lightmodel':1,'powder':2,'shape':3}[name];blob=patch(b,{1:3,2:2,3:4}[family])
  if blob:table[i]=(header+len(buf),len(blob),crc,family);buf+=blob
print(sum(bool(t[1]) for t in table),'exact fragment variants',len(buf),'bytes');assert any(t[1] for t in table);output.write_bytes(b'MPF3'+S.pack('<I',len(table))+b''.join(S.pack('<4I',*t) for t in table)+buf)
