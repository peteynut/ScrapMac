#!/bin/bash
# Build against a local Steam installation. No games are downloaded or launched.
set -euo pipefail
die() { printf 'Build stopped. %s\n' "$*" >&2; exit 1; }
usage() {
    cat <<'HELP'
Run ./build-native.sh [--check] ["/path/to/Scrap Mechanic"]
The game folder must contain Release/ScrapMechanic.exe. The default is the
Obelisk Steam installation for this Mac user. --check validates paths and
local tools without downloading dependencies, compiling or launching anything.

Use an Apple silicon Mac with Xcode, the Metal toolchain and Python 3.13.
The build fetches pinned open-source dependencies and creates local build
files under this folder. Keep port/gen*, port/build and game files private.
The native executable is port/build/boot. Building it does not verify gameplay.

Optional variables
  PYTHON_BIN    Python executable, for example /opt/homebrew/bin/python3.13
  JOBS          Concurrent compilation jobs, default 8
  LLVM15_ROOT   Prebuilt LLVM 15 tree with install/{include,lib} and
                src/llvm/LICENSE.TXT. For builds linked with zstd, include
                install/lib/libzstd.a and install/zstd/LICENSE.
                Leave unset to build LLVM 15.0.7 using the framework recipe.
Use a fresh copy of the project when changing LLVM sources or game installs.
HELP
}
check_only=0
case "${1:-}" in
    --help|-h) usage; exit 0 ;;
    --check) check_only=1; shift ;;
    -*) usage >&2; exit 2 ;;
