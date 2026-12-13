"""Run the RE:ASCEND regression checks. Exit 1 includes known failures; inspect results.json."""
import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PYTHON = {
    "docs": ["tools/validate_docs.py", "--staged"],
    "doc-tests": ["tests/test_document_policy.py"],
    "monitoring": ["tools/monitoring/test_server.py"],
    "asset-audit": ["tools/audit_building_assets.py"],
    "runtime-assets": ["tools/audit_building_assets.py", "--runtime-only"],
    "background-catalog": ["tools/validate_background_asset_catalog.py", "--check-ready"],
}
OFFICIAL = ("exploration-tests", "terrain-tests", "render-benchmark", "render-benchmark-release",
            "camera-preview-tests", "junction-ground-tests", "living-model-tests")
SEEDED = ("flow", "transit", "lounge", "containers")
EXPLORATION = (*SEEDED, "storage-day", "storage", "daily-controls", "living-details",
               "interior-links", "layout-save", "street-encounters", "district-life", "resident-life",
               "street-view", "item-controls", "workshop-research", "starter-loop",
               "ordinary-workshop", "resident-day", "world-exploration", "combat-reload",
               "settlement", "room-supplies", "first-pump", "rebuild-day", "household", "social-memory",
               "resident-threat", "home-visits", "player-survival", "material-barter",
               "resident-conversation", "powered-workshop", "succession", "resident-supplies",
               "ore-refining", "home-layout", "food-production", "farming-trade", "player-industry")
SCENES = ("city", "bridge", "coast", "industrial")
RENDER = """world-click world-guard world-weather world-residents world-outfit night-home
world-interior world-interior-close profile-interior player-rig player-shadow surfaces vao-state resize
model-counts living-model-sample living-diagnostics building-models industrial-map house-world
metric-scale hero-focus compact-world province-world world-background world-road-mark-visibility
ground-lighting district-block world-cohesion world-block-alleys world-finish world-rebuild
world-bridge-seams world-land world-water junction-pilot future-props ground-profile building-lighting""".split()
KNOWN = {
    "asset-audit": "detached_residence: catalog 618 parts/26854 tris, runtime 773 parts/567442 tris",
    "compact-world": "Assertion failed: roadMetres<=600.f",
    "province-world": "Assertion failed: roadMetres<=600.f",
    "world-bridge-seams": "Assertion failed: checkedBanks>=4 && mainBanks==2 && asphaltFailures==0 && curbFailures==0 && beltFailures==0",
}
CASES = [*PYTHON, *OFFICIAL, *EXPLORATION, *("capture-"+s for s in SCENES),
         "world-startup", "camera-verify", *RENDER]


def matches_baseline_failure(name, diagnostic):
    if name not in KNOWN:
        return False
    lines = diagnostic.strip().splitlines()
    if not lines or KNOWN[name] not in lines[-1]:
        return False
    if name=="asset-audit":
        marker = "ValueError: Export/runtime geometry differs:"
        return marker in lines and lines[lines.index(marker)+1:]==[KNOWN[name]]
    if name=="world-bridge-seams":
        return "2/4/2 asphalt/curb/belt mismatches" in diagnostic
    return "City link 0 -> 6: road 612 m, boundary gap 444.936 m" in diagnostic


def copy_inputs(destination):
    """Stage authoritative inputs, including both architectures of bundled DLLs and import libs."""
    def ignored(directory, names):
        skip = {"Debug", "Release", "AssetCache", "MeshCache", "PerformanceLogs", "__pycache__"}
        if "Dependencies" not in Path(directory).parts:
            skip.add("x64")
        return [n for n in names if n in skip or n.lower().endswith((".md", ".blend", ".blend1"))]
    destination.mkdir(parents=True)
    for name in ("SimpleGame", "tests", "tools", "data", "docs"):
        shutil.copytree(ROOT/name, destination/name, ignore=ignored)
    for path in [*ROOT.glob("*.sln"), *ROOT.glob("*.json")]:
        if path.name != "monitoring-snapshot.json":
            shutil.copy2(path, destination/path.name)


