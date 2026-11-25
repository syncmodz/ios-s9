#!/usr/bin/env python3
import struct, sys, zlib
SLOT=32768; H=struct.Struct('<8s7I Q32s'); E=struct.Struct('<IHHIQQ')
raw=open(sys.argv[1],'rb').read(); best=None
for off in (0,SLOT):
    if len(raw)<off+H.size: continue
    x=H.unpack_from(raw,off); magic,ver,gen,state,n,pbytes,pcrc,hcrc,ts,res=x
    if magic!=b'S9GPULOG' or ver!=1 or pbytes> SLOT-H.size or n*E.size!=pbytes: continue
    hb=bytearray(raw[off:off+H.size]); struct.pack_into('<I',hb,32,0)
    payload=raw[off+H.size:off+H.size+pbytes]
    if zlib.crc32(payload)&0xffffffff != pcrc or zlib.crc32(hb)&0xffffffff != hcrc: continue
    if best is None or gen>best[0]: best=(gen,state,n,payload)
if best is None: print('no valid GPU log'); sys.exit(1)
gen,state,n,payload=best; names={0:'EMPTY',1:'RUNNING',2:'DONE',3:'FAIL'}
print(f'generation={gen} state={names.get(state,state)} events={n}')
for i in range(n):
    seq,stage,kind,code,value,t=E.unpack_from(payload,i*E.size); print(f'{seq:04d} stage={stage} kind={kind} code=0x{code:08x} value=0x{value:016x}')
sys.exit(2 if state==1 else 0)