esac
[[ $# -le 1 ]] || { usage >&2; exit 2; }
root=$(cd "$(dirname "$0")" && pwd -P)
port="$root/port"
cache="$root/.native"
game=${1:-}
if [[ -z "$game" ]]; then
    for candidate in "$HOME/Library/Application Support/"*[Oo]belisk*/Games/Steam/steam-387990-windows; do
        [[ -f "$candidate/Release/ScrapMechanic.exe" ]] || continue
        [[ -z "$game" ]] || die "Multiple installs found. Specify a game folder."
        game="$candidate"
    done
    [[ -n "$game" ]] || die "Specify a Steam game directory."
fi
jobs=${JOBS:-8}
framework_rev=71aa9fae79a0b9bcdca6d847e604cc7819c933ec
dxmt_rev=0060b56d03e841f345dd6c261342b43a8cf8ad4a
directx_rev=9df86f2341616ef1888ae59919feaa6d4fad693d
framework_url=https://github.com/NightSightProductions/Recomp-Framework.git

[[ $(uname -s) == Darwin && $(uname -m) == arm64 ]] || die 'Use an ARM64 macOS terminal.'
[[ $jobs =~ ^[1-9][0-9]*$ ]] || die 'JOBS must be a positive integer.'
[[ -d "$game/Release" ]] || die "Cannot find the Release folder under $game"
game=$(cd "$game" && pwd -P)
[[ -f "$game/Release/ScrapMechanic.exe" ]] || die "Missing $game/Release/ScrapMechanic.exe"
for file in Makefile modules.mk native.txt patches.txt src/game.c src/sm_pacing.c src/sm_phase.c src/sm_phase.h scripts/frame_phases.py src/sm_wait_profile.h src/sm_rtti.c src/sm_cursors.c src/sm_func_cache.h \
    display.mk inventory.mk cursors.mk scripts/fullscreen.inc scripts/window_cursor.py scripts/host_cursor.py scripts/stream_copy.py scripts/module_lookup.py \
    scripts/steam_inventory.inc scripts/steam_inventory.py scripts/steam_network.py scripts/steam_network.inc scripts/steam_messages.inc scripts/steam_netutils.inc scripts/exact_display.py scripts/fxsave.py; do
    [[ -f "$port/$file" ]] || die "Missing $port/$file"
done
if grep -q 'scripts/trace_targets.py' "$port/Makefile"; then
    [[ -f "$port/scripts/trace_targets.py" ]] || die 'Missing port/scripts/trace_targets.py'
fi
for dir in "$cache" "$port" "$port/framework" "$port/build"; do
    [[ ! -L "$dir" ]] || die "This build directory must be local, not a symlink: $dir"
done
[[ -x "$root/tooling/xcrun" ]] || die 'Run chmod +x tooling/xcrun in the project folder.'
export PATH="$root/tooling:/opt/homebrew/bin:$PATH"
python_bin=${PYTHON_BIN:-$(command -v python3.13 || command -v python3 || true)}
[[ -n "$python_bin" ]] || die 'Python 3.13 is required.'
python_bin=$(command -v "$python_bin") || die 'Cannot find PYTHON_BIN.'
"$python_bin" -c 'import sys; sys.exit(sys.version_info[:2] != (3, 13))' || die 'Select Python 3.13 using PYTHON_BIN.'
[[ -f /opt/homebrew/include/luajit-2.1/lua.h && -f /opt/homebrew/lib/libluajit-5.1.a ]] || die "Install the ARM64 Homebrew luajit package first."
[[ -f /opt/homebrew/opt/openssl@3/lib/libssl.a ]] || die "Install Homebrew openssl@3 first."
for tool in git make clang; do command -v "$tool" >/dev/null || die "Missing $tool"; done
xcrun -sdk macosx metal --version >/dev/null || die 'Xcode needs the Metal toolchain.'

# Read the binding names from the trusted project module list without evaluating it.
check_game_link() {
    local source="$game/Release/$1" link="$port/$2"
    [[ -f "$source" ]] || die "Missing $source"
    if [[ -L "$link" ]]; then
        [[ "$source" -ef "$link" ]] || die "An existing link points elsewhere: $link"
    elif [[ -e "$link" ]]; then
        die "Refusing to replace $link"
    elif [[ $check_only == 0 ]]; then
        ln -s "$source" "$link"
    fi
}
bind_inputs() {
    check_game_link ScrapMechanic.exe orig.exe
    while read -r name filename; do
        [[ "$name" =~ ^[A-Za-z0-9_]+$ && "$filename" =~ ^[A-Za-z0-9_.-]+$ ]] || die 'Invalid DLL name in modules.mk'
        check_game_link "$filename" "orig_${name}.dll"
    done < <(awk '$1 ~ /_FILE$/ && $2 == "=" { sub(/_FILE$/, "", $1); print $1, $3 }' "$port/modules.mk")
}
llvm=${LLVM15_ROOT:-}
if [[ -n "$llvm" ]]; then
    [[ -d "$llvm" ]] || die "Cannot find LLVM15_ROOT $llvm"
    llvm=$(cd "$llvm" && pwd -P)
    for file in install/include/llvm/Config/llvm-config.h install/lib/libLLVMBitWriter.a src/llvm/LICENSE.TXT; do
        [[ -f "$llvm/$file" ]] || die "Missing $llvm/$file"
    done
    grep -Eq '^#define LLVM_VERSION_MAJOR[[:space:]]+15$' "$llvm/install/include/llvm/Config/llvm-config.h" || die 'Expected LLVM 15.'
    if [[ -f "$llvm/install/lib/libzstd.a" ]]; then
        [[ -f "$llvm/install/zstd/LICENSE" ]] || die "Missing $llvm/install/zstd/LICENSE"
    fi
fi
if [[ $check_only == 1 ]]; then
    bind_inputs
    printf 'Checked game inputs, project files and local tools for %s\n' "$game"
    exit 0
fi

"$python_bin" "$root/pin_install.py" "$game" "$root/pinned"
game="$root/pinned"
# Keep venv, dependency caches and the build home next to this script.
unset PYTHONHOME PYTHONPATH VIRTUAL_ENV DXMT_LLVM_DIR CFLAGS CXXFLAGS CPPFLAGS LDFLAGS MAKEFLAGS
export HOME="$cache/home" TMPDIR="$cache/tmp" XDG_CACHE_HOME="$cache/cache"
export PIP_DISABLE_PIP_VERSION_CHECK=1 PIP_CACHE_DIR="$cache/pip" PYTHONNOUSERSITE=1
export CMAKE_BUILD_PARALLEL_LEVEL="$jobs" PYTHON_CPU_COUNT="$jobs"
mkdir -p "$HOME" "$TMPDIR" "$XDG_CACHE_HOME"
bind_inputs
if [[ ! -x "$cache/venv/bin/python3" ]]; then
    "$python_bin" -m venv "$cache/venv"
fi
export PATH="$cache/venv/bin:$PATH"
python3 -m pip install --only-binary=:all: capstone==5.0.6 lief==0.16.6 meson==1.13.1 ninja==1.13.2 cmake==3.31.10

cd "$port"
if [[ ! -d framework/.git ]]; then
    [[ ! -e framework ]] || die 'Expected a fresh port/framework or a pinned Git checkout.'
    git init -q framework
    git -C framework remote add origin "$framework_url"
fi
if ! git -C framework rev-parse --verify HEAD >/dev/null 2>&1; then
    git -C framework fetch --depth 1 "$framework_url" "$framework_rev"
    git -C framework checkout --detach "$framework_rev"
fi
[[ $(git -C framework rev-parse HEAD) == "$framework_rev" ]] || die 'Unexpected framework revision.'
dxmt=framework/third_party/dxmt
git -C framework submodule update --init --depth 1 third_party/dxmt
[[ $(git -C "$dxmt" rev-parse HEAD) == "$dxmt_rev" ]] || die 'Unexpected DXMT revision.'
git -C "$dxmt" submodule update --init --depth 1 include/native/directx
[[ $(git -C "$dxmt/include/native/directx" rev-parse HEAD) == "$directx_rev" ]] || die 'Unexpected DirectX headers.'

# The recompiler parallelizes each image internally. Launch one image at a time.
make gen
if [[ -n "$llvm" ]]; then
    # dxmt.mk expects a relative path without spaces. Keep the source licence
    # in the original tree for the framework's staging step.
    if [[ ! -e "$cache/llvm15" && ! -L "$cache/llvm15" ]]; then
        ln -s "$llvm" "$cache/llvm15"
    fi
    [[ "$cache/llvm15" -ef "$llvm" ]] || die 'Prebuilt LLVM location changed. Use a fresh project.'
    export DXMT_LLVM_DIR=../.native/llvm15
    if [[ -f "$llvm/install/lib/libzstd.a" ]]; then
        # Some LLVM distributions need an explicit zstd archive. Pass a
        # Meson array so spaces in the library path remain part of one argument.
        minimum=-mmacosx-version-min=26.0
        link_args=$(python3 -c 'import sys; print(repr(sys.argv[1:]))' "$minimum" "$llvm/install/lib/libzstd.a")
        if [[ ! -f build/dxmt-build/meson-private/coredata.dat ]]; then
            MACOSX_DEPLOYMENT_TARGET=26.0 meson setup build/dxmt-build "$dxmt" \
                --buildtype=release "-Dnative_llvm_path=$llvm/install" \
                "-Dc_args=$minimum" "-Dcpp_args=$minimum" \
                "-Dc_link_args=$link_args" "-Dcpp_link_args=$link_args"
        else
            meson configure build/dxmt-build "-Dc_link_args=$link_args" "-Dcpp_link_args=$link_args"
        fi
    fi
fi
# dxmt.mk applies the host-window patches, compiles Metal shaders, and stages
# DXMT's four libraries and notices. Without a prebuilt tree it also builds LLVM.
make dxmt
python3 -B "$root/timing/build.py" build
cp build/local/timing/winemetal.dylib build/dxmt/winemetal.dylib
if [[ -n "$llvm" && -f "$llvm/install/lib/libzstd.a" ]]; then
    cp "$llvm/install/zstd/LICENSE" build/dxmt/LICENSE-zstd.txt
fi
make -j"$jobs" build
/usr/bin/lipo -verify_arch arm64 build/boot
python3 -B "$root/bundle_game.py" build
printf 'ARM64 executable built at %s/port/build/boot\n' "$root"
printf 'No game was started. This build does not verify in-game graphics or playability.\n'
