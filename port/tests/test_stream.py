"""Compile the scalar and bulk transfer on synthetic aliased and disjoint data."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

tests = Path(__file__).resolve().parent
sys.path.insert(0,str(tests.parent / 'scripts'))
from stream_copy import coalesce, fields


def check(port):
    source = r"""
#include "cpu.h"
#include <assert.h>
#include <stdio.h>
#include <time.h>
"""
    for name, build in [('scalar',fields), ('bulk',coalesce)]:
        source += f"""
static __attribute__((noinline)) uint64_t {name}(uint64_t R_rcx, uint64_t R_r8) {{
    uint64_t R_rax = 0;
{build('R_rcx','R_r8',0)}
    return R_rax;
}}
"""
    source += r"""
int main(void) {
    unsigned char a[224], b[224];
    for (unsigned src = 64; src < 80; ++src)
        for (unsigned dst = 0; dst <= 176; ++dst) {
            for (unsigned i = 0; i < sizeof(a); ++i)
                a[i] = b[i] = (unsigned char)(i * 313 + 37);
            uint64_t x = scalar((uintptr_t)(a+src),(uintptr_t)(a+dst));
            uint64_t y = bulk((uintptr_t)(b+src),(uintptr_t)(b+dst));
            assert(x==y && !memcmp(a,b,sizeof a));
        }
    printf("All 2832 aliasing, alignment and register cases passed.\n");
    for (int i = 0; i < 2; ++i) {
        uint64_t (*fn)(uint64_t, uint64_t) = i ? bulk : scalar;
        uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC);
        for (int j = 0; j < 2000000; ++j)
            fn((uintptr_t)a,(uintptr_t)b);
        printf("%s %.2f ns/record in synthetic hot-cache test\n", i ? "bulk" : "scalar",
          (clock_gettime_nsec_np(CLOCK_MONOTONIC)-start)/2e6);
    }
    return 0;
}
"""
    with tempfile.TemporaryDirectory() as d:
        exe = Path(d)/'copy-test'
        subprocess.run(['xcrun','clang','-arch','arm64','-O2','-I',port/'framework/win64/runtime',
                        '-I', port/'framework', '-x','c','-','-o',exe],input=source,text=True,check=True)
        subprocess.run([exe],check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--port', type=Path, default=tests.parent)
    check(parser.parse_args().port.resolve())
