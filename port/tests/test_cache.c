#include <assert.h>
#include <stdio.h>
#include <pthread.h>
#include <time.h>
#include "sm_func_cache.h"
static void fn1(CPU *c) {}
static void fn2(CPU *c) {}
enum {Count=4096};
static GFunc a[Count], b[Count];
static void *exercise(void *p) {
    const GFunc *t = p;
    for (int pass=0; pass<3; ++pass) {
        for (int i=0; i<Count; ++i) {
            assert(sm_find_cached(t, Count, t[i].addr) == t[i].fn);
            assert(!sm_find_cached(t, i, t[i].addr));
            assert(!sm_find_cached(t, Count, t[i].addr+1));
        }
    }
    return NULL;
}
int main(void) {
    for (int i=0; i<Count; ++i) {
        a[i] = (GFunc){0x160000000ull + 13*i, i%2 ? fn1 : fn2};
        b[i] = (GFunc){a[i].addr, i%2 ? fn2 : fn1};
    }
    assert(!sm_find_cached(NULL,0,0));
    assert(!sm_find_cached(a,Count,UINT64_MAX));
    pthread_t other;
    assert(!pthread_create(&other,NULL,exercise,b));
    exercise(a);
    assert(!pthread_join(other,NULL));
    for(int i=0;i<Count;++i) {
        assert(sm_find_cached(a,Count,a[i].addr) == a[i].fn);
        assert(sm_find_cached(b,Count,a[i].addr) == b[i].fn);
        assert(sm_find_cached(b,Count,a[i].addr) == b[i].fn);
    }
    puts("Module lookups passed across collisions, misses, tables and threads.");
}
