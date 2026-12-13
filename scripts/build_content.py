#!/usr/bin/env python3
"""Reproducible, content-verified CC0 multisamples and SessionBloom's factory bank.

Requires the already-installed numpy and soundfile for offline sample processing.
No audio is generated or downloaded at plugin runtime.
"""
import concurrent.futures
import hashlib
import json
import math
import re
import subprocess
import sys
import urllib.parse
import urllib.request
from pathlib import Path

import numpy as np
import soundfile as sf

ROOT = Path(__file__).resolve().parents[1]
CONTENT = ROOT / 'Content'
REV = '6dd651d55dde97fd4028699be9d4481f26917891'
BASE = f'https://raw.githubusercontent.com/sgossner/VSCO-2-CE/{REV}/'
SOURCES = {
    'piano': ('VSUpright1.sfz', False),
    'violin': ('ViolinEnsSusVib.sfz', True),
    'cello': ('CelloEnsSusVib.sfz', True),
    'horn': ('FHornSus.sfz', True),
    'flute': ('FluteSusVib.sfz', True),
    'harp': ('Harp.sfz', False),
    'glock': ('Glockenspiel.sfz', False),
    'marimba': ('Marimba.sfz', False),
    'pizz': ('ViolinEnsPizz.sfz', False),
    'bass': ('ContrabassPizz.sfz', False),
    'organ': ('OrganQuiet.sfz', True),
}


def fetch(path, destination):
    if not destination.exists():
        destination.parent.mkdir(parents=True, exist_ok=True)
        partial = destination.with_suffix(destination.suffix+'.part')
        process = subprocess.run(['curl','--fail','--location','--silent','--show-error','--retry','2','--connect-timeout','15','--max-time','90',
                                  BASE+urllib.parse.quote(path),'-o',str(partial)],capture_output=True,text=True)
        if process.returncode:
            raise RuntimeError(f'Download failed for {path}: {process.stderr}')
        if not partial.exists() or partial.stat().st_size == 0:
            raise RuntimeError(f'Empty download: {path}')
        partial.replace(destination)
    return destination.read_bytes()


def parse_sfz(text):
    text = re.sub(r'//[^\n]*', '', text)
    sections = re.split(r'<(control|global|master|group|region)>', text)
    control, global_values, group, regions = {}, {}, {}, []
    for tag, body in zip(sections[1::2], sections[2::2]):
        values = {k: v.strip() for k, v in re.findall(r'(\w+)\s*=\s*(.*?)(?=\s+\w+\s*=|$)', body, flags=re.S)}
        if tag == 'control':
            control.update(values)
        elif tag == 'global':
            global_values = values
        elif tag in ('master', 'group'):
            group = {**global_values, **values}
        else:
            regions.append({**global_values, **group, **values})
    if not regions or any('sample' not in r for r in regions):
        raise ValueError('Invalid SFZ: no playable regions')
    return control.get('default_path', '').replace('\\', '/'), regions


