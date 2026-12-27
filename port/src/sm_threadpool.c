// Project-local Win64 default work pool. Workers are runtime guest threads so
// each has a guest stack, TLS, and a TEB, even when a callback enters a DLL.
#include <pthread.h>
#include "rt.h"

uint64_t rt_create_thread(uint64_t stack, uint64_t start, uint64_t param, uint32_t flags, uint32_t *tid);
void I_kernel32_dll_CloseHandle(CPU *c);

typedef struct Work {
    uint64_t callback;
    uint64_t context;
    unsigned pending;
    unsigned running;
    unsigned waiters;
    int chore;
    int closed;
    struct Work *next;
} Work;

enum { INVALID_PARAMETER = 87, NO_MEMORY = 8, WORKER_LIMIT = 64 };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static pthread_cond_t finished = PTHREAD_COND_INITIALIZER;
static Work *head;
static Work *tail;
static unsigned queued;
static unsigned workers;
static unsigned busy;

// Each work item appears at most once in the queue regardless of the number of
// submissions. Rotate after each dispatch so one producer can't starve others.
static void append_locked(Work *work) {
    work->next = NULL;
    if (tail)
        tail->next = work;
    else
        head = work;
    tail = work;
}

static void release_if_unused_locked(Work *work) {
    if (work->closed && !work->pending && !work->running && !work->waiters)
        free(work);
}

static void dispatch_work(CPU *c) {
    pthread_mutex_lock(&lock);
    for (;;) {
        while (!head)
            pthread_cond_wait(&ready, &lock);
        Work *work = head;
        head = work->next;
        if (!head)
            tail = NULL;
        if (--work->pending)
            append_locked(work);
        queued--;
        work->running++;
        busy++;
        pthread_mutex_unlock(&lock);

        // The opaque instance is valid only during this particular callback.
        Work *instance = work;
        uint64_t args[] = { G(&instance), work->context, G(work) };
        if (work->chore)
            guest_call(c, work->callback, 1, &args[1]);
        else
            guest_call(c, work->callback, 3, args);

        pthread_mutex_lock(&lock);
        busy--;
        work->running--;
        if (work->waiters && !work->running && !work->pending)
            pthread_cond_broadcast(&finished);
        release_if_unused_locked(work);
    }
}

// Keep the workers for the process lifetime. The SDK tracks all guest stacks
// permanently, so a new guest thread per submitted item would grow without bound.
static int start_worker_locked(void) {
    uint64_t entry = rt_host_fn(dispatch_work, "Win64 thread pool worker");
    uint64_t thread = rt_create_thread(0, entry, 0, 0, NULL);
    if (!thread)
        return 0;
    workers++;
    CPU close_args = { .rcx = thread };
    I_kernel32_dll_CloseHandle(&close_args);
    return 1;
}

static Work *new_work(uint64_t callback, uint64_t context, int chore) {
    if (!callback) {
        set_last_error(INVALID_PARAMETER);
        return NULL;
    }
    Work *work = calloc(1, sizeof *work);
    if (work) {
        work->callback = callback;
        work->context = context;
        work->chore = chore;
        pthread_mutex_lock(&lock);
        int started = workers || start_worker_locked();
        pthread_mutex_unlock(&lock);
        if (started)
            return work;
        free(work);
    }
    set_last_error(NO_MEMORY);
    return NULL;
}

static void submit_work(Work *work) {
    pthread_mutex_lock(&lock);
    if (work && !work->closed) {
        if (!work->pending++)
            append_locked(work);
        queued++;
        if (queued > workers - busy && workers < WORKER_LIMIT)
            start_worker_locked();
        pthread_cond_signal(&ready);
    }
    pthread_mutex_unlock(&lock);
}

static void close_work(Work *work) {
    if (!work)
        return;
    pthread_mutex_lock(&lock);
    work->closed = 1;
    release_if_unused_locked(work);
    pthread_mutex_unlock(&lock);
}

static void cancel_pending_locked(Work *work) {
    if (!work->pending)
        return;
    Work *previous = NULL;
    Work *cursor = head;
    while (cursor && cursor != work) {
        previous = cursor;
        cursor = cursor->next;
    }
    if (!cursor)
        return;
    if (previous)
        previous->next = work->next;
    else
        head = work->next;
    if (tail == work)
        tail = previous;
    queued -= work->pending;
    work->pending = 0;
    if (!work->running)
        pthread_cond_broadcast(&finished);
}

void I_kernel32_dll_CreateThreadpoolWork(CPU *c) {
    // This implementation shares a default pool. It has no custom cleanup groups.
    RET(G(new_work(A0, A1, 0)));
}

void I_kernel32_dll_SubmitThreadpoolWork(CPU *c) {
    submit_work(PTR(A0));
}

void I_kernel32_dll_CloseThreadpoolWork(CPU *c) {
    close_work(PTR(A0));
}

void I_kernel32_dll_WaitForThreadpoolWorkCallbacks(CPU *c) {
    Work *work = PTR(A0);
    if (!work)
        return;
    pthread_mutex_lock(&lock);
    work->waiters++;
    if ((uint32_t)A1)
        cancel_pending_locked(work);
    while (work->pending || work->running)
        pthread_cond_wait(&finished, &lock);
    work->waiters--;
    release_if_unused_locked(work);
    pthread_mutex_unlock(&lock);
}

// The Win64 _Threadpool_chore record has a work handle, a void(*)(void*)
// function, and the argument. A callback can release its own record.
void I_msvcp140_dll___Schedule_chore_details_Concurrency__YAHPEAU_Threadpool_chore_12__Z(CPU *c) {
    uint64_t record = A0;
    if (!record) {
        RET(INVALID_PARAMETER);
        return;
    }
    Work *work = new_work(rd64(record + 8), rd64(record + 16), 1);
    wr64(record, G(work));
    if (!work) {
        RET(get_last_error());
        return;
    }
    submit_work(work);
    RET(0);
}

void I_msvcp140_dll___Release_chore_details_Concurrency__YAXPEAU_Threadpool_chore_12__Z(CPU *c) {
    if (A0) {
        Work *work = PTR(rd64(A0));
        wr64(A0, 0);
        close_work(work);
    }
}
