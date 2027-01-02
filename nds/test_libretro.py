#!/usr/bin/env python3
"""Headless DS ROM test with a native DeSmuME libretro core (no BIOS files).

Usage: python3 nds/test_libretro.py CORE ROM [--out PATH] [--frames 1500]
The ROM publishes a compact test mailbox in shared NTR RAM. If a core does
not expose system RAM, the harness still writes video/audio for inspection,
but refuses to report payload success.
"""
import argparse
import array
import ctypes as C
import pathlib
import struct
import wave

p = argparse.ArgumentParser()
p.add_argument('core'); p.add_argument('rom')
p.add_argument('--out', default='/tmp/baud-nds-test')
p.add_argument('--frames', type=int, default=1500)
p.add_argument('--redial', action='store_true', help='also select next DIL profile and redial without reboot')
a = p.parse_args()
core = C.CDLL(str(pathlib.Path(a.core).resolve()))
out = pathlib.Path(a.out); out.mkdir(parents=True, exist_ok=True)
class Game(C.Structure):
    _fields_=[('path', C.c_char_p),('data',C.c_void_p),('size',C.c_size_t),('meta',C.c_char_p)]
class Geometry(C.Structure):
    _fields_=[('base_width',C.c_uint),('base_height',C.c_uint),('max_width',C.c_uint),('max_height',C.c_uint),('aspect_ratio',C.c_float)]
class Timing(C.Structure):
    _fields_=[('fps',C.c_double),('sample_rate',C.c_double)]
class AVInfo(C.Structure):
    _fields_=[('geometry',Geometry),('timing',Timing)]
class SystemInfo(C.Structure):
    _fields_=[('library_name',C.c_char_p),('library_version',C.c_char_p),('valid_extensions',C.c_char_p),('need_fullpath',C.c_bool),('block_extract',C.c_bool)]
class Var(C.Structure): _fields_=[('key',C.c_char_p),('value',C.c_char_p)]
ENV=C.CFUNCTYPE(C.c_bool,C.c_uint,C.c_void_p)
VIDEO=C.CFUNCTYPE(None,C.c_void_p,C.c_uint,C.c_uint,C.c_size_t)
SAMPLE=C.CFUNCTYPE(None,C.c_int16,C.c_int16)
BATCH=C.CFUNCTYPE(C.c_size_t,C.c_void_p,C.c_size_t)
POLL=C.CFUNCTYPE(None)
INPUT=C.CFUNCTYPE(C.c_int16,C.c_uint,C.c_uint,C.c_uint,C.c_uint)
opts={}; fmt=0; frame=0; image=None; audio=bytearray(); keys=set(); passed_calls=[]; redial_at=None; pass_read=None
system_path=str(out.resolve()).encode()
@ENV
def env(cmd, data):
    global fmt
    if cmd in (9,31): C.cast(data,C.POINTER(C.c_char_p))[0]=system_path; return True
    if cmd==3: C.cast(data,C.POINTER(C.c_bool))[0]=True; return True
    if cmd==10: fmt=C.cast(data,C.POINTER(C.c_int))[0]; return fmt in (0,1,2)
    if cmd==16:
        v=C.cast(data,C.POINTER(Var)); i=0
        while v[i].key:
            spec=v[i].value or b''; opts[v[i].key]=spec.split(b'; ',1)[-1].split(b'|')[0]; i+=1
        return True
    if cmd==15:
        v=C.cast(data,C.POINTER(Var))[0]
        if v.key in opts: v.value=opts[v.key]; return True
        return False
    if cmd==17: C.cast(data,C.POINTER(C.c_bool))[0]=False; return True
    if cmd in (11,18,35,36,37): return True
    return False
@VIDEO
def video(data,w,h,pitch):
    global image
    if data: image=(C.string_at(data,h*pitch),w,h,pitch,fmt)
@SAMPLE
def sample(l,r): audio.extend(struct.pack('<hh',l,r))
@BATCH
def batch(data,n): audio.extend(C.string_at(data,n*4)); return n
@POLL
def poll(): pass
@INPUT
def input_(port,device,index,id): return int(port==0 and device==1 and id in keys)
for name,t,cb in [('environment',ENV,env),('video_refresh',VIDEO,video),('audio_sample',SAMPLE,sample),('audio_sample_batch',BATCH,batch),('input_poll',POLL,poll),('input_state',INPUT,input_)]:
    f=getattr(core,'retro_set_'+name); f.argtypes=[t]; f(cb)