def acquire():
    tree = json.loads((ROOT / 'downloads/vsco-sfz-tree.json').read_text())
    if tree.get('truncated'):
        raise RuntimeError('Source inventory is truncated')
    blobs = {x['path']: x for x in tree['tree'] if x['type'] == 'blob'}
    source_regions, jobs = {}, {}
    for source, (filename, sustain) in SOURCES.items():
        text = fetch(filename, ROOT / 'downloads' / filename).decode('utf-8-sig')
        prefix, regions = parse_sfz(text)
        for r in regions:
            path = prefix + r['sample'].replace('\\', '/')
            if path not in blobs:
                raise RuntimeError(f'Missing source from pinned inventory: {path}')
            jobs[path] = blobs[path]
            r['_source'] = path
        source_regions[source] = regions
    print(f'Fetching {len(jobs)} verified samples; raw {sum(x["size"] for x in jobs.values())/2**20:.1f} MiB', flush=True)

    def sample_job(item):
        path, blob = item
        raw_file = ROOT / 'downloads/samples' / (blob['sha'] + '.wav')
        data = fetch(path, raw_file)
        if len(data) != blob['size'] or hashlib.sha1(f'blob {len(data)}\0'.encode() + data).hexdigest() != blob['sha']:
            raise RuntimeError(f'Git content hash failed: {path}')
        audio, rate = sf.read(raw_file, dtype='float32', always_2d=True)
        if not len(audio) or not np.isfinite(audio).all() or np.max(np.abs(audio)) < 1e-7:
            raise RuntimeError(f'Empty or corrupt audio: {path}')
        destination = CONTENT / 'Samples' / (blob['sha'] + '.flac')
        destination.parent.mkdir(parents=True, exist_ok=True)
        if not destination.exists():
            sf.write(destination, audio, rate, subtype='PCM_24')
        # Full decode of the delivered content is distinct from the downloaded source.
        decoded, sr = sf.read(destination, dtype='float32', always_2d=True)
        if sr != rate or decoded.shape != audio.shape or np.max(np.abs(decoded-audio)) > 2e-7:
            raise RuntimeError(f'Lossless conversion failed: {path}')
        return path, dict(file='Samples/' + destination.name, frames=len(audio), rate=rate,
                          peak=float(np.max(np.abs(audio))), source=BASE+urllib.parse.quote(path),
                          source_sha256=hashlib.sha256(data).hexdigest(),
                          sha256=hashlib.sha256(destination.read_bytes()).hexdigest(), license='CC0-1.0')

    records = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
        for i, (path, record) in enumerate(pool.map(sample_job, jobs.items()), 1):
            records[path] = record
            if i % 30 == 0:
                print(f'Converted and verified {i}/{len(jobs)}', flush=True)
    mapped = {}
    for source, regions in source_regions.items():
        largest = max(records[r['_source']]['peak'] * 10**(float(r.get('volume', 0))/20) for r in regions)
        trim = -14 - 20*math.log10(largest)
        converted = []
        for original in regions:
            r = {k:v for k,v in original.items() if not k.startswith('_') and k not in ('group_label', 'ampeg_dynamic', 'ampeg_release', 'ampeg_attack')}
            meta = records[original['_source']]
            r['sample'] = '../' + meta['file']
            r['volume'] = f'{float(r.get("volume", 0)) + trim:.4f}'
            r['ampeg_attack'] = '0.003'
            r['ampeg_release'] = '0.35' if source in ('piano','glock','marimba') else '0.7'
            if SOURCES[source][1] and meta['frames'] > meta['rate'] * 0.5:
                r.update(loop_mode='loop_continuous', loop_start=str(int(meta['frames']*0.33)),
                         loop_end=str(int(meta['frames']*0.72)), loop_crossfade='0.07')
            converted.append(r)
        mapped[source] = converted
    return mapped, list(records.values())


def synthetic_sources():
    result, manifest = {}, []
    rate = 48000
    roots = list(range(24, 97, 6))
    for kind in ('velvet', 'air', 'glass', 'tine', 'sub', 'pulse'):
        regions = []
        for root in roots:
            duration = 6 if kind in ('tine','glass') else 4
            t = np.arange(rate * duration, dtype=np.float64)/rate
            frequency = 440 * 2**((root-69)/12)
            channels = []
            for channel in range(2):
                sign = -1 if channel == 0 else 1
                f = frequency * 2**(sign*2.3/1200) if kind not in ('sub','tine') else frequency
                if kind == 'sub':
                    y = np.sin(2*np.pi*f*t) + 0.16*np.sin(4*np.pi*f*t)
                elif kind == 'tine':
                    y = np.sin(2*np.pi*f*t + 1.4*np.exp(-t*2.3)*np.sin(2*np.pi*f*2*t)) * np.exp(-t*0.8)
                    y += .16*np.sin(2*np.pi*f*7*t)*np.exp(-t*4) if f*7 < 21000 else 0
                elif kind == 'glass':
                    y = np.zeros_like(t)
                    for ratio, strength in ((1,1),(2.01,.32),(2.76,.18),(4.03,.11),(5.42,.06)):
                        if f*ratio < 21000:
                            y += strength*np.sin(2*np.pi*f*ratio*t)*np.exp(-t*(.35+ratio*.16))
                else:
                    y = np.zeros_like(t)
                    for harmonic in range(1, min(45,int(21000/f))+1):
                        if kind == 'pulse' and harmonic % 2 == 0:
                            continue
                        amp = (1/harmonic**1.5) if kind == 'velvet' else (1/harmonic**1.2)
                        if kind == 'air':
                            amp *= .2 + math.exp(-((harmonic*f-1250)/700)**2)
                        phase = .035*np.sin(2*np.pi*(.11+harmonic*.013)*t + channel*.8)
                        y += amp*np.sin(2*np.pi*harmonic*f*t + phase)
                    y *= 1 + .06*np.sin(2*np.pi*.37*t + channel)
                channels.append(y)
            audio = np.stack(channels, axis=1)
            audio /= max(1., float(np.max(np.abs(audio))))
            audio *= .42
            audio[:240] *= np.linspace(0, 1, 240)[:,None]
            audio[-960:] *= np.linspace(1, 0, 960)[:,None]
            dest = CONTENT / 'Samples' / f'{kind}-{root}.flac'
            sf.write(dest, audio, rate, subtype='PCM_24')
            r = dict(sample='../Samples/'+dest.name, pitch_keycenter=str(root),
                     lokey=str(0 if root==roots[0] else root-3),
                     hikey=str(127 if root==roots[-1] else root+2),
                     volume='-8', ampeg_attack='0.006', ampeg_release='0.6')
            if kind not in ('tine','glass'):
                r.update(loop_mode='loop_continuous',loop_start=str(rate),loop_end=str(rate*3),loop_crossfade='0.08')
            regions.append(r)
            manifest.append(dict(file='Samples/'+dest.name,frames=len(audio),rate=rate,
                                 sha256=hashlib.sha256(dest.read_bytes()).hexdigest(),source='SessionBloom deterministic synthesis',license='CC0-1.0'))
        result[kind] = regions
    return result, manifest


