// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the port's files share with each other. port/uqm_tanmatsu.c starts the
// game; port/sdl2_*.c implement the part of SDL 2 that the game calls and that
// SDL's own compiled sources (surfaces, blitters, RWops, hints) do not cover;
// port/uqm_video.c is the game's graphics backend.

#pragma once

#include <SDL.h>

#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

// Core 0 runs the game and the sound decoder, core 1 the drawing. The panel
// task (8) and the sound output (10) of the port kit are on core 1 too.
#define UQM_GAME_PRIORITY    5
#define UQM_DECODER_PRIORITY 6
#define UQM_DRAW_PRIORITY    4

// ---- port/sdl2_core.c ----
/// The event pump calls this: the stall detector counts it as progress.
void uqm_core_progress(void);

// ---- port/sdl2_events.c ----
void uqm_events_start(void);
/// Stop taking the badge's input events, so that the error screen can.
void uqm_events_stop(void);
/// Queue SDL_QUIT for the game's next poll. From any task.
void uqm_events_push_quit(void);

// ---- port/sdl2_core.c ----
/// Around SDL's lists of blit maps. Recursive.
void uqm_blit_map_lock(void);
void uqm_blit_map_unlock(void);

// ---- port/uqm_pad.c ----
/// USB game controllers and keyboards. A keyboard's keys go to bsp_queue.
void uqm_pad_start(QueueHandle_t bsp_queue);
void uqm_pad_stop(void);
/// Read the pad and call `key` for each key that changed.
void uqm_pad_poll(void (*key)(SDL_Scancode sc, bool pressed));

// ---- port/sdl2_audio.c ----
void uqm_audio_stop(void);
/// Microseconds spent in the game's mixer so far.
uint32_t uqm_audio_mix_us(void);

// ---- port/uqm_video.c ----
typedef struct {
    uint32_t frames;      // pictures made
    uint32_t convert_us;  // time to make them
} uqm_video_stats_t;
/// The counts since the last call.
void uqm_video_take_stats(uqm_video_stats_t* out);
/// Make no more pictures (before the error screen or a restart).
void uqm_video_stop(void);

// ---- port/uqm_tanmatsu.c ----
/// The power button: ask the game to stop; a second press leaves at once.
void uqm_tanmatsu_leave(void);
/// The game's own task, for the heartbeat and the profiler.
void uqm_tanmatsu_game_task(TaskHandle_t task);
/// The calling thread is about to end. Does not return for the game's thread.
void uqm_tanmatsu_thread_ends(void);
