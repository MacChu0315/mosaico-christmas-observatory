#!/usr/bin/env python3
"""Record the real native GSP Host through its public pointer/screenshot API.

Build with mosaico.py project sim first. No application state is injected.
The recording uses wall-clock timestamps; it is not a device performance test.
"""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gsp-root", default=os.environ.get("ESP_GSP_COMPONENT_DIR"))
    parser.add_argument("--sim", default=str(Path.home() / ".cache/esp-mosaico/sim/1.5.1/sim"))
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--initial-only", action="store_true")
    parser.add_argument("--reverse", action="store_true", help="start zoom with a downward drag")
    args = parser.parse_args()
    if not args.gsp_root:
        parser.error("--gsp-root or ESP_GSP_COMPONENT_DIR is required")
    project = Path(__file__).resolve().parents[1]
    manifest = json.loads((project / "build-sim/observatory_backend-Release.json").read_text())
    sys.path.insert(0, str(Path(args.gsp_root) / "tools/sim_bridge"))
    from rpc_client import connect

    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    frames = output / "frames"
    frames.mkdir(exist_ok=True)
    ready = output / "ready.json"
    if ready.exists():
        ready.unlink()
    with socket.socket() as candidate:
        candidate.bind(("127.0.0.1", 0))
        port = candidate.getsockname()[1]
    events = []
    captures = []
    simulator = None
    backend = None
    started = time.monotonic()
    try:
        with (output / "simulator.txt").open("w") as sim_log, (output / "backend.txt").open("w") as app_log:
            simulator = subprocess.Popen(
                [
                    args.sim,
                    "--bundle",
                    manifest["bundle"],
                    "--frames",
                    "0",
                    "--headless",
                    "--backend-enable",
                    "--backend-required",
                    "--backend-idle-timeout",
                    "20",
                    "--api-listen",
                    f"tcp://127.0.0.1:{port}",
                    "--input-mode",
                    "api-exclusive",
                    "--ready-file",
                    str(ready),
                ],
                stdout=sim_log,
                stderr=subprocess.STDOUT,
            )
            deadline = time.monotonic() + 15
            while not ready.exists():
                if simulator.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError("simulator did not become ready; inspect simulator.txt")
                time.sleep(0.05)
            endpoint = json.loads(ready.read_text())["backend"]
            backend = subprocess.Popen(
                [
                    manifest["executable"],
                    "--endpoint",
                    endpoint,
                    "--duration-ms",
                    "120000",
                ],
                env={**os.environ, "OBSERVATORY_SEED": "259"},
                stdout=app_log,
                stderr=subprocess.STDOUT,
            )
            with connect(port=port) as api:

                def call(method, params=None):
                    reply = api.call(method, params)
                    if "error" in reply:
                        raise RuntimeError(f"{method}: {reply['error']}")
                    return reply.get("result")

                def mark(label):
                    event = {"seconds": round(time.monotonic() - started, 3), "event": label}
                    events.append(event)
                    print(json.dumps(event), flush=True)

                def pointer(y, pressed):
                    call("feed_pointer", {"x": 240, "y": round(480 - y if args.reverse else y), "pressed": pressed})

                def album(state, mask):
                    for pressed in (True, False):
                        call("feed_pointer", {"x": 40, "y": 40, "pressed": pressed})
                    await_log(f"album={state} seen=0x{mask:03x}")
                    hold(0.4)

                def capture(name=None):
                    path = frames / f"frame_{len(captures):04d}.png"
                    call("screenshot", {"path": str(path), "format": "png"})
                    captures.append({"seconds": time.monotonic() - started, "path": str(path)})
                    if name:
                        shutil.copyfile(path, output / f"{name}.png")

                def hold(seconds):
                    end = time.monotonic() + seconds
                    while time.monotonic() < end:
                        before = time.monotonic()
                        capture()
                        time.sleep(max(0, min(0.12 - (time.monotonic() - before), end - time.monotonic())))

                def drag(start, finish, seconds):
                    pointer(start, True)
                    began = time.monotonic()
                    while True:
                        progress = min(1, (time.monotonic() - began) / seconds)
                        pointer(start + (finish - start) * progress, True)
                        capture()
                        if progress >= 1:
                            break
                        time.sleep(0.1)
                    hold(0.3)

                def await_log(fragment, timeout=15):
                    end = time.monotonic() + timeout
                    while fragment not in (output / "backend.txt").read_text():
                        if time.monotonic() >= end or backend.poll() is not None:
                            raise RuntimeError(f"missing native phase: {fragment}")
                        hold(0.12)

                capabilities = call("capabilities")
                (output / "capabilities.json").write_text(json.dumps(capabilities, indent=2) + "\n")
                mark("opening playback")
                if not args.initial_only:
                    hold(0.6)
                    mark("crank during opening; discard this motion on entry")
                    drag(230, 390, 0.8)
                    pointer(390, False)
                initial = "round=0 encounter=asteroid phase=0 zoom=0.000 count="
                await_log(initial)
                if not args.initial_only:
                    log = (output / "backend.txt").read_text()
                    first_count = re.search(re.escape(initial) + r"(-?\d+)", log)
                    if first_count is None or int(first_count[1]) != 0:
                        raise AssertionError("opening motion changed the encoder baseline")
                mark("initial sky")
                hold(1)
                capture("01_initial")
                if not args.initial_only:
                    mark("crank to partial zoom")
                    drag(400, 275, 2)
                    pointer(275, False)
                    hold(0.3)
                    capture("02_mid_hold_start")
                    mark("release midway; magnification holds")
                    hold(2)
                    capture("03_mid_hold_end")
                    album("open", 0)
                    capture("album_empty")
                    drag(400, 250, 0.4)
                    pointer(250, False)
                    album("closed", 0)
                    capture("album_resume")
                    mark("continue cranking to asteroid")
                    drag(400, 210, 2)
                    await_log("round=0 encounter=asteroid phase=1")
                    hold(1)
                    capture("04_asteroid")
                    mark("hold grip at maximum beyond reveal duration")
                    hold(3)
                    if "round=0 encounter=asteroid phase=2" in (output / "backend.txt").read_text():
                        raise AssertionError("return started while grip held")
                    mark("release grip; allow simulated motor return")
                    pointer(210, False)
                    await_log("round=0 encounter=asteroid phase=2")
                    hold(1)
                    pointer(210, True)
                    hold(0.3)
                    capture("05_return_hold_start")
                    mark("hold grip during return; encoder stops")
                    hold(1.2)
                    capture("06_return_hold_end")
                    pointer(210, False)
                    await_log("round=1 encounter=santa phase=0")
                    hold(0.5)
                    capture("07_reset")
                    album("open", 1)
                    capture("album_first")
                    album("closed", 1)
                    mark("second observation: crank toward Santa")
                    drag(400, 85, 3)
                    await_log("round=1 encounter=santa phase=1")
                    capture("08_santa_busy")
                    hold(1.6)
                    capture("09_santa_notices")
                    hold(1.6)
                    capture("10_santa_peace")
                    hold(4.0)
                    if "round=1 encounter=santa phase=2" in (output / "backend.txt").read_text():
                        raise AssertionError("Santa return started while grip held")
                    mark("release grip; Santa waves while zoom reverses")
                    pointer(85, False)
                    await_log("round=1 encounter=santa phase=2")
                    hold(0.4)
                    capture("11_santa_wave")
                    for round_index, encounter, following in [
                        (2, "asteroid_slab", "moon_cookie"),
                        (3, "moon_cookie", "asteroid_cluster"),
                    ]:
                        await_log(f"round={round_index} encounter={encounter} phase=0")
                        mark(f"crank toward {encounter}")
                        drag(400, 85, 3)
                        await_log(f"round={round_index} encounter={encounter} phase=1")
                        returning = f"round={round_index} encounter={encounter} phase=2"
                        if encounter == "asteroid_slab":
                            capture("asteroid_slab_reveal")
                            mark("reverse by hand during reveal, before the timed return")
                            pointer(190, True)
                            await_log(returning, timeout=2)
                            hold(0.4)
                            capture("asteroid_slab_early_return")
                            if returning + " zoom=0.667 " not in (output / "backend.txt").read_text():
                                raise AssertionError("first reverse movement was lost")
                            pointer(190, False)
                        else:
                            hold(1.7)
                            capture(f"{encounter}_reveal")
                            hold(6.2)
                            capture(f"{encounter}_final_pose")
                            if returning in (output / "backend.txt").read_text():
                                raise AssertionError(f"{encounter} return started while grip held")
                            pointer(85, False)
                            await_log(returning)
                        await_log(f"round={round_index + 1} encounter={following} phase=0")
                    hold(0.7)
                    capture("12_final_reset")
                    album("open", 0x843)
                    capture("album_four")
                    album("closed", 0x843)
                    log = (output / "backend.txt").read_text()
                    observed = re.findall(r"round=(\d+) encounter=(\w+) phase=(\d)", log)
                    kinds = ["asteroid", "santa", "asteroid_slab", "moon_cookie"]
                    expected = [(str(r), kind, str(p)) for r, kind in enumerate(kinds) for p in range(4)]
                    expected.append(("4", "asteroid_cluster", "0"))
                    if observed != expected:
                        raise AssertionError(f"unexpected phase order: {observed}")
                    mark("PASS: native pointer flow completed all four encounters")
                backend.terminate()
                backend.wait(timeout=5)
                if backend.returncode != 0:
                    raise RuntimeError("native backend failed; inspect backend.txt")
                call("quit")
            simulator.wait(timeout=5)
        native_log = (output / "backend.txt").read_text()
        if "queued Canvas frame rejected" in native_log or "cleanup retained context" in native_log:
            raise AssertionError("native Canvas or cleanup error; inspect backend.txt")
        (output / "events.json").write_text(json.dumps(events, indent=2) + "\n")
        (output / "capture_times.json").write_text(json.dumps(captures, indent=2) + "\n")
        if not args.initial_only and shutil.which("ffmpeg"):
            playlist = output / "frames.ffconcat"
            lines = ["ffconcat version 1.0"]
            for index, item in enumerate(captures):
                lines.append(f"file 'frames/{Path(item['path']).name}'")
                if index + 1 < len(captures):
                    lines.append(f"duration {captures[index + 1]['seconds'] - item['seconds']:.6f}")
            playlist.write_text("\n".join(lines) + "\n")
            subprocess.run(
                [
                    "ffmpeg",
                    "-y",
                    "-loglevel",
                    "error",
                    "-safe",
                    "0",
                    "-f",
                    "concat",
                    "-i",
                    str(playlist),
                    "-vsync",
                    "vfr",
                    "-c:v",
                    "libx264",
                    "-crf",
                    "18",
                    "-pix_fmt",
                    "yuv420p",
                    "-movflags",
                    "+faststart",
                    str(output / "observatory_host.mp4"),
                ],
                check=True,
            )
        print(f"Saved native evidence: {output}", flush=True)
    finally:
        for process in (backend, simulator):
            if process is not None and process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=3)


if __name__ == "__main__":
    main()
