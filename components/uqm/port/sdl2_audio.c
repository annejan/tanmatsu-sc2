// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SDL 2's audio device for UQM's mixer (libs/sound/mixer/sdl/audiodrv_sdl.c):
// one device, opened once, whose callback fills the port kit's audio task.

#include <SDL.h>

#include <stdbool.h>

#include "esp_timer.h"
#include "tpk_audio.h"
#include "uqm_port.h"

static SDL_AudioCallback  callback;
static void*              userdata;
static bool               started;
static volatile bool      paused = true;
static volatile uint32_t  mix_us;

static void fill(int16_t* samples, int frames)
{
    if (paused || callback == NULL) {
        memset(samples, 0, (size_t)frames * 4);
        return;
    }
    const int64_t start = esp_timer_get_time();
    callback(userdata, (Uint8*)samples, frames * 4);
    mix_us += (uint32_t)(esp_timer_get_time() - start);
}

uint32_t uqm_audio_mix_us(void)
{
    return mix_us;
}

SDL_AudioDeviceID SDL_OpenAudioDevice(const char* device, int iscapture, const SDL_AudioSpec* desired,
                                      SDL_AudioSpec* obtained, int allowed_changes)
{
    (void)device;
    (void)allowed_changes;
    if (iscapture || desired == NULL || desired->format != AUDIO_S16SYS) {
        SDL_SetError("Only 16-bit output");
        return 0;
    }
    callback = desired->callback;
    userdata = desired->userdata;
    if (obtained != NULL) {
        *obtained          = *desired;
        obtained->freq     = TPK_AUDIO_SAMPLE_RATE;
        obtained->channels = 2;
        obtained->samples  = CONFIG_TPK_AUDIO_BLOCK_FRAMES;
        obtained->size     = CONFIG_TPK_AUDIO_BLOCK_FRAMES * 4;
    }
    return 1;
}

void SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pause_on)
{
    (void)dev;
    paused = pause_on != 0;
    if (!paused && !started) {
        started = tpk_audio_start(fill) == ESP_OK;
    }
}

void uqm_audio_stop(void)
{
    paused = true;
    if (started) {
        started = false;
        tpk_audio_stop();
    }
}

void SDL_CloseAudioDevice(SDL_AudioDeviceID dev)
{
    (void)dev;
    uqm_audio_stop();
}

void SDL_CloseAudio(void)
{
    uqm_audio_stop();
}

const char* SDL_GetCurrentAudioDriver(void)
{
    return "tanmatsu";
}
