"""Exercise the actual arm64 sfizz library against our factory SFZ files."""
import ctypes as C
import json
import os
from pathlib import Path
import time
import numpy as np
import soundfile as sf

root=Path(__file__).resolve().parents[1]
library=os.environ.get('SESSIONBLOOM_SFIZZ_LIBRARY')
if not library:
    raise SystemExit('Set SESSIONBLOOM_SFIZZ_LIBRARY to a separately built shared sfizz library; the default bootstrap links sfizz statically into RenderCheck.')
lib=C.CDLL(library)
signatures={
 'sfizz_create_synth':(C.c_void_p,[]), 'sfizz_free':(None,[C.c_void_p]),
 'sfizz_set_sample_rate':(None,[C.c_void_p,C.c_float]), 'sfizz_set_samples_per_block':(None,[C.c_void_p,C.c_int]),
 'sfizz_set_num_voices':(None,[C.c_void_p,C.c_int]), 'sfizz_load_file':(C.c_bool,[C.c_void_p,C.c_char_p]),
 'sfizz_get_num_regions':(C.c_int,[C.c_void_p]),'sfizz_get_unknown_opcodes':(C.c_void_p,[C.c_void_p]),
 'sfizz_send_hdcc':(None,[C.c_void_p,C.c_int,C.c_int,C.c_float]),
 'sfizz_send_note_on':(None,[C.c_void_p,C.c_int,C.c_int,C.c_int]),
 'sfizz_send_note_off':(None,[C.c_void_p,C.c_int,C.c_int,C.c_int]),
 'sfizz_enable_freewheeling':(None,[C.c_void_p]),
 'sfizz_render_block':(None,[C.c_void_p,C.POINTER(C.POINTER(C.c_float)),C.c_int,C.c_int]),
}
for name,(result,args) in signatures.items():getattr(lib,name).restype=result;getattr(lib,name).argtypes=args
libc=C.CDLL(None);libc.free.argtypes=[C.c_void_p]
presets=json.loads((root/'Content/presets.json').read_text())
records=[]
for index in (0,6,14,20,25):
 p=lib.sfizz_create_synth()
 try:
  lib.sfizz_set_sample_rate(p,48000);lib.sfizz_set_samples_per_block(p,128);lib.sfizz_set_num_voices(p,256)
  start=time.perf_counter();assert lib.sfizz_load_file(p,str(root/'Content'/presets[index]['sfz']).encode())
  op=lib.sfizz_get_unknown_opcodes(p);unknown=C.string_at(op).decode() if op else '';libc.free(op)
  assert not unknown,unknown
  for cc,val in [(74,.8),(71,.1),(72,.1),(73,0)]+[(20+i,.5) for i in range(4)]:lib.sfizz_send_hdcc(p,0,cc,val)
  lib.sfizz_enable_freewheeling(p);lib.sfizz_send_note_on(p,0,60,100)
  b=np.zeros((8,128),np.float32);ptr=(C.POINTER(C.c_float)*8)(*[row.ctypes.data_as(C.POINTER(C.c_float)) for row in b]);blocks=[]
  for n in range(1125):
   if n==562:lib.sfizz_send_note_off(p,0,60,0)
   lib.sfizz_render_block(p,ptr,8,128);blocks.append(b.copy())
  audio=np.concatenate(blocks,axis=1);assert np.isfinite(audio).all();assert np.max(np.abs(audio))>.001
  rec=dict(preset=index+1,regions=lib.sfizz_get_num_regions(p),unknown_opcodes=unknown,peak=float(np.max(np.abs(audio))),seconds=time.perf_counter()-start)
  records.append(rec);print(rec,flush=True)
 finally:lib.sfizz_free(p)
(root/'verification/engine-probe.json').write_text(json.dumps(records,indent=2))
