// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SDL 2 init, time, threads, mutexes, condition variables and semaphores
// on FreeRTOS, for The Ur-Quan Masters. After tanmatsu-xcom's
// port/sdl12_thread.c.
//
// A global constructor creates a mutex before the scheduler runs, so the
// FreeRTOS objects are made at their first use, not in SDL_Create*.
//
// The tick is 10 ms (CONFIG_FREERTOS_HZ is not set, so 100). The main loop
// waits for the rest of a 16.7 ms frame with SDL_Delay: in ticks that would
// be 10 or 20 ms. So SDL_Delay sleeps whole ticks, then the rest on an
// esp_timer, which is exact to the microsecond; the task blocks meanwhile.

#include <SDL.h>

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "tpk_crashlog.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "uqm_port.h"

static char const TAG[] = "sdl-core";

// SDL's per-thread error record, as SDL/src/SDL_error_c.h (SDL 2.32.10)
// has it. That header pulls in SDL_internal.h, which wants SDL's own build
// flags, so the struct is copied here. SDL_GetErrBuf() below hands it to
// SDL's compiled SDL_error.c: keep the two the same.
typedef struct SDL_error {
    int              error;  // 1 while the text is an error
    char*            str;
    size_t           len;
    SDL_realloc_func realloc_func;
    SDL_free_func    free_func;
} SDL_error;

SDL_error* SDL_GetErrBuf(void);

// Guards the first use of each object, and the threads' state.
static portMUX_TYPE core_lock = portMUX_INITIALIZER_UNLOCKED;

static bool scheduler_running(void)
{
    return xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED;
}

// ---- Init ----

static Uint32 init_flags;

int SDL_Init(Uint32 flags)
{
    // The sound needs nothing here: the mixer starts its own output.
    if (flags & (SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER)) {
        uqm_events_start();
    }
    init_flags |= flags;
    return 0;
}

int SDL_InitSubSystem(Uint32 flags)
{
    return SDL_Init(flags);
}

void SDL_QuitSubSystem(Uint32 flags)
{
    init_flags &= ~flags;
}

Uint32 SDL_WasInit(Uint32 flags)
{
    return flags == 0 ? init_flags : (init_flags & flags);
}

// The game calls this when it stops its video. Restarting and leaving are
// for port/uqm_tanmatsu.cpp, so this only forgets the flags.
void SDL_Quit(void)
{
    init_flags = 0;
}

void SDL_SetMainReady(void)
{
}

const char* SDL_GetPlatform(void)
{
    return "Tanmatsu";
}

void SDL_GetVersion(SDL_version* ver)
{
    if (ver != NULL) {
        SDL_VERSION(ver);
    }
}

// ---- Progress ----

void uqm_core_progress(void)
{
    tpk_crashlog_progress();
}

// ---- Per thread: the error text and the timer for SDL_Delay ----

typedef struct {
    SDL_error          error;
    SemaphoreHandle_t  wake;   // given by the timer
    esp_timer_handle_t timer;  // made at the thread's first SDL_Delay
} thread_local_t;

static pthread_key_t local_key;
static bool          local_key_made;

// Runs when a task that used SDL ends.
static void free_local(void* data)
{
    thread_local_t* local = (thread_local_t*)data;
    if (local->error.str != NULL && local->error.free_func != NULL) {
        local->error.free_func(local->error.str);
    }
    if (local->timer != NULL) {
        esp_timer_stop(local->timer);
        esp_timer_delete(local->timer);
    }
    if (local->wake != NULL) {
        vSemaphoreDelete(local->wake);
    }
    free(local);
}

// This thread's state, NULL before the scheduler runs or without memory.
static thread_local_t* get_local(void)
{
    if (!scheduler_running()) {
        return NULL;
    }
    if (!local_key_made) {
        pthread_key_t key;
        if (pthread_key_create(&key, free_local) != 0) {
            return NULL;
        }
        bool lost = false;
        taskENTER_CRITICAL(&core_lock);
        if (local_key_made) {
            lost = true;
        } else {
            local_key      = key;
            local_key_made = true;
        }
        taskEXIT_CRITICAL(&core_lock);
        if (lost) {
            pthread_key_delete(key);
        }
    }
    thread_local_t* local = (thread_local_t*)pthread_getspecific(local_key);
    if (local == NULL) {
        local = (thread_local_t*)calloc(1, sizeof(*local));
        if (local == NULL) {
            return NULL;
        }
        // As SDL_GetErrBuf() in SDL/src/thread/SDL_thread.c: the text
        // grows as SDL_SetError() needs, with SDL's own allocator.
        SDL_GetOriginalMemoryFunctions(NULL, NULL, &local->error.realloc_func, &local->error.free_func);
        if (pthread_setspecific(local_key, local) != 0) {
            free(local);
            return NULL;
        }
    }
    return local;
}

