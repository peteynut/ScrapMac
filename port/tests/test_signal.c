// Run all runtime checks with python3 tests/run.py from the port directory.
#include "rt.h"
#include "game.h"
#include "handles.h"
#include <assert.h>
#include <unistd.h>
#include <stdarg.h>
const RtGame rt_game = {0};
static _Thread_local uint32_t error;
void set_last_error(uint32_t code) { error = code; }
uint32_t rt_thread_id(void) { return pthread_main_np() ? 4 : 8; }
void cocoa_pump(int ms) { (void)ms; }
void rt_log(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
}
extern void I_kernel32_dll_SignalObjectAndWait(CPU *);
extern void I_kernel32_dll_CloseHandle(CPU *);
extern void I_kernel32_dll_SetEvent(CPU *);
static uint32_t signal_wait(uint64_t source, uint64_t target, uint32_t ms) {
    CPU c = {.rcx=source,.rdx=target,.r8=ms};
    I_kernel32_dll_SignalObjectAndWait(&c);
    return c.rax;
}
static uint64_t request, reply;
static void *worker(void *arg) {
    (void)arg;
    for (int i=0; i<200; ++i) {
        assert(h_wait(1, &request, 0, 2000) == 0);
        CPU c = {.rcx = reply};
        I_kernel32_dll_SetEvent(&c);
    }
    return NULL;
}
int main(void) {
    request=h_new(h_alloc(HT_EVENT)); reply=h_new(h_alloc(HT_EVENT));
    pthread_t peer;
    assert(!pthread_create(&peer,NULL,worker,NULL));
    for (int i=0; i<200; ++i) assert(signal_wait(request,reply,2000)==0);
    assert(!pthread_join(peer,NULL));
    assert(h_get(reply)->refs==1 && !h_get(reply)->state);
    assert(signal_wait(request,reply,3)==258);
    assert(h_wait(1,&request,0,0)==0);
    assert(signal_wait(request,0,0)==UINT32_MAX && error==6 && !h_get(request)->state);
    assert(signal_wait(0,request,0)==UINT32_MAX && error==6);
    HObj *s=h_alloc(HT_SEMAPHORE);
    s->max=1;
    uint64_t sem=h_new(s);
    assert(signal_wait(sem,request,0)==258 && s->count==1);
    assert(signal_wait(sem,request,0)==UINT32_MAX && error==298 && s->count==1);
    assert(signal_wait(reply,sem,0)==0 && s->count==0);
    HObj *m=h_alloc(HT_MUTEX);
    uint64_t mutex=h_new(m);
    assert(signal_wait(mutex,reply,0)==UINT32_MAX && error==288);
    assert(h_wait(1,&mutex,0,0)==0 && h_wait(1,&mutex,0,0)==0 && m->recursion==2);
    assert(signal_wait(mutex,reply,0)==0 && m->recursion==1 && m->owner==4);
    assert(signal_wait(mutex,reply,0)==258 && m->recursion==0 && m->owner==0);
    assert(signal_wait(request, request, 0)==0 && h_get(request)->state==0);
    uint64_t objects[]={request,reply,sem,mutex};
    for (unsigned i=0; i<4; ++i) {
        CPU c={.rcx=objects[i]};
        assert(h_get(objects[i])->refs==1);
        I_kernel32_dll_CloseHandle(&c);
        assert(!h_get(objects[i]));
    }
    puts("PASS: 200 worker handoffs, event reset, timeouts, invalid handles, semaphore limit, mutex ownership, recursion and reference cleanup.");
}
