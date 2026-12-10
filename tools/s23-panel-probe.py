#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later

"""Measure delivered panel frames during a bounded guest home-screen gesture.
Run on the phone (Termux), with adb connected and iDroid booted.
No screenshots, no persistent guest settings; ends on the home screen.
Counts unique delivered frames, not GPU render FPS or display refresh.
"""
import json
import socket
import statistics
import struct
import subprocess
import threading
import time

from panel import read_message, touch, KEY

def guest_log(name):
    return subprocess.check_output(
        ["adb", "exec-out", "run-as", "dev.idroid.panel", "cat", "files/"+name],
        text=True, errors="replace")

def compositor_failures(log):
    return sum("backboardd" in line and any(
        tag in line for tag in ("abort_with_payload", "guest breakpoint", "guest fault"))
        for line in log.splitlines())

def main():
    before = guest_log("ikernel.log")
    with socket.create_connection(("127.0.0.1", 27042), timeout=5) as s:
        s.settimeout(8)
        frames = []
        power = [None]
        ended = threading.Event()
        def receive():
            try:
                while True:
                    kind, f = read_message(s)
                    if kind == "frame":
                        frames.append((time.monotonic(), f[2]))
                    elif kind == "power":
                        power[0] = f
            except (OSError, EOFError, AssertionError):
                ended.set()
        t=threading.Thread(target=receive, daemon=True)
        t.start()
        def home():
            for down in (1,0):
                s.sendall(struct.pack("<5I",KEY,0x0C,0x40,down,0))
                time.sleep(.08)
        # Do not mistake a dead or sleeping panel for slow rendering.
        deadline=time.monotonic()+3
        while not frames and power[0] is None and not ended.is_set() and time.monotonic()<deadline:
            time.sleep(.05)
        if power[0] is False:
            for down in (1,0):
                s.sendall(struct.pack("<5I",KEY,0x0C,0x30,down,0))
                time.sleep(.08)
        home()
        deadline=time.monotonic()+5
        while not frames and not ended.is_set() and time.monotonic()<deadline:
            time.sleep(.05)
        if not frames:
            print(json.dumps({"valid":False,"reason":"no initial panel frame","panel_on":power[0],"link_closed":ended.is_set()}))
            raise SystemExit(2)
        time.sleep(1)
        results=[]
        for start,end in ((.8,.2),(.2,.8),(.8,.2),(.2,.8)):
            begin=time.monotonic()
            touch(s,0,start,.55)
            for i in range(1,31):
                time.sleep(.016)
                touch(s,1,start+(end-start)*i/30,.55)
            touch(s,2,end,.55)
            time.sleep(.8)
            finish=time.monotonic()
            ts=[at for at,_ in frames if begin<=at<=finish]
            gaps=[(b-a)*1000 for a,b in zip(ts,ts[1:])]
            results.append({"frames":len(ts),"window_s":round(finish-begin,3),
              "delivered_fps":round(len(ts)/(finish-begin),2),
              "median_frame_gap_ms":round(statistics.median(gaps),2) if gaps else None,
              "max_frame_gap_ms":round(max(gaps),2) if gaps else None})
        home()
        print(json.dumps({"valid":any(g["frames"] for g in results) and not ended.is_set(),"gestures":results,"link_closed":ended.is_set(),
              "compositor_faults_before":compositor_failures(before),
              "compositor_faults_after":compositor_failures(guest_log("ikernel.log"))},indent=2))
if __name__=="__main__":
    main()
