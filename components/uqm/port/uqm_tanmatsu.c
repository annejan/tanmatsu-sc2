// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Starts UQM on its own task and gives it a way out: exit() and the power
// button go back to the launcher. After tanmatsu-dethrace's port/dr_tanmatsu.c.

#include "uqm_tanmatsu.h"

#include <pwd.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "bsp/device.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "tpk_crashlog.h"
#include "tpk_display.h"
#include "tpk_profiler.h"
#include "tpk_sdlog.h"
#include "uqm_port.h"
#include "uqm_sdcache.h"

static const char TAG[] = "uqm";

#define DRAW_STACK_SIZE  (128 * 1024)
// How long the game gets to stop after the power button.
#define LEAVE_TIMEOUT_MS 5000

// UQM's main(), renamed by components/uqm/CMakeLists.txt.
extern int uqm_main(int argc, char* argv[]);

static uqm_fatal_fn show_error;
static TaskHandle_t draw_handle, game_handle;
static atomic_bool  exiting;

__attribute__((noreturn)) void __wrap_exit(int status);

void uqm_tanmatsu_game_task(TaskHandle_t task)
{
    game_handle = task;
#ifndef UQM_RELEASE
    tpk_profiler_start(task, 0);
#endif
}

// The profiler and the heartbeat read the game task's control block until the
// app leaves, so that task must not go away: it crashed the profiler when the
// power button stopped the game.
void uqm_tanmatsu_thread_ends(void)
{
    while (xTaskGetCurrentTaskHandle() == game_handle) {
        vTaskDelay(portMAX_DELAY);
    }
}

// UQM's main thread: it starts the game's own thread, then handles the events
// and draws what the game queues.
static void draw_task(void* arg)
{
    (void)arg;
    static char* argv[] = {"uqm", "--contentdir=" UQM_DIR, "--configdir=" UQM_USER_DIR, NULL};
    const int    result = uqm_main(3, argv);
    ESP_LOGI(TAG, "The game returned %d", result);
    __wrap_exit(result);
}

// A failed allocation is logged at once, at most 5 lines a second.
static void alloc_failed(size_t size, uint32_t caps, const char* function)
{
    static int64_t window_us;
    static int     lines;
    const int64_t  now = esp_timer_get_time();
    if (now - window_us > 1000000) {
        window_us = now;
        lines     = 0;
    }
    if (++lines > 5) {
        return;
    }
    ESP_LOGW(TAG, "Allocation of %u bytes (caps 0x%x) failed in %s; internal %u free, PSRAM %u free", (unsigned)size,
             (unsigned)caps, function ? function : "?", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

#ifndef UQM_RELEASE
// Free sizes only: walking the heap makes the panel blink.
static void heartbeat_task(void* arg)
{
    (void)arg;
    uint32_t last_shown = 0, last_mix = 0;
    int64_t  last_us = esp_timer_get_time();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(4000));
        const int64_t       now  = esp_timer_get_time();
        const float         secs = (float)(now - last_us) / 1e6f;
        tpk_display_stats_t shown;
        uqm_video_stats_t   made;
        tpk_display_get_stats(&shown);
        uqm_video_take_stats(&made);
        const uint32_t mix = uqm_audio_mix_us();
        ESP_LOGI(TAG,
                 "alive: %.1f pictures/s made, %.1f shown, %.1f ms each to make; mixing %.1f ms a second; "
                 "internal %u free, PSRAM %u free, stack left: game %u, draw %u",
                 made.frames / secs, (shown.presented - last_shown) / secs,
                 made.frames ? made.convert_us / 1000.0f / made.frames : 0.0f, (mix - last_mix) / 1000.0f / secs,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                 game_handle ? (unsigned)uxTaskGetStackHighWaterMark(game_handle) : 0u,
                 draw_handle ? (unsigned)uxTaskGetStackHighWaterMark(draw_handle) : 0u);
        last_shown = shown.presented;
        last_mix   = mix;
        last_us    = now;
        fflush(stderr);
        fsync(fileno(stderr));
        tpk_sdlog_sync();
    }
}
#endif

