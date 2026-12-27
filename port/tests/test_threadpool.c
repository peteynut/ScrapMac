// Run all runtime checks with python3 tests/run.py from the port directory.
// Exercise the project-side pool using real pthreads and a small stand-in for
// the SDK guest CPU boundary. No game data, user settings or files are needed.
#include <assert.h>
#include <stdatomic.h>
#include <time.h>
#include <unistd.h>
#include "sm_threadpool.c"

static _Thread_local uint32_t last_error;
void set_last_error(uint32_t code) { last_error = code; }
uint32_t get_last_error(void) { return last_error; }
static unsigned started;
static unsigned closed;
static int deny_workers;
static gfn worker_main;
uint64_t rt_host_fn(gfn f, const char *name) {
    assert(f && name);
    worker_main = f;
    return 1234;
}
static void *launch(void *arg) {
    CPU c = {0};
    gfn main_fn = (gfn)arg;
    main_fn(&c);
    return NULL;
}
uint64_t rt_create_thread(uint64_t stack, uint64_t start, uint64_t param, uint32_t flags, uint32_t *tid) {
    assert(stack == 0 && start == 1234 && !param && !flags && !tid);
    if (deny_workers || started >= 4)
        return 0;
    pthread_t t;
    assert(!pthread_create(&t,NULL,launch,(void *)worker_main));
    assert(!pthread_detach(t));
    return ++started;
}
void I_kernel32_dll_CloseHandle(CPU *c) {
    assert(c->rcx == started);
    closed++;
}
static atomic_uint calls;
static atomic_uint gate;
static atomic_uint chore_done;
static atomic_uint waiting;
static atomic_uint self_released;
static uintptr_t expected_context;
static int argument;
static uint64_t record[3];
uint64_t guest_call(CPU *c, uint64_t addr, int nargs, const uint64_t *args) {
    assert(c);
    if (addr == 12) {
        assert(nargs == 1 && args[0] == G(&argument));
        CPU callback = {.rcx = G(record)};
        I_msvcp140_dll___Release_chore_details_Concurrency__YAXPEAU_Threadpool_chore_12__Z(&callback);
        atomic_store(&chore_done,1);
        return 0;
    }
    assert(nargs == 3 && args[0] && args[1] == expected_context && args[2]);
    if (addr == 13) {
        CPU callback = {.rcx = args[2]};
        I_kernel32_dll_CloseThreadpoolWork(&callback);
        atomic_store(&self_released,1);
        return 0;
    }
    assert(addr == 11);
    atomic_fetch_add(&calls,1);
    while (!atomic_load(&gate))
        usleep(1000);
    return 0;
}
static void wait_until(atomic_uint *value, unsigned target) {
    for (int i=0; i<5000 && atomic_load(value)<target; i++)
        usleep(1000);
    assert(atomic_load(value) >= target);
}
static void *wait_work(void *ptr) {
    CPU cpu = {.rcx = G(ptr)};
    atomic_store(&waiting,1);
    I_kernel32_dll_WaitForThreadpoolWorkCallbacks(&cpu);
    atomic_store(&waiting,2);
    return NULL;
}

int main(void) {
    alarm(12);
    CPU cpu = {0};
    I_kernel32_dll_CreateThreadpoolWork(&cpu);
    assert(!cpu.rax && get_last_error()==87);
    cpu.rcx = 11;
    expected_context = G(&argument);
    cpu.rdx = expected_context;
    deny_workers = 1;
    I_kernel32_dll_CreateThreadpoolWork(&cpu);
    assert(!cpu.rax && get_last_error()==8);
    deny_workers = 0;
    I_kernel32_dll_CreateThreadpoolWork(&cpu);
    assert(cpu.rax);
    uint64_t first = cpu.rax;
    cpu.rcx = first;
    for(int i=0;i<4;i++)
        I_kernel32_dll_SubmitThreadpoolWork(&cpu);
    wait_until(&calls,4);
    assert(started == 4 && closed == started);
    cpu.rcx = 11;
    cpu.rdx = expected_context;
    I_kernel32_dll_CreateThreadpoolWork(&cpu);
    cpu.rcx = cpu.rax;
    for (int i=0; i<20; i++)
        I_kernel32_dll_SubmitThreadpoolWork(&cpu);
    cpu.rdx = 1;
    I_kernel32_dll_WaitForThreadpoolWorkCallbacks(&cpu);
    I_kernel32_dll_CloseThreadpoolWork(&cpu);
    assert(atomic_load(&calls) == 4);
    pthread_t waiter;
    assert(!pthread_create(&waiter,NULL,wait_work,PTR(first)));
    wait_until(&waiting,1);
    usleep(5000);
    assert(atomic_load(&waiting)==1);
    atomic_store(&gate,1);
    assert(!pthread_join(waiter,NULL));
    assert(atomic_load(&waiting)==2);
    cpu.rcx=first;
    cpu.rdx=0;
    for(int i=0;i<1000;i++)
        I_kernel32_dll_SubmitThreadpoolWork(&cpu);
    I_kernel32_dll_WaitForThreadpoolWorkCallbacks(&cpu);
    assert(atomic_load(&calls)==1004);
    atomic_store(&gate,0);
    for(int i=0;i<8;i++)
        I_kernel32_dll_SubmitThreadpoolWork(&cpu);
    I_kernel32_dll_CloseThreadpoolWork(&cpu);
    atomic_store(&gate,1);
    wait_until(&calls,1012);
    cpu.rcx=13;
    cpu.rdx=expected_context;
    I_kernel32_dll_CreateThreadpoolWork(&cpu);
    cpu.rcx=cpu.rax;
    I_kernel32_dll_SubmitThreadpoolWork(&cpu);
    wait_until(&self_released,1);
    record[1]=12;
    record[2]=G(&argument);
    cpu.rcx=G(record);
    I_msvcp140_dll___Schedule_chore_details_Concurrency__YAHPEAU_Threadpool_chore_12__Z(&cpu);
    assert(cpu.rax==0);
    wait_until(&chore_done,1);
    assert(!record[0]);
    puts("PASS worker reuse, 1012 callbacks, cancellation, wait, deferred close, callback self-close, MSVC chore release");
    return 0;
}
