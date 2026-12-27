"""Build exclusively from the app's trusted recipe and a verified, private game copy."""
import contextlib
import os
from pathlib import Path
import signal
import subprocess
import sys
import time


class Cancelled(BaseException):
    pass


def check_clt():
    """Check without launching Apple's install dialog. The UI owns that action."""
    directories = [Path('/Library/Developer/CommandLineTools')]
    selected = subprocess.run(['/usr/bin/xcode-select', '-p'], text=True, capture_output=True)
    if selected.returncode == 0:
        directories.append(Path(selected.stdout.strip()))
    for folder in directories:
        if not folder.is_dir():
            continue
        env = {'PATH': '/usr/bin:/bin:/usr/sbin:/sbin', 'DEVELOPER_DIR': str(folder)}
        try:
            for tool in ('clang', 'make', 'ar'):
                if subprocess.run(['/usr/bin/xcrun', '-f', tool], env=env, capture_output=True,
                                  timeout=5).returncode != 0:
                    raise ValueError
            sdk = subprocess.check_output(['/usr/bin/xcrun', '--sdk', 'macosx', '--show-sdk-version'],
                                          env=env, stderr=subprocess.DEVNULL, timeout=5, text=True)
            if int(sdk.split('.')[0]) >= 26:
                return folder
        except (subprocess.SubprocessError, ValueError, OSError):
            continue
    return None


def jobs():
    try:
        memory = int(subprocess.check_output(['/usr/sbin/sysctl','-n','hw.memsize'], stderr=subprocess.DEVNULL))
    except (OSError, subprocess.CalledProcessError, ValueError):
        return 4
    return min(8, os.cpu_count() or 2, max(2, memory // (2*1024**3)))


def execute(port, env, log, command, update):
    # Separate group so Stop also ends workers spawned by make, clang and the translator.
    with log.open('ab') as out:
        child = subprocess.Popen(command, cwd=port, env=env, start_new_session=True, stdin=subprocess.DEVNULL,
                                 stdout=out, stderr=subprocess.STDOUT)
        try:
            while child.poll() is None:
                update()
                time.sleep(0.45)
            if child.returncode:
                raise RuntimeError('The local build stopped. See the build log in ScrapMac’s Application Support folder.')
        finally:
            if child.poll() is None:
                with contextlib.suppress(ProcessLookupError):
                    os.killpg(child.pid, signal.SIGTERM)
                with contextlib.suppress(subprocess.TimeoutExpired):
                    child.wait(timeout=3)
                with contextlib.suppress(ProcessLookupError):
                    os.killpg(child.pid, signal.SIGKILL)
                child.wait()


def build(stage, log, emit):
    port, game = stage / 'port', stage / 'pinned'
    tools = check_clt()
    if not tools:
        raise RuntimeError('Install the current Apple Command Line Tools and try again.')
    python = Path(sys.executable).parent
    cache = stage / 'scratch'
    cache.mkdir()
    parallel = jobs()
    env = dict(PATH=str(python)+':/usr/bin:/bin:/usr/sbin:/sbin',
               DEVELOPER_DIR=str(tools), HOME=str(cache), TMPDIR=str(cache),
               PYTHONNOUSERSITE='1', PYTHON_CPU_COUNT=str(parallel), PYTHONDONTWRITEBYTECODE='1',
               CLANG_MODULE_CACHE_PATH=str(cache / 'clang'), LC_ALL='en_US.UTF-8')
    if not (port / 'build/dxmt/VERSION').is_file():
        raise RuntimeError('Missing packaged graphics libraries. Replace the launcher.')
    (port / 'orig.exe').symlink_to(Path('../pinned/Release/ScrapMechanic.exe'))
    # Explicit relative references keep spaces in Application Support and game folders harmless.
    make = ['/usr/bin/make', 'PYTHON=python3', 'CC=/usr/bin/clang', 'OPENSSL=vendor/openssl',
            'LUAJIT_ROOT=vendor/luajit']
    sent = [None]
    def report(stage_name, label, fraction):
        if sent[0] != label:
            sent[0] = label
            emit('progress', stage=stage_name, message=label, fraction=fraction)
    def translating():
        n = min(6, len(list(port.glob('gen*/tables.c'))))
        report('Translating', f'Preparing game code for Apple silicon · {n + 1} of 7', .45 + .22*n/7)
    execute(port, env, log, [*make, 'gen'], translating)
    count = len(list(port.glob('gen*/code_*.c'))) + len(list(port.glob('gen*/tables.c')))
    if count < 10 or not (port / 'gen/tables.c').is_file():
        raise RuntimeError('Incomplete game translation. Verify the Windows installation.')
    def compiling():
        n = len(list((port/'build').glob('gen*/*.o')))
        report('Compiling', f'Building the Mac game · {n} of {count} files', .68 + .28*n/count)
    execute(port, env, log, [*make, '-j'+str(parallel), 'build'], compiling)
    subprocess.run(['/usr/bin/lipo','-verify_arch','arm64',port/'build/boot'], check=True)
