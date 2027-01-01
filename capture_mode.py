#!/usr/bin/env python3
"""Capture a real two-engine call, through DTE bytes and orderly LAPM release.

No dial tone or external telephone line is present in the closed-loop bearer.
The WAV simply expands the exact transmitted µ-law codewords; no fabricated
training, time stretching, or concatenated canned tones.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import random
import re
import struct
import subprocess
import sys
import time
import wave

ROOT=Path(os.environ.get("V90MODEM_ROOT",Path.home()/"v90modem")).resolve()
sys.path.insert(0,str(ROOT/'tools'))
from test_lapm_orderly_release import Peer, write_all, FRAME

def ulaw(code):
    u=~code&255
    m=(((u&15)*8+132)<<((u>>4)&7))-132
    return -m if u&128 else m

def run(directory,mode):
    directory.mkdir(parents=True,exist_ok=False)
    peers=[]
    capture=[bytearray(),bytearray()]
    report={"mode":mode,"source_commit":subprocess.check_output(["git","-C",str(ROOT),"rev-parse","HEAD"],text=True).strip(),"peer_sha256":hashlib.sha256((ROOT/"v90_engine_peer").read_bytes()).hexdigest()}
    try:
        for side in ("caller","answerer"):
            # Peer sets its own V.90 role only for v90; keep the explicit
            # role for V.92's PCM bearer as well.
            os.environ["ME_V90_ROLE"]="analogue" if side=="caller" else "digital"
            p=Peer(directory,side,mode,False,"v42bis",True)
            peers.append(p)
            if mode=="v92": p.command(b"AT+PIG=0")
        caller,answerer=peers
        tx=[bytes([255])*FRAME]*2
        def pump(n=1):
            nonlocal tx
            for _ in range(n):
                tx=[caller.step(tx[1]),answerer.step(tx[0])]
                for i,p in enumerate(peers):
                    capture[i].extend(tx[i]);p.poll()
        for _ in range(60*50):
            pump()
            if all(b"CONNECT" in p.ctrl_rx for p in peers):
                break
        else:
            raise AssertionError("no CONNECT")
        report["connect_s"]=len(capture[0])/8000
        rates=[int(re.search(rb"CONNECT\s+(\d+)",p.ctrl_rx)[1]) for p in peers]
        report["upstream"],report["downstream"]=rates
        expected={"v32bis":[14400,14400],"v34":[33600,33600],"v90":[31200,56000],"v92":[48000,56000]}
        assert rates==expected[mode],(mode,rates)
        payload=[random.Random(seed).randbytes(2048) for seed in (0x90,0x92)]
        for i,p in enumerate(peers):
            write_all(p.data,payload[i])
        for i in range(1000):
            pump()
            if all(len(p.data_rx)>=2048 for p in peers):
                break
            if i%8==0:time.sleep(.001)
        for i,p in enumerate(peers):
            assert p.data_rx==payload[1-i], (i,len(p.data_rx))
        pump(100)
        assert all(p.data_rx==payload[1-i] for i,p in enumerate(peers))
        report["payload_each_direction"]=2048
        report["payload_sha256"]=[hashlib.sha256(x).hexdigest() for x in payload]
        report["ath_s"]=len(capture[0])/8000
        caller.command(b"ATH")
        for i in range(1500):
            pump()
            if b"NO CARRIER" in answerer.ctrl_rx:
                break
            if i%8==0:time.sleep(.001)
        else:
            raise AssertionError("no remote NO CARRIER")
        pump(25)
        assert all(p.data_rx==payload[1-i] for i,p in enumerate(peers))
        report["release_s"]=len(capture[0])/8000
    finally:
        for p in peers:p.close()
    log=[p.log.read_text(errors="replace") for p in peers]
    assert all("V.42 LAPM connected" in x for x in log)
    assert "V.42 LAPM DISC confirmed" in log[0] and "V.42 LAPM peer DISC answered with UA" in log[1]
    if mode=="v32bis":
        assert "V.32bis training complete: rate=14400 mod=V32BIS" in log[1]
    if mode=="v92":
        assert "V.92 startup complete (upstream PCM 48000 bps, downstream PCM 56000 bps)" in log[1]
    report["orderly_lapm_release"]=True
    report["samples"]=len(capture[0])
    assert len(capture[0])==len(capture[1])
    for i,name in enumerate(("caller","answerer")):
        (directory/(name+".ulaw")).write_bytes(capture[i])
    with wave.open(str(directory/"native-call-stereo.wav"),"wb") as f:
        f.setnchannels(2);f.setsampwidth(2);f.setframerate(8000)
        f.writeframes(b''.join(struct.pack('<hh',ulaw(a),ulaw(b)) for a,b in zip(*capture)))
    with wave.open(str(directory/"native-call-mono.wav"),"wb") as f:
        f.setnchannels(1);f.setsampwidth(2);f.setframerate(8000)
        f.writeframes(b''.join(struct.pack('<h',(ulaw(a)+ulaw(b))//2) for a,b in zip(*capture)))
    (directory/"result.json").write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("out",type=Path);p.add_argument("--mode",choices=("v32bis","v34","v90","v92"),default="v90")
    args=p.parse_args();run(args.out,args.mode)