void uqm_tanmatsu_start(uqm_fatal_fn fatal)
{
    show_error = fatal;
#if CONFIG_PM_ENABLE
    // The sdkconfig turns on frequency scaling. The game wants full speed.
    static esp_pm_lock_handle_t pm_lock;
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "uqm", &pm_lock) == ESP_OK) {
        esp_pm_lock_acquire(pm_lock);
    }
#endif
    heap_caps_register_failed_alloc_callback(alloc_failed);
    // Every malloc() of the game goes to PSRAM: the index of the content
    // package alone is tens of thousands of small blocks.
    heap_caps_malloc_extmem_enable(0);

    if (xTaskCreatePinnedToCoreWithCaps(draw_task, "uqm-draw", DRAW_STACK_SIZE, NULL, UQM_DRAW_PRIORITY, &draw_handle,
                                        1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        fatal("Not enough memory to start the game.");
        return;
    }
#ifndef UQM_RELEASE
    xTaskCreatePinnedToCore(heartbeat_task, "uqm-heartbeat", 4096, NULL, 2, NULL, 0);
#endif
}

void uqm_tanmatsu_quit(void)
{
    // The game that stops and the power button can both get here.
    static atomic_flag quitting = ATOMIC_FLAG_INIT;
    if (atomic_flag_test_and_set(&quitting)) {
        for (;;) {
            vTaskDelay(portMAX_DELAY);
        }
    }
    tpk_crashlog_pause(true);
    ESP_LOGI(TAG, "Quitting to the launcher");
#ifndef UQM_RELEASE
    tpk_profiler_stop(UQM_DIR "/profile.bin");
#endif
    sdcache_report();
    fflush(stderr);
    fsync(fileno(stderr));
    uqm_audio_stop();
    uqm_video_stop();
    if (!tpk_display_present_wait_ms(500)) {
        ESP_LOGW(TAG, "The last picture did not finish in 500 ms");
    }
    uqm_pad_stop();
    tpk_sdlog_flush();
    tpk_sdlog_stop();
    bsp_device_restart_to_launcher();
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

// The power button: the game stops by itself (SDL_QUIT). One that loads or
// hangs does not: this task waits, then goes. A second press wakes it at once.
static TaskHandle_t leave_handle;

static void leave_task(void* arg)
{
    (void)arg;
    const bool again = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(LEAVE_TIMEOUT_MS)) != 0;
    if (again || !atomic_load(&exiting)) {
        uqm_tanmatsu_quit();
    }
    vTaskDelete(NULL);
}

void uqm_tanmatsu_leave(void)
{
    if (leave_handle != NULL) {
        xTaskNotifyGive(leave_handle);
        return;
    }
    ESP_LOGI(TAG, "Power button: asking the game to stop");
    uqm_events_push_quit();
    if (xTaskCreatePinnedToCore(leave_task, "uqm-leave", 8192, NULL, 7, &leave_handle, 1) != pdPASS) {
        leave_handle = NULL;
    }
}

// No users on the badge. UQM asks only to expand a "~" in a path.
uid_t getuid(void)
{
    return 0;
}

struct passwd* getpwuid(uid_t uid)
{
    (void)uid;
    return NULL;
}

// The game calls exit() after a fatal error. Linked with -Wl,--wrap=exit.
void __wrap_exit(int status)
{
    ESP_LOGI(TAG, "exit(%d)", status);
    if (atomic_exchange(&exiting, true)) {
        uqm_tanmatsu_quit();
    }
    if (status != 0 && show_error != NULL) {
        tpk_crashlog_pause(true);
        uqm_audio_stop();
        uqm_video_stop();
        fflush(stderr);
        tpk_sdlog_flush();
        tpk_display_present_wait_ms(500);
        uqm_events_stop();
        show_error("The game stopped. See game.txt and log.txt\nin " UQM_FOLDER " on the SD card.");
    }
    uqm_tanmatsu_quit();
}
