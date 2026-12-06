"""Exercise a standalone Windows game package. Use a private save directory for every trial."""
import argparse
import csv
import ctypes
import importlib.util
import json
import math
import re
import os
import platform
import shutil
from pathlib import Path
import subprocess
import time
from ctypes import wintypes as win
from frame_stats import distribution, frame_stats

ROOT = Path(__file__).resolve().parents[1]


def wait_for(predicate, timeout):
    end = time.monotonic()+timeout
    while time.monotonic()<end:
        value=predicate()
        if value:
            return value
        time.sleep(.05)
    raise TimeoutError("Expected game state did not appear")


def play(exe, folder, seed, duration):
    spec=importlib.util.spec_from_file_location("city_controls",ROOT/"Release/profile-city-movement.py")
    controls=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(controls)
    ui=controls.u
    ui.SendMessageTimeoutW.argtypes=[win.HWND,win.UINT,win.WPARAM,win.LPARAM,win.UINT,win.UINT,ctypes.POINTER(ctypes.c_size_t)]
    ui.SendMessageTimeoutW.restype=ctypes.c_ssize_t
    folder.mkdir()
    profile=folder/"frames.csv"
    renderer_profile=exe.parent/"PerformanceLogs/render_profile_v1.csv"
    renderer_offset=renderer_profile.stat().st_size if renderer_profile.exists() else 0
    snapshot=folder/"world.json"
    save=folder/"Reascend/personal-world.save"
    env=dict(os.environ,LOCALAPPDATA=str(folder),GAME_MONITOR_PATH=str(snapshot))
    def world_seed():
        try:
            return json.loads(snapshot.read_bytes())["worldSeed"]
        except (OSError,ValueError,KeyError):
            return None
    with (folder/"game.log").open("wb") as log:
        proc=subprocess.Popen([str(exe),"--seed="+str(seed),"--no-monitoring-launch",
            "--fps=unlimited","--vsync=off","--profile-gpu","--profile-stages","--frame-profile="+str(profile)],cwd=exe.parent,
            env=env,stdout=log,stderr=subprocess.STDOUT)
        try:
            def visible():
                if proc.poll() is not None:
                    raise RuntimeError("Game exited before opening its window")
                hwnd=controls.window(proc.pid,"RE:ASCEND")
                return hwnd if hwnd and ui.IsWindowVisible(hwnd) else None
            hwnd=wait_for(visible,180)
            rect=win.RECT()
            if not ui.GetClientRect(hwnd,ctypes.byref(rect)) or (rect.right,rect.bottom)!=(1280,720):
                raise RuntimeError("Expected 1280 x 720 client area")
            origin=time.perf_counter()
            def key(vk,down):
                scan=ui.MapVirtualKeyW(vk,0)
                param=1|(scan<<16)|(0 if down else 3<<30)
                delivered=ctypes.c_size_t()
                # World regeneration can occupy the UI thread for several seconds.
                # Wait for the actual callback under a finite timeout.
                if not ui.SendMessageTimeoutW(hwnd,0x100 if down else 0x101,vk,param,1,90000,ctypes.byref(delivered)):
                    raise RuntimeError(f"Unacknowledged key {vk:#x}, down={down}, exit={proc.poll()}")
            def press(vk):
                key(vk,True)
                key(vk,False)
            def panel_visible():
                panels=[]
                @controls.EnumProc
                def visit(child,_):
                    rect=win.RECT()
                    ui.GetWindowRect(child,ctypes.byref(rect))
                    if rect.right-rect.left>600:
                        panels.append(bool(ui.IsWindowVisible(child)))
                    return True
                ui.EnumChildWindows(hwnd,visit,0)
                return any(panels)
            spans={}
            def action(name,fn):
                start=time.perf_counter()
                fn()
                spans[name]=[start-origin,time.perf_counter()-origin]
            wait_for(lambda:world_seed()==seed,30)
            press(0x1b)
            wait_for(lambda:not panel_visible(),5)
            def walk():
                key(ord("D"),True)
                time.sleep(.75)
                key(ord("D"),False)
            action("city-movement",walk)
            def bag():
                press(ord("B"))
                wait_for(panel_visible,5)
                time.sleep(.25)
                press(ord("B"))
                wait_for(lambda:not panel_visible(),5)
            time.sleep(.5)
            action("bag-hud",bag)
            time.sleep(.5)
            action("save-dispatch",lambda:press(0x74))
            assert save.is_file() and save.stat().st_size>0
            time.sleep(.5)
            action("regenerate-dispatch",lambda:press(ord("N")))
            changed=wait_for(lambda:(s if (s:=world_seed()) not in (None,seed) else None),45)
            time.sleep(.5)
            action("load-dispatch",lambda:press(0x78))
            wait_for(lambda:world_seed()==seed,45)
            # Extra second on either side permits selection of complete frame intervals.
            action("sustained",lambda:time.sleep(duration+2))
        finally:
            hwnd=controls.window(proc.pid,"RE:ASCEND")
            if hwnd:ui.PostMessageW(hwnd,0x10,0,0)
            try: rc=proc.wait(timeout=45)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
                raise
    if rc:raise RuntimeError("Game exit "+str(rc))
    # The engine continues its one-second counters after the detailed CSV fills.
    with renderer_profile.open("rb") as engine, (folder/"renderer.csv").open("wb") as result:
        if renderer_offset:
            result.write(engine.readline())
            engine.seek(renderer_offset)
        shutil.copyfileobj(engine,result)
    with profile.open() as stream: rows=list(csv.DictReader(stream))
    game_log = (folder/"game.log").read_text(errors="replace")
    if "Future prop set missing or invalid" in game_log:
        raise ValueError(f"Street prop fallback in benchmark package. See {folder / 'game.log'}")
    clock = re.search(r"\[FrameClock\] ticks=(\d+) frequency=(\d+) elapsed_ns=(\d+)", game_log)
    if not clock:
        raise ValueError("Missing frame clock synchronization")
    ticks, frequency, elapsed_ns = map(int, clock.groups())
    loop_origin = ticks/frequency - elapsed_ns/1e9
    event_frames = {}
    last_interval = -1
    for name,(a,b) in spans.items():
        first, last = origin+a-loop_origin, origin+b-loop_origin
        # Include both endpoints of each frame interval that overlaps the action.
        indices = [i for i in range(len(rows)-1)
                   if float(rows[i]["seconds"])<=last and float(rows[i+1]["seconds"])>=first]
        if indices:
            if indices[0] <= last_interval and name != "sustained":
                raise ValueError(f"Actions share a frame interval at {name}")
            last_interval = indices[-1]
            event_frames[name] = rows[indices[0]:indices[-1]+2]
    travel = event_frames["city-movement"]
    movement = sum(math.hypot(float(b["player_x"])-float(a["player_x"]),float(b["player_y"])-float(a["player_y"]))
                   for a,b in zip(travel,travel[1:]))
    if movement<.1:
        raise RuntimeError("No player movement observed")
    first=origin+spans["sustained"][0]+1-loop_origin
    sustained=[r for r in rows if first<=float(r["seconds"])<first+duration]
    sampled_seconds = float(sustained[-1]["seconds"]) - float(sustained[0]["seconds"]) if sustained else 0
    return dict(seed=seed,regenerated_seed=changed,duration_s=duration,movement_tiles=movement,
                sampled_seconds=sampled_seconds, profile_rows=len(rows),
                profile_ended_before_window_end=float(rows[-1]["seconds"]) < first+duration,
                wall_ms={n:1000*(b-a) for n,(a,b) in spans.items()},sustained=frame_stats(sustained),
                entire_session=frame_stats(rows), action_frames={name:frame_stats(sample) for name,sample in event_frames.items()},
                camera_start=[float(rows[0][k]) for k in ("camera_x","camera_y")], events=spans,exit_code=rc)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game",type=Path)
    parser.add_argument("output",type=Path)
    parser.add_argument("--trials",type=int,default=5)
    parser.add_argument("--long-seconds",type=int,default=300)
    parser.add_argument("--seed",type=int,default=20260915)
    args=parser.parse_args()
    if args.trials<1 or args.long_seconds<10:parser.error("Expected positive trial count and at least ten seconds")
    import winreg
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    out=args.output.resolve()
    out.mkdir(parents=True,exist_ok=False)
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as cpu_key:
        cpu=winreg.QueryValueEx(cpu_key,"ProcessorNameString")[0].strip()
    smi=shutil.which("nvidia-smi")
    gpu=subprocess.run([smi,"--query-gpu=name,driver_version","--format=csv,noheader"],capture_output=True,text=True) if smi else None
    metadata=dict(cpu=cpu,os=platform.platform(),gpu_driver=gpu.stdout.strip() if gpu and not gpu.returncode else None,
                  game=str(args.game.resolve()),package="Release",seed=args.seed,resolution=[1280,720],
                  vsync=False,fps_limit=None,external_monitor_viewer=False,monitoring_writer=True,
                  app_cache="existing installation cache reused",os_driver_cache="retained",
                  trials=args.trials,long_seconds=args.long_seconds,background="run serially; OS and driver tasks uncontrolled")
    (out/"environment.json").write_text(json.dumps(metadata,indent=2))
    results=[]
    for i in range(args.trials):
        results.append(play(args.game.resolve(),out/str(i+1),args.seed,args.long_seconds if i==0 else 10))
        (out/"trials.json").write_text(json.dumps(results,indent=2))
    aggregate={k:distribution(r["wall_ms"][k] for r in results) for k in results[0]["wall_ms"] if k!="sustained"}
    (out/"summary.json").write_text(json.dumps(aggregate,indent=2))