// SDL_SetError() and SDL_GetError() (SDL/src/SDL_error.c) keep the text
// per thread. Before the scheduler runs there is only one.
SDL_error* SDL_GetErrBuf(void)
{
    thread_local_t* local = get_local();
    if (local != NULL) {
        return &local->error;
    }
    static SDL_error shared;
    static char      shared_text[128];
    shared.str = shared_text;
    shared.len = sizeof(shared_text);
    return &shared;
}

// ---- Time ----

Uint32 SDL_GetTicks(void)
{
    return (Uint32)(esp_timer_get_time() / 1000);
}

Uint64 SDL_GetTicks64(void)
{
    return (Uint64)(esp_timer_get_time() / 1000);
}

Uint64 SDL_GetPerformanceCounter(void)
{
    return (Uint64)esp_timer_get_time();
}

Uint64 SDL_GetPerformanceFrequency(void)
{
    return 1000000;
}

// Whole ticks, rounded up, at least one: never shorter than asked.
static TickType_t ms_to_ticks(Uint32 ms)
{
    const TickType_t ticks = (TickType_t)(((uint64_t)ms * configTICK_RATE_HZ + 999) / 1000);
    return ticks > 0 ? ticks : 1;
}

static void delay_done(void* arg)
{
    xSemaphoreGive((SemaphoreHandle_t)arg);
}

// Sleeps `us` on this task's timer. The timer gives a semaphore, not a task
// notification: display.c and sdlog.c use notifications for their own tasks.
static void sleep_us(int64_t us)
{
    if (us <= 0) {
        return;
    }
    if (us < 50) {
        esp_rom_delay_us((uint32_t)us);  // shorter than two task switches
        return;
    }
    thread_local_t* local = get_local();
    if (local != NULL && local->timer == NULL) {
        if (local->wake == NULL) {
            local->wake = xSemaphoreCreateBinary();
        }
        if (local->wake != NULL) {
            const esp_timer_create_args_t args = {
                .callback        = delay_done,
                .arg             = local->wake,
                .dispatch_method = ESP_TIMER_TASK,
                .name            = "sdl-delay",
            };
            if (esp_timer_create(&args, &local->timer) != ESP_OK) {
                local->timer = NULL;
            }
        }
    }
    if (local == NULL || local->timer == NULL || esp_timer_start_once(local->timer, (uint64_t)us) != ESP_OK) {
        vTaskDelay(1);  // no timer: sleep to the next tick
        return;
    }
    xSemaphoreTake(local->wake, portMAX_DELAY);
}

// As tanmatsu-xcom's port/sdl12_core.c: whole ticks first, the rest on the
// timer. Never a busy wait (but for less than 50 us), never shorter than
// asked.
void SDL_Delay(Uint32 ms)
{
    if (!scheduler_running()) {
        return;
    }
    if (ms == 0) {
        taskYIELD();
        return;
    }
    const int64_t    end   = esp_timer_get_time() + (int64_t)ms * 1000;
    const TickType_t ticks = pdMS_TO_TICKS(ms);
    // vTaskDelay(n) sleeps between n - 1 and n ticks: one tick less than
    // asked never sleeps too long.
    if (ticks >= 2) {
        vTaskDelay(ticks - 1);
    }
    sleep_us(end - esp_timer_get_time());
}

// ---- Threads ----

// The stacks live in PSRAM. UQM asks for 1024 bytes, which its SDL layer
// does not pass on.
#define THREAD_STACK_DEFAULT (128 * 1024)

struct SDL_Thread {
    SDL_ThreadFunction fn;
    void*              data;
    int                status;
    TaskHandle_t       task;
    SemaphoreHandle_t  done;      // given when fn has returned
    bool               finished;  // fn has returned
    bool               detached;  // nobody waits: the thread frees itself
};

static void free_thread(SDL_Thread* t)
{
    vSemaphoreDelete(t->done);
    free(t);
}

static void thread_entry(void* arg)
{
    SDL_Thread* t = (SDL_Thread*)arg;
    t->status     = t->fn(t->data);
    taskENTER_CRITICAL(&core_lock);
    const bool detached = t->detached;
    t->finished         = true;
    taskEXIT_CRITICAL(&core_lock);
    if (detached) {
        free_thread(t);
    } else {
        // The waiter frees t: do not touch it after this.
        xSemaphoreGive(t->done);
    }
    uqm_tanmatsu_thread_ends();
    vTaskDeleteWithCaps(NULL);
}

