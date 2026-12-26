// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A USB game controller as keys. UQM's own joystick code could take one, but
// by default only for the menus and the second player. These keys work in
// the menus and in flight (content: menu.key, uqm.key, template "Arrows"):
//
//   pad                     in flight        in menus
//   left stick, d-pad       steer, thrust    move
//   A, right trigger        fire (Enter)     select
//   B, left trigger         special (Right Shift)  cancel
//   X                                        cancel (Space)
//   LB, RB                                   zoom (PageUp, PageDown)
//   Start                   pause (F1)
//   Back                    escape (Esc)     cancel
//
// tpk_badge_hid names the buttons by their place, as on an Xbox pad.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "badge_hid_host.h"
#include "bsp/power.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "uqm_port.h"

static const char TAG[] = "uqm-pad";

// A stick counts as pushed past 48 of its 128 steps from the middle, a
// trigger past 100 of 255.
#define STICK_LOW  80
#define STICK_HIGH 176
#define TRIGGER    100
#define SAMPLE_US  8000

static bool started;

void uqm_pad_start(QueueHandle_t bsp_queue)
{
    if (started) {
        return;
    }
    if (bsp_power_set_usb_host_boost_enabled(true) == ESP_OK) {
        started = badge_hid_init(bsp_queue) == ESP_OK;
        if (!started) {
            ESP_LOGW(TAG, "No USB input");
            bsp_power_set_usb_host_boost_enabled(false);
        }
    }
}

void uqm_pad_stop(void)
{
    // The port power only goes off after a clean stop: a device that
    // disappears under the driver crashes it.
    if (started && badge_hid_deinit() == ESP_OK) {
        bsp_power_set_usb_host_boost_enabled(false);
    }
    started = false;
}

void uqm_pad_poll(void (*key)(SDL_Scancode sc, bool pressed))
{
    static int64_t  last_us;
    static uint32_t held;
    const int64_t   now = esp_timer_get_time();
    if (!started || now - last_us < SAMPLE_US) {
        return;
    }
    last_us = now;
    badge_hid_state_t st;
    badge_hid_get_state(&st);
    const gamepad_report_t* g = &st.gamepad;
    // Not st.device_connected: that goes when any USB device goes, also the
    // mouse next to a pad that stays. gamepad_seen is the pad's own.
    const bool connected = st.gamepad_seen;
    if (connected && !g->valid) {
        return;  // another report of the same device: nothing new
    }
    const struct {
        SDL_Scancode sc;
        bool         down;
    } keys[] = {
        {SDL_SCANCODE_UP, g->dpad_up || g->ly < STICK_LOW},
        {SDL_SCANCODE_DOWN, g->dpad_down || g->ly > STICK_HIGH},
        {SDL_SCANCODE_LEFT, g->dpad_left || g->lx < STICK_LOW},
        {SDL_SCANCODE_RIGHT, g->dpad_right || g->lx > STICK_HIGH},
        {SDL_SCANCODE_RETURN, g->buttons.a || g->buttons.r2 || g->rt > TRIGGER},
        {SDL_SCANCODE_RSHIFT, g->buttons.b || g->buttons.l2 || g->lt > TRIGGER},
        {SDL_SCANCODE_SPACE, g->buttons.x},
        {SDL_SCANCODE_PAGEUP, g->buttons.l1},
        {SDL_SCANCODE_PAGEDOWN, g->buttons.r1},
        {SDL_SCANCODE_F1, g->buttons.start},
        {SDL_SCANCODE_ESCAPE, g->buttons.select},
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        // A pad that is pulled out lets go of everything. Only a change
        // makes a key: the keyboard keeps its own keys meanwhile.
        const bool down = connected && keys[i].down;
        if (down != ((held >> i & 1) != 0)) {
            held ^= 1u << i;
            key(keys[i].sc, down);
        }
    }
}
