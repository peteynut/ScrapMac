// Run all runtime checks with python3 tests/run.py from the port directory.
// Minimal guest thread dispatcher to exercise the native callback lifecycle.
#include <assert.h>
#include <stdatomic.h>
#include <unistd.h>
#include "sm_timer.c"

static atomic_int fired;
static pthread_t worker;
static gfn entry;
static void *worker_main(void *param) {
    CPU c = { .rcx = G(param) };
    entry(&c);
    return NULL;
}
uint64_t rt_host_fn(gfn fn, const char *name) {
    entry = fn;
    return 123;
}
uint64_t rt_create_thread(uint64_t stack, uint64_t start, uint64_t param, uint32_t flags, uint32_t *tid) {
    return pthread_create(&worker, NULL, worker_main, PTR(param)) ? 0 : 1;
}
void I_kernel32_dll_CloseHandle(CPU *c) { RET(1); }
void set_last_error(uint32_t err) { assert(!err); }
uint64_t guest_call(CPU *c, uint64_t address, int count, const uint64_t *args) {
    assert(count == 3 && address == 1 && args[1] == 42 && args[2] != 0);
    ++fired;
    return 0;
}
int main(void) {
    CPU state = {.rcx=1, .rdx=42};
    CPU *c = &state;
    I_kernel32_dll_CreateThreadpoolTimer(c);
    A0 = c->rax;
    assert(A0);
    int64_t relative = -100000;
    A1 = G(&relative);
    A2 = 5;
    I_kernel32_dll_SetThreadpoolTimer(c);
    for (int i=0; i<200 && fired<3; ++i)
        usleep(2000);
    A1 = 0;
    I_kernel32_dll_SetThreadpoolTimer(c);
    I_kernel32_dll_WaitForThreadpoolTimerCallbacks(c);
    int after = fired;
    usleep(25000);
    assert(fired == after && fired >= 3);
    int64_t immediate = 0;
    A1=G(&immediate);
    A2=0;
    I_kernel32_dll_SetThreadpoolTimer(c);
    for (int i=0; i<200 && fired==after; ++i)
        usleep(2000);
    I_kernel32_dll_CloseThreadpoolTimer(c);
    pthread_join(worker,NULL);
    assert(fired==after+1);
    puts("PASS timer callback, context, periodic execution, cancel, immediate rearm, close");
}
