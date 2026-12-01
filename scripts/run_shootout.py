#!/usr/bin/env python3
"""Run GBEmulatorShootout accuracy tests headlessly against rocboy in parallel."""

import argparse
import concurrent.futures
import math
import os
import subprocess
import sys
import tempfile
import time
import types

import PIL.Image
import PIL.ImageChops

DEFAULT_SHOOTOUT_DIR = os.environ.get("GB_SHOOTOUT_DIR", "GBEmulatorShootout")


def compare_image(a: PIL.Image.Image, b: PIL.Image.Image) -> bool:
    a = a.convert(mode="L", dither=PIL.Image.NONE)
    b = b.convert(mode="L", dither=PIL.Image.NONE)
    if a.size != b.size:
        return False
    diff = PIL.ImageChops.difference(a, b)
    for _count, color in diff.getcolors():
        if color > 50:
            return False
    return True


def load_suites(shootout_dir: str):
    sys.path.insert(0, shootout_dir)
    # Stub Windows/GUI-only modules used by util.py
    for mod in ("pyautogui", "requests", "tqdm"):
        if mod not in sys.modules:
            m = types.ModuleType(mod)
            if mod == "tqdm":
                m.tqdm = lambda *a, **kw: None
            sys.modules[mod] = m

    orig_cwd = os.getcwd()
    os.chdir(shootout_dir)
    try:
        import testroms.acid
        import testroms.ashiepaws
        import testroms.ax6
        import testroms.blargg
        import testroms.cpp
        import testroms.daid
        import testroms.mealybug
        import testroms.mooneye
        import testroms.samesuite

        return {
            "blargg": testroms.blargg.all,
            "mooneye": testroms.mooneye.all,
            "acid": testroms.acid.all,
            "samesuite": testroms.samesuite.all,
            "ax6": testroms.ax6.all,
            "daid": testroms.daid.all,
            "ashiepaws": testroms.ashiepaws.all,
            "cpp": testroms.cpp.all,
            "mealybug": testroms.mealybug.all,
        }
    finally:
        os.chdir(orig_cwd)


def run_single_test(rocboy_bin: str, shootout_dir: str, suite: str, test_obj, extra_seconds: float, timeout_s: float):
    rom_path = os.path.join(shootout_dir, test_obj.rom)
    model = test_obj.model.lower()
    if model == "sgb":
        return (suite, test_obj.name, "SKIP", 0.0, "SGB not targeted")

    # Run for runtime + extra_seconds emulated seconds (59.7275 fps)
    frames = max(60, int(math.ceil((test_obj.runtime + extra_seconds) * 60.0)))
    with tempfile.NamedTemporaryFile(suffix=".ppm", delete=False) as tf:
        ppm_path = tf.name

    t0 = time.monotonic()
    try:
        cmd = [
            rocboy_bin,
            "--headless",
            "--model",
            model,
            "--frames",
            str(frames),
            "--screenshot",
            ppm_path,
            rom_path,
        ]
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout_s)
        dt = time.monotonic() - t0
        if proc.returncode != 0:
            err = (proc.stderr or proc.stdout).strip().splitlines()
            msg = err[-1] if err else f"exit {proc.returncode}"
            return (suite, test_obj.name, "CRASH", dt, msg)
        if not os.path.exists(ppm_path) or os.path.getsize(ppm_path) == 0:
            return (suite, test_obj.name, "CRASH", dt, "no screenshot produced")

        img = PIL.Image.open(ppm_path)
        res = test_obj.checkResult(img)
        if res is None:
            res = test_obj.getDefaultResult()
        return (suite, test_obj.name, res, dt, "")
    except subprocess.TimeoutExpired:
        return (suite, test_obj.name, "TIMEOUT", time.monotonic() - t0, f">{timeout_s}s")
    except Exception as e:
        return (suite, test_obj.name, "CRASH", time.monotonic() - t0, str(e))
    finally:
        if os.path.exists(ppm_path):
            try:
                os.unlink(ppm_path)
            except OSError:
                pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rocboy", default=os.path.abspath("rocboy"))
    ap.add_argument("--shootout-dir", default=DEFAULT_SHOOTOUT_DIR)
    ap.add_argument("--suite", action="append", help="Filter suite(s): blargg, mooneye, acid, samesuite, ax6, daid, ashiepaws, cpp, mealybug")
    ap.add_argument("--model", choices=["DMG", "CGB"], help="Filter model")
    ap.add_argument("--filter", help="Substring filter on test name")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 8)
    ap.add_argument("--extra-seconds", type=float, default=6.0)
    ap.add_argument("--timeout", type=float, default=30.0)
    ap.add_argument("--show-pass", action="store_true")
    args = ap.parse_args()

    if not os.path.isdir(args.shootout_dir):
        print(
            f"Error: GBEmulatorShootout directory not found at '{args.shootout_dir}'.\n"
            "Clone https://github.com/gbdev/GBEmulatorShootout and pass --shootout-dir <path> (or set GB_SHOOTOUT_DIR).",
            file=sys.stderr,
        )
        return 1

    suites = load_suites(args.shootout_dir)
    selected = []
    for sname, tests in suites.items():
        if args.suite and sname not in args.suite:
            continue
        for t in tests:
            if t.model == "SGB":
                continue
            if args.model and t.model != args.model:
                continue
            if args.filter and args.filter.lower() not in t.name.lower():
                continue
            selected.append((sname, t))

    t_start = time.monotonic()
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        futs = [
            ex.submit(run_single_test, args.rocboy, args.shootout_dir, sname, t, args.extra_seconds, args.timeout)
            for sname, t in selected
        ]
        for fut in concurrent.futures.as_completed(futs):
            results.append(fut.result())

    results.sort(key=lambda r: (r[0], r[1]))
    suite_stats = {}
    total_pass = 0
    total_info = 0
    total_fail = 0

    for suite, name, status, dt, msg in results:
        st = suite_stats.setdefault(suite, {"PASS": 0, "INFO": 0, "FAIL": 0, "CRASH": 0, "TIMEOUT": 0})
        st[status] = st.get(status, 0) + 1
        if status == "PASS":
            total_pass += 1
            if args.show_pass:
                print(f"[PASS] {name} ({dt:.2f}s)")
        elif status == "INFO":
            total_info += 1
            if args.show_pass:
                print(f"[INFO] {name} ({dt:.2f}s)")
        else:
            total_fail += 1
            suffix = f" -- {msg}" if msg else ""
            print(f"[{status}] {name} ({dt:.2f}s){suffix}")

    print("\n=== SUMMARY BY SUITE ===")
    for sname in sorted(suite_stats):
        st = suite_stats[sname]
        ok = st["PASS"] + st["INFO"]
        tot = sum(st.values())
        print(f"  {sname:12s}: {ok:3d}/{tot:3d}  (PASS={st['PASS']} INFO={st['INFO']} FAIL={st['FAIL']} CRASH={st['CRASH']} TIMEOUT={st['TIMEOUT']})")

    total = len(results)
    score = total_pass + total_info
    print(f"\nTOTAL SCORE: {score}/{total} (PASS={total_pass}, INFO={total_info}, FAIL/ERR={total_fail}) in {time.monotonic() - t_start:.2f}s")
    sys.exit(0 if total_fail == 0 else 1)


if __name__ == "__main__":
    main()
