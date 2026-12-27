#!/usr/bin/env python3
"""Build a separate DXMT Metal library with optional presentation timing.

Run python3 ../timing/build.py build from port/ after make dxmt.
The result stays in build/local/timing/ until the caller stages it.
"""

import argparse
from pathlib import Path
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory


TARGET = "src/nativemetal/winemetal.dylib"
SOURCE = "/winemetal/unix/winemetal_unix.c"


def commands(meson):
    result = subprocess.run(["ninja", "-C", str(meson), "-t", "commands", TARGET],
                            capture_output=True, text=True, check=True)
    compilers, linkers = [], []
    for line in result.stdout.splitlines():
        if "winemetal_unix.c" not in line and TARGET not in line:
            continue
        cmd = shlex.split(line)
        if cmd.count("-o") != 1:
            continue
        if "-c" in cmd and any(arg.endswith(SOURCE) for arg in cmd):
            compilers.append(cmd)
        if cmd[cmd.index("-o") + 1] == TARGET:
            linkers.append(cmd)
    if len(compilers) != 1 or len(linkers) != 1:
        raise ValueError("Expected a unique DXMT Metal compile and link command")
    return compilers[0], linkers[0]


def instrument(original):
    # In immediate mode the compositor may discard many completed draws.
    # This only changes the game's own Metal layer, never the display mode.
    sync = "layer.displaySyncEnabled = props->display_sync_enabled;"
    if original.count(sync) != 1:
        raise ValueError("Unexpected DXMT Metal layer configuration")
    original = original.replace(sync, '''const char *sm_sync = getenv("SM_DISPLAY_SYNC");
    layer.displaySyncEnabled = sm_sync ? strcmp(sm_sync, "0") != 0 : props->display_sync_enabled;
    static dispatch_once_t sm_sync_once;
    dispatch_once(&sm_sync_once, ^{
        fprintf(stderr, "[display] Metal display sync %s\\n", layer.displaySyncEnabled ? "on" : "off");
    });''')
    # Hook both delivery modes before the existing present call. Preserve the
    # command buffer, scheduling policy and presentation arguments verbatim.
    for field in ("arg", "arg0"):
        call = f"  [(id<MTLCommandBuffer>)params->handle presentDrawable:(id<MTLDrawable>)params->{field}"
        call += "];" if field == "arg" else "\n"
        if original.count(call) != 1:
            raise ValueError(f"Unexpected DXMT drawable presentation site for {field}")
        hook = f"  sm_timing_observe((id<CAMetalDrawable>)params->{field}, (id<MTLCommandBuffer>)params->handle);\n"
        original = original.replace(call, hook + call)
    # Time just the synchronous Metal driver call, including cache probes.
    # Leave descriptor creation and subsequent archive maintenance outside it.
    for method, kind in (("Library", "library_data"), ("LibraryWithSource", "library_source"),
                         ("RenderPipelineState", "render"), ("ComputePipelineState", "compute"),
                         ("MeshRenderPipelineState", "mesh"), ("TileRenderPipelineState", "tile")):
        marker = f"_MTLDevice_new{method}(void *obj) {{"
        if original.count(marker) != 1:
            raise ValueError(f"Unexpected DXMT Metal entry for {method}")
        start = original.index(marker)
        stop = original.index("\n}", start)
        result = "params->ret_library" if method.startswith("Library") else "params->ret_pso"
        before = original.index(f"  {result} =", start, stop)
        after = original.index("  params->ret_error =", before, stop)
        original = (original[:before] + "  uint64_t sm_start = sm_diag_enabled ? sm_diag_now() : 0;\n"
                    + original[before:after]
                    + f'  if (sm_diag_enabled) sm_diag_shader("{kind}", sm_start, {result} != 0);\n'
                    + original[after:])
    return '#import "Timing.h"\n' + original


def build_library(build):
    build = build.absolute()
    meson = build / "dxmt-build"
    local = build / "local" / "timing"
    for directory in (meson, local):
        if directory.resolve() != directory or not directory.is_relative_to(Path.cwd()):
            raise ValueError(f"Expected a local DXMT build directory: {directory}")
    if not (meson / "build.ninja").is_file() or not (meson / TARGET).is_file():
        raise ValueError("Run make dxmt first")
    compile_cmd, link_cmd = commands(meson)
    source, = (arg for arg in compile_cmd if arg.endswith(SOURCE))
    upstream = (meson / source).resolve(strict=True)
    generated = instrument(upstream.read_text(encoding="utf-8"))
    old_object = compile_cmd[compile_cmd.index("-o") + 1]
    if link_cmd.count(old_object) != 1:
        raise ValueError("Cannot identify the original DXMT Metal object")
    # Keep all Ninja-owned dependency files untouched.
    for flag in ("-MF", "-MQ", "-MT"):
        while flag in compile_cmd:
            i = compile_cmd.index(flag)
            del compile_cmd[i:i + 2]
    compile_cmd = [arg for arg in compile_cmd if arg not in ("-MD", "-MMD", "-MP")]
    compile_cmd += ["-I" + str(upstream.parent), "-I" + str(Path(__file__).resolve().parent), "-fno-objc-arc"]
    local.mkdir(parents=True, exist_ok=True)
    output = local / "winemetal.dylib"
    with TemporaryDirectory(dir=local) as scratch:
        directory = Path(scratch)
        unit = directory / "winemetal_timing.m"
        obj = directory / "winemetal_timing.o"
        candidate = directory / output.name
        unit.write_text(generated, encoding="utf-8")
        compile_cmd[compile_cmd.index(source)] = str(unit)
        compile_cmd[compile_cmd.index("-o") + 1] = str(obj)
        link_cmd[link_cmd.index(old_object)] = str(obj)
        link_cmd[link_cmd.index("-o") + 1] = str(candidate)
        for cmd in (compile_cmd, link_cmd):
            subprocess.run(cmd, cwd=meson, check=True)
        subprocess.run(["/usr/bin/lipo", "-verify_arch", "arm64", candidate], check=True)
        candidate.replace(output)
    print(f"Built {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    try:
        build_library(parser.parse_args().build)
    except subprocess.CalledProcessError as error:
        if error.stderr:
            print(error.stderr.strip(), file=sys.stderr)
        sys.exit(f"Timing build failed in {error.cmd[0]} with status {error.returncode}")
    except (OSError, ValueError) as error:
        sys.exit(f"Timing build stopped. {error}")
