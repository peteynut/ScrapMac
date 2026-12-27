#!/usr/bin/env python3
"""Compile and run standalone runtime checks. No game files are loaded."""

import argparse
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import test_stream


def main():
    tests = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=Path, default=tests.parent,
                        help="built port directory, defaults to the parent of tests")
    port = parser.parse_args().port.expanduser().resolve()
    framework = port / "framework"
    runtime = next((port/name/'fw' for name in ('optimized','release','build')
                    if (port/name/'fw/vcruntime.o').is_file()),port/'build/fw')
    handles = runtime / "handles.o"
    crt = runtime / "vcruntime.o"
    if not handles.is_file() or not (framework / "win64/runtime/rt.h").is_file():
        parser.error("Run build-native.sh first or select the built port with --port.")
    compiler = ["xcrun", "clang", "-arch", "arm64", "-mmacosx-version-min=26.0",
                "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                "-I", str(framework / "win64/runtime"), "-I", str(framework),
                "-I", str(port / "src")]
    # The signal test uses the same handle table and wait implementation as
    # the built executable. Discard unrelated runtime entry points at link time.
    programs = {
        "test_signal": [port / "src/sm_signal.c", handles, "-Wl,-dead_strip"],
        "test_rtti": [crt, "-Wl,-dead_strip"],
        "test_cursors": [],
        "test_fullscreen": [],
        "test_cache": [],
        "test_pacing": [],
        "test_locale": [],
        "test_threadpool": [],
        "timer": [],
    }
    with TemporaryDirectory(dir=tests, prefix="runtime-tests-") as tmp:
        for name, extra in programs.items():
            output = Path(tmp) / name
            print(f"Running {name}", flush=True)
            subprocess.run([*compiler, tests / f"{name}.c", *extra, "-o", output],
                           check=True, cwd=tmp)
            subprocess.run([output], cwd=tmp, check=True, timeout=20)
        print("Running Metal timing callback checks", flush=True)
        binary = Path(tmp) / "test_metal_timing"
        subprocess.run([*compiler, "-Wno-unused-function", "-fblocks", "-fno-objc-arc",
                        "-framework", "Foundation", "-framework", "AppKit", "-framework", "QuartzCore",
                        tests / "test_metal_timing.m", "-o", binary], cwd=tmp, check=True)
        result = subprocess.run([binary], env=dict(os.environ, SM_DIAG="1", SM_TIMING="1"),
                                capture_output=True, text=True, check=True, timeout=10)
        frames = [s for s in result.stderr.splitlines() if s.startswith("[frame] ")]
        if len(frames) != 2 or not all("duration_us=26551 drawable=77" in s for s in frames):
            raise SystemExit("Metal completion and presentation did not pair correctly")
    test_stream.check(port)
    print(f"All {len(programs)+2} runtime checks passed.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, subprocess.SubprocessError) as error:
        raise SystemExit(f"Runtime checks failed. {error}") from error