core.retro_get_system_info.argtypes=[C.POINTER(SystemInfo)]
info=SystemInfo();core.retro_get_system_info(C.byref(info));print(info.library_name,info.library_version,flush=True)
core.retro_init()
rom=pathlib.Path(a.rom).read_bytes(); buf=C.create_string_buffer(rom); g=Game(str(pathlib.Path(a.rom).resolve()).encode(),C.cast(buf,C.c_void_p),len(rom),None)
core.retro_load_game.argtypes=[C.POINTER(Game)];core.retro_load_game.restype=C.c_bool
if not core.retro_load_game(C.byref(g)): raise SystemExit('ROM failed to load')
core.retro_get_system_av_info.argtypes=[C.POINTER(AVInfo)];av=AVInfo();core.retro_get_system_av_info(C.byref(av)); print('fps',av.timing.fps,'audio',av.timing.sample_rate,flush=True)
core.retro_get_memory_data.argtypes=[C.c_uint];core.retro_get_memory_data.restype=C.c_void_p
core.retro_get_memory_size.argtypes=[C.c_uint];core.retro_get_memory_size.restype=C.c_size_t

def ppm(path):
    if image is None:return
    raw,w,h,pitch,f=image; pixels=bytearray()
    for y in range(h):
        for x in range(w):
            if f==1:
                b,g,r,_=raw[y*pitch+x*4:y*pitch+x*4+4]; pixels.extend((r,g,b))
            else:
                v=struct.unpack_from('<H',raw,y*pitch+x*2)[0]
                if f==2:r,g,b=(v>>11)&31,(v>>5)&63,v&31;pixels.extend((r*255//31,g*255//63,b*255//31))
                else:r,g,b=(v>>10)&31,(v>>5)&31,v&31;pixels.extend((r*255//31,g*255//31,b*255//31))
    path.write_bytes(f'P6\n{w} {h}\n255\n'.encode()+pixels)

fields='magic ready playing read write underruns stage samples audio_hash passed profile calls errors v8 info probe sync primary down cp p4 data up_frames up_bytes up_hash down_frames down_bytes down_hash tx_missed queue_peak work_ticks work_max blocks'.split()
ram=core.retro_get_memory_data(2); size=core.retro_get_memory_size(2);print('system RAM',hex(ram or 0),size,flush=True)
def mailbox():
    if not ram or size<0x380000+4*len(fields):return None
    return dict(zip(fields,struct.unpack('<'+'I'*len(fields),C.string_at(ram+0x380000,4*len(fields)))))
def valid(s):
    return s and s['passed'] and not s['underruns'] and not s['errors'] and s['up_frames']==28 and s['up_bytes']==7168 and s['up_hash']==0xfcdeb911 and s['down_frames']==50 and s['down_bytes']==12800 and s['down_hash']==0x42452ac5 and not s['tx_missed'] and all(s[k]==v for k,v in [('v8',1),('info',15),('probe',15),('sync',15),('primary',3),('down',15),('cp',7),('p4',63),('data',3)])
for frame in range(a.frames):
    keys.clear()
    if redial_at is not None:
        if frame==redial_at: keys.add(11) # R selects next DIL
        if frame==redial_at+15: keys.add(8) # A, new call
    core.retro_run()
    if frame%120==0:
        s=mailbox();print('frame',frame,s,flush=True)
        if frame in (0,240,720,1080):ppm(out/f'frame-{frame}.ppm')
    s=mailbox()
    if s and s['magic']==0x42415544 and s['passed'] and s['calls']>len(passed_calls) and pass_read is None:
        pass_read=s['read']
    if s and s['magic']==0x42415544 and s['passed'] and s['calls']>len(passed_calls) and pass_read is not None and s['read']-pass_read>=1024:
        if not valid(s): print('FAIL',s,flush=True); break
        if s['profile']==4 and s['audio_hash']!=0xc5a79321: print('PCM hash mismatch',s,flush=True); break
        passed_calls.append(s);pass_read=None;print('PASS',s,flush=True);ppm(out/f'pass-{s["calls"]}.ppm')
        if not a.redial or len(passed_calls)==2: break
        redial_at=frame+20
    if s and s['magic']==0x42415544 and s['errors']: print('FAIL',s,flush=True);break
ppm(out/'final.ppm')
with wave.open(str(out/'audio.wav'),'wb') as w:w.setnchannels(2);w.setsampwidth(2);w.setframerate(round(av.timing.sample_rate));w.writeframes(audio)
s=mailbox(); print('final',s,flush=True)
samples=array.array('h',audio)
if not samples or not any(samples[::2]) or not any(samples[1::2]): raise SystemExit('No stereo monitor output')
core.retro_unload_game(); core.retro_deinit()
if not valid(s) or len(passed_calls)!=(2 if a.redial else 1) or (a.redial and [q['profile'] for q in passed_calls]!=[4,0]): raise SystemExit(1)