SDL_Thread* SDL_CreateThreadWithStackSize(SDL_ThreadFunction fn, const char* name, const size_t stacksize, void* data)
{
    SDL_Thread* t = (SDL_Thread*)calloc(1, sizeof(SDL_Thread));
    if (t == NULL) {
        SDL_OutOfMemory();
        return NULL;
    }
    t->fn                   = fn;
    t->data                 = data;
    t->done                 = xSemaphoreCreateBinary();
    const uint32_t stack    = stacksize > 0 ? (uint32_t)stacksize : THREAD_STACK_DEFAULT;
    // UQM makes two threads (sdlthreads.c gives both the same name): the
    // game itself (Starcon2Main), then the sound decoder, which sleeps
    // between its blocks. Both on core 0; core 1 draws, mixes and presents.
    static bool game_made;
    const UBaseType_t prio  = game_made ? UQM_DECODER_PRIORITY : UQM_GAME_PRIORITY;
    const char*       label = (name != NULL && name[0] != '\0') ? name : "SDLThread";
    if (t->done == NULL || xTaskCreatePinnedToCoreWithCaps(thread_entry, label, stack, t, prio, &t->task, 0,
                                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        if (t->done != NULL) {
            vSemaphoreDelete(t->done);
        }
        free(t);
        SDL_SetError("Could not start a thread");
        ESP_LOGE(TAG, "Could not start thread %s (%lu KB stack)", label, (unsigned long)(stack / 1024));
        return NULL;
    }
    if (!game_made) {
        game_made = true;
        uqm_tanmatsu_game_task(t->task);
    }
    ESP_LOGI(TAG, "Thread %s started, %lu KB stack in PSRAM", label, (unsigned long)(stack / 1024));
    return t;
}

SDL_Thread* SDL_CreateThread(SDL_ThreadFunction fn, const char* name, void* data)
{
    return SDL_CreateThreadWithStackSize(fn, name, 0, data);
}

void SDL_WaitThread(SDL_Thread* thread, int* status)
{
    if (thread == NULL) {
        return;
    }
    xSemaphoreTake(thread->done, portMAX_DELAY);
    if (status != NULL) {
        *status = thread->status;
    }
    free_thread(thread);
}

void SDL_DetachThread(SDL_Thread* thread)
{
    if (thread == NULL) {
        return;
    }
    taskENTER_CRITICAL(&core_lock);
    const bool finished = thread->finished;
    if (!finished) {
        thread->detached = true;
    }
    taskEXIT_CRITICAL(&core_lock);
    if (finished) {
        // Its semaphore is given or about to be.
        SDL_WaitThread(thread, NULL);
    }
}

// The task handle, as SDL_GetThreadID() gives it.
SDL_threadID SDL_ThreadID(void)
{
    return (SDL_threadID)(uintptr_t)xTaskGetCurrentTaskHandle();
}

SDL_threadID SDL_GetThreadID(SDL_Thread* thread)
{
    return thread != NULL ? (SDL_threadID)(uintptr_t)thread->task : SDL_ThreadID();
}

// ---- Made at first use ----

// Gives *slot the object that `make` creates, once, also when two tasks
// get here together. Returns NULL before the scheduler runs.
static SemaphoreHandle_t first_use(SemaphoreHandle_t volatile* slot, SemaphoreHandle_t (*make)(UBaseType_t),
                                   UBaseType_t arg)
{
    SemaphoreHandle_t h = *slot;
    if (h != NULL || !scheduler_running()) {
        return h;
    }
    SemaphoreHandle_t made = make(arg);
    if (made == NULL) {
        // FreeRTOS objects live in internal RAM, and it is gone. The game
        // never checks a lock call: running on without the lock would race
        // its threads, and a condition wait that returns at once spins for
        // ever (ThreadPool.cpp). Stop here, with a crash record that says why.
        ESP_LOGE(TAG, "Out of internal RAM for a mutex or semaphore (%u bytes free)",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        abort();
    }
    taskENTER_CRITICAL(&core_lock);
    h = *slot;
    if (h == NULL) {
        *slot = made;
        h     = made;
        made  = NULL;
    }
    taskEXIT_CRITICAL(&core_lock);
    if (made != NULL) {
        vSemaphoreDelete(made);
    }
    return h;
}

// ---- Mutexes ----

// SDL mutexes are recursive: ThreadPool and ReadWriteLock rely on it.
struct SDL_mutex {
    SemaphoreHandle_t volatile h;
};

static SemaphoreHandle_t make_mutex(UBaseType_t unused)
{
    (void)unused;
    return xSemaphoreCreateRecursiveMutex();
}

SDL_mutex* SDL_CreateMutex(void)
{
    SDL_mutex* m = (SDL_mutex*)calloc(1, sizeof(SDL_mutex));
    if (m == NULL) {
        SDL_OutOfMemory();
    }
    return m;
}

void SDL_DestroyMutex(SDL_mutex* mutex)
{
    if (mutex == NULL) {
        return;
    }
    if (mutex->h != NULL) {
        vSemaphoreDelete(mutex->h);
    }
    free(mutex);
}

// Before the scheduler runs there is one task, and nothing to lock out.
int SDL_LockMutex(SDL_mutex* mutex)
{
    if (mutex == NULL) {
        return 0;
    }
    SemaphoreHandle_t h = first_use(&mutex->h, make_mutex, 0);
    if (h == NULL) {
        return scheduler_running() ? SDL_SetError("Could not make a mutex") : 0;
    }
    xSemaphoreTakeRecursive(h, portMAX_DELAY);
    return 0;
}

int SDL_TryLockMutex(SDL_mutex* mutex)
{
    if (mutex == NULL) {
        return 0;
    }
    SemaphoreHandle_t h = first_use(&mutex->h, make_mutex, 0);
    if (h == NULL) {
        return scheduler_running() ? SDL_SetError("Could not make a mutex") : 0;
    }
    return xSemaphoreTakeRecursive(h, 0) == pdTRUE ? 0 : SDL_MUTEX_TIMEDOUT;
}

int SDL_UnlockMutex(SDL_mutex* mutex)
{
    if (mutex == NULL || mutex->h == NULL) {
        return 0;
    }
    return xSemaphoreGiveRecursive(mutex->h) == pdTRUE ? 0 : SDL_SetError("Mutex not held");
}

// ---- Semaphores ----

// FreeRTOS counting semaphores need a highest count; SDL's have none.
#define SEM_MAX_COUNT 0x7fffffffu

struct SDL_semaphore {
    SemaphoreHandle_t volatile h;
    Uint32                     count;  // until h is made
};

// The lock of SDL's lists of blit maps (components/uqm/patch_sdl_pixels.cmake).
static SemaphoreHandle_t volatile blit_map_mutex;

void uqm_blit_map_lock(void)
{
    xSemaphoreTakeRecursive(first_use(&blit_map_mutex, make_mutex, 0), portMAX_DELAY);
}

void uqm_blit_map_unlock(void)
{
    xSemaphoreGiveRecursive(blit_map_mutex);
}

static SemaphoreHandle_t make_sem(UBaseType_t initial)
{
    return xSemaphoreCreateCounting(SEM_MAX_COUNT, initial);
}

// The semaphore, made with the count it had so far.
static SemaphoreHandle_t sem_handle(SDL_sem* sem)
{
    return first_use(&sem->h, make_sem, sem->count);
}

SDL_sem* SDL_CreateSemaphore(Uint32 initial_value)
{
    SDL_sem* sem = (SDL_sem*)calloc(1, sizeof(SDL_sem));
    if (sem == NULL) {
        SDL_OutOfMemory();
        return NULL;
    }
    sem->count = initial_value;
    return sem;
}

void SDL_DestroySemaphore(SDL_sem* sem)
{
    if (sem == NULL) {
        return;
    }
    if (sem->h != NULL) {
        vSemaphoreDelete(sem->h);
    }
    free(sem);
}

int SDL_SemWaitTimeout(SDL_sem* sem, Uint32 timeout)
{
    if (sem == NULL) {
        return SDL_InvalidParamError("sem");
    }
    SemaphoreHandle_t h = sem_handle(sem);
    if (h == NULL) {
        if (scheduler_running()) {
            return SDL_SetError("Could not make a semaphore");
        }
        // One task, no waiting: there is a count or there is not.
        if (sem->count == 0) {
            return SDL_MUTEX_TIMEDOUT;
        }
        sem->count--;
        return 0;
    }
    TickType_t ticks;
    if (timeout == SDL_MUTEX_MAXWAIT) {
        ticks = portMAX_DELAY;
    } else if (timeout == 0) {
        ticks = 0;
    } else {
        ticks = ms_to_ticks(timeout);
    }
    return xSemaphoreTake(h, ticks) == pdTRUE ? 0 : SDL_MUTEX_TIMEDOUT;
}

int SDL_SemWait(SDL_sem* sem)
{
    return SDL_SemWaitTimeout(sem, SDL_MUTEX_MAXWAIT);
}

int SDL_SemTryWait(SDL_sem* sem)
{
    return SDL_SemWaitTimeout(sem, 0);
}

int SDL_SemPost(SDL_sem* sem)
{
    if (sem == NULL) {
        return SDL_InvalidParamError("sem");
    }
    SemaphoreHandle_t h = sem_handle(sem);
    if (h == NULL) {
        if (scheduler_running()) {
            return SDL_SetError("Could not make a semaphore");
        }
        sem->count++;
        return 0;
    }
    xSemaphoreGive(h);
    return 0;
}

Uint32 SDL_SemValue(SDL_sem* sem)
{
    if (sem == NULL) {
        return 0;
    }
    return sem->h != NULL ? (Uint32)uxSemaphoreGetCount(sem->h) : sem->count;
}

// ---- Condition variables ----

// SDL's generic algorithm (SDL/src/thread/generic/SDL_syscond.c, zlib
// licence): a count of waiters and two semaphores. It works with any
// mutex, also a recursive one held once, which pthread_cond_wait() would
// not promise with FreeRTOS mutexes.
struct SDL_cond {
    SDL_mutex* lock;
    int        waiting;
    int        signals;
    SDL_sem*   wait_sem;
    SDL_sem*   wait_done;
};

void SDL_DestroyCond(SDL_cond* cond)
{
    if (cond == NULL) {
        return;
    }
    SDL_DestroySemaphore(cond->wait_sem);
    SDL_DestroySemaphore(cond->wait_done);
    SDL_DestroyMutex(cond->lock);
    free(cond);
}

SDL_cond* SDL_CreateCond(void)
{
    SDL_cond* cond = (SDL_cond*)calloc(1, sizeof(SDL_cond));
    if (cond == NULL) {
        SDL_OutOfMemory();
        return NULL;
    }
    cond->lock      = SDL_CreateMutex();
    cond->wait_sem  = SDL_CreateSemaphore(0);
    cond->wait_done = SDL_CreateSemaphore(0);
    if (cond->lock == NULL || cond->wait_sem == NULL || cond->wait_done == NULL) {
        SDL_DestroyCond(cond);
        return NULL;
    }
    return cond;
}

int SDL_CondSignal(SDL_cond* cond)
{
    if (cond == NULL) {
        return SDL_InvalidParamError("cond");
    }
    // Only when a waiter has not had its signal yet; then wait for it to
    // take it.
    SDL_LockMutex(cond->lock);
    if (cond->waiting > cond->signals) {
        ++cond->signals;
        SDL_SemPost(cond->wait_sem);
        SDL_UnlockMutex(cond->lock);
        SDL_SemWait(cond->wait_done);
    } else {
        SDL_UnlockMutex(cond->lock);
    }
    return 0;
}

int SDL_CondBroadcast(SDL_cond* cond)
{
    if (cond == NULL) {
        return SDL_InvalidParamError("cond");
    }
    SDL_LockMutex(cond->lock);
    if (cond->waiting > cond->signals) {
        const int n   = cond->waiting - cond->signals;
        cond->signals = cond->waiting;
        for (int i = 0; i < n; i++) {
            SDL_SemPost(cond->wait_sem);
        }
        SDL_UnlockMutex(cond->lock);
        for (int i = 0; i < n; i++) {
            SDL_SemWait(cond->wait_done);
        }
    } else {
        SDL_UnlockMutex(cond->lock);
    }
    return 0;
}

int SDL_CondWaitTimeout(SDL_cond* cond, SDL_mutex* mutex, Uint32 ms)
{
    if (cond == NULL) {
        return SDL_InvalidParamError("cond");
    }
    SDL_LockMutex(cond->lock);
    ++cond->waiting;
    SDL_UnlockMutex(cond->lock);

    SDL_UnlockMutex(mutex);
    const int result = SDL_SemWaitTimeout(cond->wait_sem, ms);

    // Tell the signaller this waiter is done. A waiter that timed out
    // while a signal was on its way takes that signal, so that the
    // signaller does not wait for ever.
    SDL_LockMutex(cond->lock);
    if (cond->signals > 0) {
        if (result > 0) {
            SDL_SemWait(cond->wait_sem);
        }
        SDL_SemPost(cond->wait_done);
        --cond->signals;
    }
    --cond->waiting;
    SDL_UnlockMutex(cond->lock);

    SDL_LockMutex(mutex);
    return result;
}

int SDL_CondWait(SDL_cond* cond, SDL_mutex* mutex)
{
    return SDL_CondWaitTimeout(cond, mutex, SDL_MUTEX_MAXWAIT);
}
