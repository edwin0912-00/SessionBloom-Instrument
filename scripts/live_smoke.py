#!/usr/bin/env python3
"""MIDI playback/automation proof in our isolated Ableton test set."""
import json
import gzip
import sys
import time
import xml.etree.ElementTree as ET
from pathlib import Path
from live_client import command

root=Path(__file__).resolve().parents[1]
def call(kind,**params):
    reply=command(kind,**params)
    if reply.get('status')!='success' or 'error' in reply.get('result',{}):
        raise RuntimeError(f'{kind}: {reply}')
    return reply['result']

session=call('get_session_path')
assert str(root/'verification') in session['path'],session
info=call('get_device_parameters',track_index=0,device_index=0)
assert info['device_name']=='SessionBloom'
if '--reopen' not in sys.argv and '--existing' not in sys.argv:
    track=call('get_track_info',track_index=0)
    assert not track['clip_slots'][0]['has_clip'],'Will not overwrite an existing clip'
    call('set_track_name',track_index=0,name='SessionBloom - Felt Afterglow')
    call('create_clip',track_index=0,clip_index=0,length=8)
    notes=[]
    for i,chord in enumerate(((48,55,59,64),(45,52,55,60),(41,48,52,57),(43,50,55,62))):
        notes.extend(dict(pitch=n,start_time=i*2.,duration=1.6,velocity=82+i*4,mute=False) for n in chord)
    call('add_notes_to_clip',track_index=0,clip_index=0,notes=notes)
    call('set_clip_name',track_index=0,clip_index=0,name='SessionBloom playback test')
    timbre=next(x for x in info['parameters'] if x['name']=='Timbre')
    call('set_device_parameter',track_index=0,device_index=0,parameter_index=timbre['index'],value=.73)
else:
    timbre=next(x for x in info['parameters'] if x['name']=='Timbre')
    if '--reopen' in sys.argv:
        document=ET.fromstring(gzip.decompress(Path(session['path']).read_bytes()))
        saved=[]
        for node in document.findall('.//Vst3Preset/ProcessorState'):
            raw=bytes.fromhex(''.join((node.text or '').split()))
            start=raw.find(b'<SessionBloom')
            if start>=0:saved.append(ET.fromstring(raw[start:].split(b'\0')[0]))
        assert len(saved)==1,'Expected our one instrument in native set'
        expected=float(next(x.get('value') for x in saved[0] if x.get('id')=='timbre'))
        assert abs(timbre['value']-expected)<.002,timbre
    assert call('get_track_info',track_index=0)['clip_slots'][0]['has_clip']
meters=[]
try:
    call('fire_clip',track_index=0,clip_index=0)
    for _ in range(8):
        time.sleep(.35)
        meters.append(call('get_track_output_meter',track_index=0))
finally:
    call('stop_clip',track_index=0,clip_index=0)
    call('stop_playback')
assert max(float(m.get('output_meter_left',0)) for m in meters)>.001,meters
result=dict(session=session,device='SessionBloom VST3',parameters=info['parameter_count'],timbre=timbre['value'],meters=meters,
            native_audio='nonzero live track meter during MIDI clip playback',
            state='native save/reopen retained recorded timbre and MIDI clip' if '--reopen' in sys.argv else 'current timbre and MIDI clip recorded; user settings preserved')
name='live-reopen.json' if '--reopen' in sys.argv else 'live-playback.json'
(root/'verification'/name).write_text(json.dumps(result,indent=2))
print(json.dumps(result,indent=2))