def launch(name, work, output, built):
    if name in PYTHON:
        return [sys.executable, *PYTHON[name]], ROOT, "host", "Python"
    suite = "render-benchmark-release"
    args = []
    cwd = work/"SimpleGame"
    if name in OFFICIAL:
        suite = name
    elif name in EXPLORATION:
        suite, args, cwd = "exploration-tests", ["--"+name], work
        if name in SEEDED:
            args.extend(("42", "20260915"))
        if name in ("settlement", "room-supplies", "first-pump", "rebuild-day"):
            args.extend(("20260915", "2779643124"))
        if name == "first-pump":
            # The short trip crosses an active patrol, the two long walks
            # need food. The emergency HUD must return to the repair step.
            args.extend(("101", "1", "20261015"))
    elif name == "camera-verify":
        suite, args = "camera-preview-tests", ["--verify"]
    elif name.startswith("capture-"):
        scene = name.removeprefix("capture-")
        args = [str(output/"screens"/(scene+".bmp")), scene, "0", "preview"]
    else:
        args = ["startup" if name == "world-startup" else name]
        if name == "world-interior":
            args.append(str(output/"screens/inside"))
        if name == "building-lighting":
            args.append(str(output/"lighting-fixture"))
    config = "Debug" if suite in ("exploration-tests", "terrain-tests", "render-benchmark") else "Release"
    if name in OFFICIAL or suite not in built:
        # The official script also prepares its executable for an independently selected case.
        script = work/"tests"/("run-"+suite+".cmd")
        return [str(script), *(args if suite!="camera-preview-tests" else [])], work, "Win32", config
    if suite == "camera-preview-tests":
        exe = (work/"Release/camera-preview-current.txt").read_text().strip()
    else:
        exe = "ExplorationTests.exe" if suite == "exploration-tests" else "RenderBenchmark.exe"
    return [str(work/config/exe), *args], cwd, "Win32", config


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=("Win32","x64"), default="Win32")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--only", nargs="+", choices=CASES)
    parser.add_argument("--work-tree", type=Path, help="Prepared isolated copy of current game and test inputs")
    parser.add_argument("--output", type=Path, help="New result directory")
    options = parser.parse_args()
    if options.list:
        print("\n".join(CASES))
        return 0
    chosen = list(dict.fromkeys(options.only or CASES))
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    output = (options.output or ROOT/".vs"/("checks-"+stamp)).resolve()
    output.mkdir(parents=True, exist_ok=False)
    (output/"screens").mkdir()
    # Supplied worktrees are caller-owned. Default staging is disposable; raw logs and
    # requested captures live outside it, including when an expected assertion fails.
    temporary = tempfile.TemporaryDirectory(prefix="work-", dir=output) if not options.work_tree else None
    work = options.work_tree.resolve() if options.work_tree else Path(temporary.name)/"game"
    if options.work_tree and (work == ROOT or not (work/"SimpleGame.sln").is_file()):
        parser.error("--work-tree must be an isolated project copy with SimpleGame.sln")
    if not options.work_tree and any(n not in PYTHON for n in chosen) and os.name=="nt":
        copy_inputs(work)
    if os.name=="nt" and any(n not in PYTHON for n in chosen):
        for config in ("Debug","Release"):
            (work/config).mkdir(exist_ok=True)
    input_root = work if work.exists() else ROOT
    sources = [p for d in ("SimpleGame","tests","tools","data") for p in (input_root/d).rglob("*")
               if p.is_file() and p.suffix.lower() in (".cpp",".h",".inl",".fs",".vs",".cmd",".vcxproj",".py",".json")
               and not {"Debug","Release","x64","Dependencies","__pycache__"}.intersection(p.relative_to(input_root/d).parts)]
    state = {p.relative_to(input_root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in sources}
    (output/"inputs.json").write_text(json.dumps(state,indent=2),encoding="utf-8")
    built = set()
    results = []
    for name in chosen:
        args, cwd, platform, config = launch(name, work, output, built)
        if name not in PYTHON:
            platform=options.platform
        log = output/(name+".log")
        start = time.perf_counter()
        rc = None
        status = "unavailable"
        reason = ""
        message = ""
        try:
            if name not in PYTHON and os.name != "nt":
                raise OSError("Windows and the project's MSVC toolchain are required")
            if platform=="x64" and name not in ("junction-ground-tests","living-model-tests"):
                raise OSError("This official executable is Win32-only; use Win32 for the Win32 baseline")
            if name not in PYTHON and Path(args[0]).suffix.lower()==".cmd":
                finder=Path(os.environ.get("ProgramFiles(x86)", ""))/"Microsoft Visual Studio/Installer/vswhere.exe"
                if not finder.is_file() or not subprocess.check_output([str(finder),"-latest","-version","[18.0,19.0)",
                        "-products","*","-requires","Microsoft.VisualStudio.Component.VC.Tools.x86.x64","-property","installationPath"]).strip():
                    raise OSError("Visual Studio 18 C++ x86/x64 tools are unavailable")
            with log.open("wb") as stream:
                proc = subprocess.run(args, cwd=cwd, stdout=stream, stderr=subprocess.STDOUT,
                                      env=dict(os.environ, REASCEND_TEST_PLATFORM=platform, GAME_MONITOR_PATH=str(output/(name+"-snapshot.json"))),
                                      timeout=2400, check=False)
            rc = proc.returncode
            message = log.read_bytes().decode("utf-8", errors="replace")
            status = "passed" if rc == 0 else "failed"
            if rc:
                reason = next((line for line in reversed(message.splitlines()) if line.strip()), "No diagnostic")
                if any(s in message for s in ("MSB8020", "Failed to initialize GLFW", "Failed to create GLFW window", "OpenGL loader unavailable")):
                    status = "unavailable"
            elif name in OFFICIAL:
                built.add(name)
            elif name in EXPLORATION:
                built.add("exploration-tests")
        except (OSError, subprocess.SubprocessError) as exc:
            reason = str(exc)
            with log.open("ab") as stream:
                stream.write(("\n"+reason).encode())
        kind = "new" if name == "combat-reload" else "baseline"
        known = status=="failed" and matches_baseline_failure(name,message)
        comparison = ("same_failure" if known else "new_failure" if status=="failed"
                      else "unavailable" if status=="unavailable" else "resolved" if name in KNOWN else "pass")
        results.append(dict(name=name, population=kind, platform=platform, config=config, status=status,
                            comparison=comparison, rc=rc, seconds=round(time.perf_counter()-start,3),
                            reason=reason, log=log.name, command=args, cwd=str(cwd)))
        temp = output/"results.tmp"
        temp.write_text(json.dumps(results, ensure_ascii=False, indent=2),encoding="utf-8")
        temp.replace(output/"results.json")
        print(name, status, comparison, flush=True)
    if temporary:
        temporary.cleanup()
    return int(any(r["status"]!="passed" for r in results))


if __name__ == "__main__":
    sys.exit(main())