def layer(source, level=0, pan=0, tune=0, attack=0, release=0, cutoff=19000):
    return dict(source=source, level=level, pan=pan, tune=tune, attack=attack, release=release, cutoff=cutoff)


def presets():
    L = layer
    # Each patch is voiced as an instrument: different source combinations,
    # envelope behavior, registers and stereo placement, not cosmetic duplicates.
    data = [
      ('Felt Afterglow','Keys',[L('piano',0,0,0,0,.3,6500),L('velvet',-20,0,0,.2,.9,2500)],.62,.06,.08,.22,0),
      ('Session Grand','Keys',[L('piano',0),L('glass',-25,0,12,0,.5)],.91,.02,.03,.16,0),
      ('Midnight Tines','Keys',[L('tine',1),L('piano',-17,0,0,0,.2,2400),L('velvet',-26,0,0,.3,.6)],.8,.1,.34,.27,.13),
      ('Paper Lantern','Keys',[L('piano',-3,-.15,0,.035,.5,3800),L('harp',-9,.2,12,.005,.6),L('air',-22,0,0,.8,1.4)],.72,.2,.18,.46,.15),
      ('Soft Focus Organ','Keys',[L('organ',0),L('velvet',-10,-.3,-12,.03,.2),L('air',-14,.3,12,.03,.3)],.7,.22,.5,.25,0),
      ('Blue Hour Clavier','Keys',[L('marimba',-3,-.2),L('tine',-4,.2,12),L('piano',-12,0,-12)],.85,.07,.13,.32,.24),
      ('Glass Conservatory','Pads',[L('violin',-4,-.22,0,.7,1.8),L('velvet',-5,.22,0,1.0,2),L('air',-12,0,12,1.6,2.5),L('glass',-18,0,12,.05,1.6)],.72,.32,.4,.61,.17),
      ('Velvet Horizon','Pads',[L('velvet',0,-.3,0,.6,2.2),L('velvet',-5,.3,.07,1.3,2.1),L('sub',-12,0,-12,.7,.8)],.55,.38,.53,.52,.12),
      ('Boreal Choir','Pads',[L('air',-1,-.28,0,.9,2.5),L('flute',-8,.28,-12,1.2,1.8),L('organ',-16,0,0,1.8,2.6)],.63,.4,.32,.67,.22),
      ('Silver Halation','Pads',[L('glass',-6,-.3,0,.3,2.5),L('air',-4,.3,0,1.2,3),L('velvet',-9,0,-12,.8,2)],.85,.28,.24,.71,.3),
      ('Amber Memory','Pads',[L('cello',-2,-.25,12,.4,1.8,5500),L('velvet',-6,.25,0,.8,2.8,4000),L('tine',-18,0,12,.1,.8)],.54,.25,.44,.55,.1),
      ('Orbiting Brass','Pads',[L('horn',-3,-.2,0,.8,1.7,7500),L('pulse',-7,.2,0,.5,2.5,4800),L('air',-14,0,12,1.6,2.4)],.64,.4,.35,.58,.25),
      ('Quiet Satellites','Pads',[L('flute',-3,-.35,-12,.6,1.7),L('glass',-10,.35,0,.2,1.2),L('velvet',-6,0,0,1.2,2.4)],.75,.5,.29,.7,.34),
      ('Tape Cathedral','Pads',[L('organ',-2,-.25,0,.6,2.5),L('cello',-8,.25,0,.9,2.2),L('air',-12,0,12,1.4,3),L('sub',-16,0,-12,.4,1)],.58,.35,.6,.72,.12),
      ('Prism Bells','Bells & Plucks',[L('glock',-2,-.12),L('glass',-5,.22,0,0,1),L('tine',-16,0,-12)],.92,.12,.15,.56,.26),
      ('Harp in the Rain','Bells & Plucks',[L('harp',0,-.15),L('glass',-15,.25,12,0,1.5),L('air',-24,0,0,.4,1.5)],.84,.17,.12,.53,.3),
      ('Ceramic Steps','Bells & Plucks',[L('marimba',0,-.2),L('pizz',-9,.2,0,0,.05),L('tine',-19,0,12)],.88,.04,.08,.24,.4),
      ('Clockwork Garden','Bells & Plucks',[L('pizz',-2,-.25),L('harp',-8,.25,12),L('pulse',-16,0,0,0,0,1800)],.75,.2,.24,.36,.32),
      ('Chamber Silk','Orchestral',[L('violin',0,-.28,0,.08,.6),L('cello',-6,.28,-12,.06,.5)],.83,.12,.16,.39,0),
      ('Lowwood Ensemble','Orchestral',[L('cello',0,-.22,0,.1,.7),L('bass',-14,.2,0),L('velvet',-16,.2,0,.15,.6,2800)],.71,.09,.12,.32,.05),
      ('Golden Horns','Orchestral',[L('horn',0,-.18,0,.02,.25),L('horn',-12,.3,.06,.035,.3),L('velvet',-16,0,0,.06,.3)],.91,.06,.12,.31,0),
      ('Bamboo & Air','Orchestral',[L('flute',0,-.2,0,.04,.3),L('air',-18,.2,0,.15,.7),L('harp',-23,0,-12)],.88,.17,.08,.47,.19),
      ('Pizzicato Postcard','Orchestral',[L('pizz',0,-.25),L('bass',-10,.25,-12),L('marimba',-16,0,0)],.94,.02,.08,.3,.12),
      ('Evening Score','Orchestral',[L('violin',-3,-.3,0,.2,.8),L('horn',-10,.3,0,.2,.7),L('cello',-5,0,-12,.15,.7),L('flute',-18,.2,12,.3,.9)],.77,.15,.22,.47,.1),
      ('Velour Bass','Bass',[L('sub',1,0,0,0,.05),L('velvet',-9,0,0,0,.08,2200)],.48,.03,.05,.06,0),
      ('Wood & Wire','Bass',[L('bass',0),L('sub',-9,0,0,0,.06),L('tine',-20,0,12)],.76,.02,.07,.12,0),
      ('Night Drive','Bass',[L('pulse',-1,-.06,0,0,.1,3500),L('sub',-5,0,-12),L('velvet',-12,.12,.06,0,.13,2600)],.66,.12,.22,.12,.14),
      ('Carbon Reed','Bass',[L('cello',-6,-.15,-12,0,.12,2500),L('sub',0),L('horn',-17,.15,-12,.02,.15,2300)],.57,.08,.09,.18,.08),
      ('Museum of Rain','Textures',[L('piano',-7,-.3,12,.7,1.8,4500),L('glass',-6,.3,-12,.35,2),L('air',-8,0,0,1.8,3),L('harp',-14,0,0,.15,1)],.67,.65,.46,.74,.4),
      ('Lunar Machinery','Textures',[L('pulse',-6,-.35,-12,.25,1),L('glass',-4,.35,7,.2,1.7),L('organ',-12,0,0,.7,1.8),L('air',-14,0,12,1.6,2)],.62,.8,.36,.66,.5),
      ('Static Flowers','Textures',[L('glock',-10,-.3,-12,.15,1.5),L('violin',-7,.3,0,1,2.3),L('air',-3,0,0,1.5,2.8),L('velvet',-11,0,7,.7,2)],.71,.62,.48,.77,.32),
      ('After the Last Train','Textures',[L('cello',-4,-.22,0,1,2.5),L('organ',-9,.22,-12,1.5,3),L('glass',-11,.35,12,.7,2.5),L('flute',-14,-.35,0,1.8,3)],.52,.55,.5,.8,.28),
    ]
    calibration_file = CONTENT / 'calibration.json'
    calibration = json.loads(calibration_file.read_text()) if calibration_file.exists() else {}
    output = []
    for number, (name,category,layers,timbre,motion,chorus,space,delay) in enumerate(data):
        identity = f'{number+1:02d}-' + re.sub(r'[^a-z0-9]+','-',name.lower()).strip('-')
        params = dict(timbre=timbre,motion=motion,attack=0,release=.12,chorus=chorus,space=space,width=.8,level=-3,delay=delay,division=2)
        for i in range(4):
            item = layers[i] if i < len(layers) else dict(level=-60,pan=0,tune=0)
            params.update({f'layer{i+1}Gain':item['level'],f'layer{i+1}Pan':item['pan'],f'layer{i+1}Tune':item['tune'],f'layer{i+1}On':1 if i < len(layers) else 0})
        output.append(dict(id=identity,name=name,category=category,output_trim_db=calibration.get(identity,0),
                           description=' + '.join(x['source'].upper() for x in layers),
                           sfz=f'Programs/{identity}.sfz',layers=layers,parameters=params))
    assert len(output)==32 and len({p['id'] for p in output})==32
    return output


def build():
    CONTENT.mkdir(exist_ok=True)
    sources, manifest = acquire()
    synths, generated = synthetic_sources()
    sources.update(synths)
    bank = presets()
    (CONTENT / 'Programs').mkdir(exist_ok=True)
    for p in bank:
        lines = ['// SessionBloom original patch; CC0 source recordings.','<control> set_cc74=100 set_cc71=0 set_cc73=0 set_cc72=0 set_cc20=64 set_cc21=64 set_cc22=64 set_cc23=64','<global> bend_up=200 bend_down=-200 amp_veltrack=75']
        for i, part in enumerate(p['layers']):
            lines.append('<group>')
            for original in sources[part['source']]:
                r = dict(original)
                r['output'] = str(i)
                r['tune'] = str(float(r.get('tune',0))-1200)
                r[f'pitch_oncc{20+i}'] = '2400'
                r[f'pitch_smoothcc{20+i}'] = '35'
                # At full Timbre the cutoff is the patch's ceiling; lower values
                # soften the filter over four octaves without an artificial boost.
                r.update(fil_type='lpf_2p',cutoff=str(part['cutoff']/16),cutoff_oncc74='4800',cutoff_smoothcc74='30',
                         resonance='0',pitchlfo_freq=str(4.2+i*.23),pitchlfo_depth_oncc1='28',pitchlfo_depth_oncc71='7',
                         amplfo_freq=str(.18+i*.11),amplfo_depth_oncc71='2.5',ampeg_attack_oncc73='3',ampeg_release_oncc72='5')
                r['ampeg_attack'] = str(float(r.get('ampeg_attack',.003))+part['attack'])
                r['ampeg_release'] = str(float(r.get('ampeg_release',.6))+part['release'])
                lines.append('<region> ' + ' '.join(f'{k}={v}' for k,v in r.items()))
        (CONTENT / p['sfz']).write_text('\n'.join(lines)+'\n')
    (CONTENT / 'presets.json').write_text(json.dumps(bank,indent=2)+'\n')
    (CONTENT / 'manifest.json').write_text(json.dumps(dict(source_revision=REV,samples=manifest+generated),indent=2)+'\n')
    (CONTENT / 'SOURCE-NOTICES.txt').write_text('SessionBloom factory sound library\n\nAcoustic recordings: VSCO 2 Community Edition, Sam Gossner and Simon Dalzell; sample cutting by Elan Hickler / Soundemote. CC0-1.0.\nhttps://github.com/sgossner/VSCO-2-CE/tree/'+REV+'\n\nSynthetic recordings: original deterministic SessionBloom synthesis, CC0-1.0.\nPatch design and software: SessionBloom, AGPL-3.0-or-later.\n\nSource URLs, source SHA-256 and delivered FLAC SHA-256 are in manifest.json. FLAC conversion retains source rate, channel count and 24-bit precision. Sustain looping and patch voicing are SessionBloom modifications.\n')
    license_data=fetch('LICENSE', ROOT / 'downloads/VSCO-LICENSE')
    (CONTENT / 'CC0-LICENSE.txt').write_bytes(license_data)
    count=sum(1 for _ in (CONTENT/'Samples').iterdir())
    size=sum(p.stat().st_size for p in CONTENT.rglob('*') if p.is_file())
    print(json.dumps(dict(presets=len(bank),samples=count,content_mib=round(size/2**20,2))),flush=True)


if __name__ == '__main__':
    if '--self-test' in sys.argv:
        _,r=parse_sfz('<control> default_path=path with spaces/\n<global> volume=-3\n<group> lovel=1\n<region> sample=a.wav key=60\n')
        assert r[0]['volume']=='-3' and r[0]['sample']=='a.wav'
        try: parse_sfz('<control>')
        except ValueError: pass
        else: raise AssertionError('Empty input accepted')
        assert len(presets())==32
        print('content self-check passed')
    else:
        build()
