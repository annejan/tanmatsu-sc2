// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SDL 2 events for The Ur-Quan Masters, made from the badge's keyboard. After
// tanmatsu-fallout's port/sdl2_events.c, with the stop-by-flag input task
// of tanmatsu-xcom's port/sdl12_events.c.
//
// The controls are UQM's own (content: menu.key, uqm.key): the arrows steer,
// Enter fires, Right Shift is the special weapon, Space or Esc cancels.
//   any space key   Space
//   Fn + F1..F6     F7..F12 (Fn + F4 is F10: quit)
//   Fn + Up, Down   PageUp, PageDown (zoom on the star map)
//   Fn + Left, Right Home, End
//   Fn + Backspace  Delete
// The volume keys change the speaker volume; the power button leaves.
// There is no mouse: the game does not use one. A USB game controller sends
// keys (port/uqm_pad.c).

#include <SDL.h>

#include <stdbool.h>
#include <string.h>

#include "tpk_audio.h"
#include "bsp/input.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "uqm_port.h"

static char const TAG[] = "sdl-events";

// For port/uqm_tanmatsu.cpp: send the game an SDL_QUIT. Any task may call
// it; the event goes out at the game's next look for events.
void uqm_events_push_quit(void);

// ---- Key codes ----

typedef struct {
    uint16_t pc;
    uint16_t sc;
} scancode_map_t;

// PC set 1 (BSP) to SDL scancode: the keys the Tanmatsu keyboard has
// (badge-bsp targets/tanmatsu/badge_bsp_input.c). The arrows, F1..F6,
// Backspace, Space and Fn are handled apart.
static const scancode_map_t scancode_map[] = {
    {BSP_INPUT_SCANCODE_ESC, SDL_SCANCODE_ESCAPE},
    {BSP_INPUT_SCANCODE_1, SDL_SCANCODE_1},
    {BSP_INPUT_SCANCODE_2, SDL_SCANCODE_2},
    {BSP_INPUT_SCANCODE_3, SDL_SCANCODE_3},
    {BSP_INPUT_SCANCODE_4, SDL_SCANCODE_4},
    {BSP_INPUT_SCANCODE_5, SDL_SCANCODE_5},
    {BSP_INPUT_SCANCODE_6, SDL_SCANCODE_6},
    {BSP_INPUT_SCANCODE_7, SDL_SCANCODE_7},
    {BSP_INPUT_SCANCODE_8, SDL_SCANCODE_8},
    {BSP_INPUT_SCANCODE_9, SDL_SCANCODE_9},
    {BSP_INPUT_SCANCODE_0, SDL_SCANCODE_0},
    {BSP_INPUT_SCANCODE_MINUS, SDL_SCANCODE_MINUS},
    {BSP_INPUT_SCANCODE_EQUAL, SDL_SCANCODE_EQUALS},
    {BSP_INPUT_SCANCODE_TAB, SDL_SCANCODE_TAB},
    {BSP_INPUT_SCANCODE_Q, SDL_SCANCODE_Q},
    {BSP_INPUT_SCANCODE_W, SDL_SCANCODE_W},
    {BSP_INPUT_SCANCODE_E, SDL_SCANCODE_E},
    {BSP_INPUT_SCANCODE_R, SDL_SCANCODE_R},
    {BSP_INPUT_SCANCODE_T, SDL_SCANCODE_T},
    {BSP_INPUT_SCANCODE_Y, SDL_SCANCODE_Y},
    {BSP_INPUT_SCANCODE_U, SDL_SCANCODE_U},
    {BSP_INPUT_SCANCODE_I, SDL_SCANCODE_I},
    {BSP_INPUT_SCANCODE_O, SDL_SCANCODE_O},
    {BSP_INPUT_SCANCODE_P, SDL_SCANCODE_P},
    {BSP_INPUT_SCANCODE_LEFTBRACE, SDL_SCANCODE_LEFTBRACKET},
    {BSP_INPUT_SCANCODE_RIGHTBRACE, SDL_SCANCODE_RIGHTBRACKET},
    {BSP_INPUT_SCANCODE_ENTER, SDL_SCANCODE_RETURN},
    {BSP_INPUT_SCANCODE_LEFTCTRL, SDL_SCANCODE_LCTRL},
    {BSP_INPUT_SCANCODE_A, SDL_SCANCODE_A},
    {BSP_INPUT_SCANCODE_S, SDL_SCANCODE_S},
    {BSP_INPUT_SCANCODE_D, SDL_SCANCODE_D},
    {BSP_INPUT_SCANCODE_F, SDL_SCANCODE_F},
    {BSP_INPUT_SCANCODE_G, SDL_SCANCODE_G},
    {BSP_INPUT_SCANCODE_H, SDL_SCANCODE_H},
    {BSP_INPUT_SCANCODE_J, SDL_SCANCODE_J},
    {BSP_INPUT_SCANCODE_K, SDL_SCANCODE_K},
    {BSP_INPUT_SCANCODE_L, SDL_SCANCODE_L},
    {BSP_INPUT_SCANCODE_SEMICOLON, SDL_SCANCODE_SEMICOLON},
    {BSP_INPUT_SCANCODE_APOSTROPHE, SDL_SCANCODE_APOSTROPHE},
    {BSP_INPUT_SCANCODE_GRAVE, SDL_SCANCODE_GRAVE},
    {BSP_INPUT_SCANCODE_LEFTSHIFT, SDL_SCANCODE_LSHIFT},
    {BSP_INPUT_SCANCODE_BACKSLASH, SDL_SCANCODE_BACKSLASH},
    {BSP_INPUT_SCANCODE_Z, SDL_SCANCODE_Z},
    {BSP_INPUT_SCANCODE_X, SDL_SCANCODE_X},
    {BSP_INPUT_SCANCODE_C, SDL_SCANCODE_C},
    {BSP_INPUT_SCANCODE_V, SDL_SCANCODE_V},
    {BSP_INPUT_SCANCODE_B, SDL_SCANCODE_B},
    {BSP_INPUT_SCANCODE_N, SDL_SCANCODE_N},
    {BSP_INPUT_SCANCODE_M, SDL_SCANCODE_M},
    {BSP_INPUT_SCANCODE_COMMA, SDL_SCANCODE_COMMA},
    {BSP_INPUT_SCANCODE_DOT, SDL_SCANCODE_PERIOD},
    {BSP_INPUT_SCANCODE_SLASH, SDL_SCANCODE_SLASH},
    {BSP_INPUT_SCANCODE_RIGHTSHIFT, SDL_SCANCODE_RSHIFT},
    {BSP_INPUT_SCANCODE_LEFTALT, SDL_SCANCODE_LALT},
    {BSP_INPUT_SCANCODE_ESCAPED_RALT, SDL_SCANCODE_RALT},
    {BSP_INPUT_SCANCODE_ESCAPED_LEFTMETA, SDL_SCANCODE_LGUI},
    {BSP_INPUT_SCANCODE_SPACE, SDL_SCANCODE_SPACE},
};

static SDL_Scancode to_scancode(uint32_t pc)
{
    for (size_t i = 0; i < sizeof(scancode_map) / sizeof(scancode_map[0]); i++) {
        if (scancode_map[i].pc == pc) {
            return (SDL_Scancode)scancode_map[i].sc;
        }
    }
    return SDL_SCANCODE_UNKNOWN;
}

// The keycode of a scancode on a US layout, as SDL's default keymap has
// it: the unshifted character for keys that have one, else the scancode
// with SDLK_SCANCODE_MASK. After tanmatsu-shockolate's sdl_input.c.
static SDL_Keycode to_keycode(SDL_Scancode sc)
{
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) {
        return 'a' + (sc - SDL_SCANCODE_A);
    }
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) {
        return '1' + (sc - SDL_SCANCODE_1);
    }
    switch (sc) {
        case SDL_SCANCODE_0: return '0';
        case SDL_SCANCODE_RETURN: return SDLK_RETURN;
        case SDL_SCANCODE_ESCAPE: return SDLK_ESCAPE;
        case SDL_SCANCODE_BACKSPACE: return SDLK_BACKSPACE;
        case SDL_SCANCODE_TAB: return SDLK_TAB;
        case SDL_SCANCODE_SPACE: return SDLK_SPACE;
        case SDL_SCANCODE_MINUS: return '-';
        case SDL_SCANCODE_EQUALS: return '=';
        case SDL_SCANCODE_LEFTBRACKET: return '[';
        case SDL_SCANCODE_RIGHTBRACKET: return ']';
        case SDL_SCANCODE_BACKSLASH: return '\\';
        case SDL_SCANCODE_SEMICOLON: return ';';
        case SDL_SCANCODE_APOSTROPHE: return '\'';
        case SDL_SCANCODE_GRAVE: return '`';
        case SDL_SCANCODE_COMMA: return ',';
        case SDL_SCANCODE_PERIOD: return '.';
        case SDL_SCANCODE_SLASH: return '/';
        case SDL_SCANCODE_DELETE: return SDLK_DELETE;
        default: return SDL_SCANCODE_TO_KEYCODE(sc);
    }
}

// SDL's names (SDL/src/events/SDL_keyboard.c) for the keys the badge can
// send. The controls menu shows them.
static const char* scancode_name(SDL_Scancode sc)
{
    static const char* const f_names[12] = {"F1", "F2", "F3", "F4", "F5", "F6",
                                            "F7", "F8", "F9", "F10", "F11", "F12"};
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) {
        return f_names[sc - SDL_SCANCODE_F1];
    }
    switch (sc) {
        case SDL_SCANCODE_RETURN: return "Return";
        case SDL_SCANCODE_ESCAPE: return "Escape";
        case SDL_SCANCODE_BACKSPACE: return "Backspace";
        case SDL_SCANCODE_TAB: return "Tab";
        case SDL_SCANCODE_SPACE: return "Space";
        case SDL_SCANCODE_CAPSLOCK: return "CapsLock";
        case SDL_SCANCODE_INSERT: return "Insert";
        case SDL_SCANCODE_HOME: return "Home";
        case SDL_SCANCODE_PAGEUP: return "PageUp";
        case SDL_SCANCODE_DELETE: return "Delete";
        case SDL_SCANCODE_END: return "End";
        case SDL_SCANCODE_PAGEDOWN: return "PageDown";
        case SDL_SCANCODE_RIGHT: return "Right";
        case SDL_SCANCODE_LEFT: return "Left";
        case SDL_SCANCODE_DOWN: return "Down";
        case SDL_SCANCODE_UP: return "Up";
        case SDL_SCANCODE_LCTRL: return "Left Ctrl";
        case SDL_SCANCODE_LSHIFT: return "Left Shift";
        case SDL_SCANCODE_LALT: return "Left Alt";
        case SDL_SCANCODE_LGUI: return "Left GUI";
        case SDL_SCANCODE_RCTRL: return "Right Ctrl";
        case SDL_SCANCODE_RSHIFT: return "Right Shift";
        case SDL_SCANCODE_RALT: return "Right Alt";
        case SDL_SCANCODE_RGUI: return "Right GUI";
        default: return "";
    }
}

// As SDL 2: a key with a character is named by the character, letters in
// upper case.
const char* SDL_GetKeyName(SDL_Keycode key)
{
    static char name[8];
    if (key & SDLK_SCANCODE_MASK) {
        return scancode_name((SDL_Scancode)(key & ~SDLK_SCANCODE_MASK));
    }
    switch (key) {
        case SDLK_RETURN: return scancode_name(SDL_SCANCODE_RETURN);
        case SDLK_ESCAPE: return scancode_name(SDL_SCANCODE_ESCAPE);
        case SDLK_BACKSPACE: return scancode_name(SDL_SCANCODE_BACKSPACE);
        case SDLK_TAB: return scancode_name(SDL_SCANCODE_TAB);
        case SDLK_SPACE: return scancode_name(SDL_SCANCODE_SPACE);
        case SDLK_DELETE: return scancode_name(SDL_SCANCODE_DELETE);
        default: break;
    }
    if (key >= 'a' && key <= 'z') {
        key -= 32;
    }
    // UTF-8, up to the Latin-1 keys the game knows (CInput.cpp).
    const Uint32 ch = (Uint32)key;
    if (ch < 0x80) {
        name[0] = (char)ch;
        name[1] = '\0';
    } else if (ch < 0x800) {
        name[0] = (char)(0xC0 | (ch >> 6));
        name[1] = (char)(0x80 | (ch & 0x3F));
        name[2] = '\0';
    } else {
        name[0] = '\0';
    }
    return name;
}

// ---- The game's event queue ----

// The game takes events on its own task; SDL_PushEvent() and the quit
// request may come from another.
static portMUX_TYPE queue_lock = portMUX_INITIALIZER_UNLOCKED;

// The game empties it every frame. 64 events: 3.5 KB of internal RAM.
#define QUEUE_SIZE 64
static SDL_Event queue[QUEUE_SIZE];
static int       queue_head, queue_count;

static bool push(const SDL_Event* ev)
{
    bool pushed = false;
    taskENTER_CRITICAL(&queue_lock);
    if (queue_count < QUEUE_SIZE) {
        queue[(queue_head + queue_count) % QUEUE_SIZE] = *ev;
        queue_count++;
        pushed = true;
    }
    taskEXIT_CRITICAL(&queue_lock);
    return pushed;
}

static bool pop(SDL_Event* ev)
{
    bool popped = false;
    taskENTER_CRITICAL(&queue_lock);
    if (queue_count > 0) {
        *ev = queue[queue_head];
        queue_head = (queue_head + 1) % QUEUE_SIZE;
        queue_count--;
        popped = true;
    }
    taskEXIT_CRITICAL(&queue_lock);
    return popped;
}

static int room(void)
{
    taskENTER_CRITICAL(&queue_lock);
    const int n = QUEUE_SIZE - queue_count;
    taskEXIT_CRITICAL(&queue_lock);
    return n;
}

int SDL_PushEvent(SDL_Event* event)
{
    if (event == NULL) {
        return SDL_InvalidParamError("event");
    }
    if (event->common.timestamp == 0) {
        event->common.timestamp = SDL_GetTicks();
    }
    return push(event) ? 1 : SDL_SetError("Event queue is full");
}

static volatile bool quit_pending;

void uqm_events_push_quit(void)
{
    quit_pending = true;
}

// ---- Keyboard state ----

static Uint8      key_state[SDL_NUM_SCANCODES];
static SDL_Keymod mod_state;

static SDL_Keymod mod_of(SDL_Scancode sc)
{
    switch (sc) {
        case SDL_SCANCODE_LSHIFT: return KMOD_LSHIFT;
        case SDL_SCANCODE_RSHIFT: return KMOD_RSHIFT;
        case SDL_SCANCODE_LCTRL: return KMOD_LCTRL;
        case SDL_SCANCODE_RCTRL: return KMOD_RCTRL;
        case SDL_SCANCODE_LALT: return KMOD_LALT;
        case SDL_SCANCODE_RALT: return KMOD_RALT;
        case SDL_SCANCODE_LGUI: return KMOD_LGUI;
        default: return KMOD_NONE;
    }
}

// A key event as real SDL 2 makes it: the modifier state already has the
// modifier's own change (SDL_keyboard.c). No key repeat: the game repeats
// by itself, and keeps every event it gets.
static void push_key(SDL_Scancode sc, bool pressed)
{
    if (sc == SDL_SCANCODE_UNKNOWN) {
        return;
    }
    if ((key_state[sc] != 0) == pressed) {
        return;  // no second down without an up
    }
    // The state changes only when the event gets into the queue: a key up
    // that is lost must not block the real one later (the guard above).
    const SDL_Keymod mod      = mod_of(sc);
    const SDL_Keymod old_mods = mod_state;
    if (mod != KMOD_NONE) {
        mod_state = (SDL_Keymod)(pressed ? (mod_state | mod) : (mod_state & ~mod));
    }
    SDL_Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type                = pressed ? SDL_KEYDOWN : SDL_KEYUP;
    ev.key.timestamp       = SDL_GetTicks();
    ev.key.windowID        = 1;
    ev.key.state           = pressed ? SDL_PRESSED : SDL_RELEASED;
    ev.key.keysym.scancode = sc;
    ev.key.keysym.sym      = to_keycode(sc);
    ev.key.keysym.mod      = (Uint16)mod_state;
    if (push(&ev)) {
        key_state[sc] = pressed ? 1 : 0;
    } else {
        mod_state = old_mods;
    }
}

const Uint8* SDL_GetKeyboardState(int* numkeys)
{
    if (numkeys != NULL) {
        *numkeys = SDL_NUM_SCANCODES;
    }
    return key_state;
}

SDL_Keymod SDL_GetModState(void)
{
    return mod_state;
}

// ---- No mouse ----

Uint32 SDL_GetMouseState(int* x, int* y)
{
    if (x != NULL) *x = 0;
    if (y != NULL) *y = 0;
    return 0;
}

Uint32 SDL_GetRelativeMouseState(int* x, int* y)
{
    return SDL_GetMouseState(x, y);
}

int SDL_SetRelativeMouseMode(SDL_bool enabled)
{
    (void)enabled;
    return 0;
}

// ---- No joysticks ----

int SDL_NumJoysticks(void)
{
    return 0;
}

SDL_Joystick* SDL_JoystickOpen(int device_index)
{
    (void)device_index;
    SDL_SetError("No joysticks");
    return NULL;
}

void SDL_JoystickClose(SDL_Joystick* joystick)
{
    (void)joystick;
}

int SDL_JoystickEventState(int state)
{
    return state == SDL_QUERY ? SDL_IGNORE : state;
}

SDL_Joystick* SDL_JoystickFromInstanceID(SDL_JoystickID instance_id)
{
    (void)instance_id;
    return NULL;
}

SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int device_index)
{
    (void)device_index;
    return -1;
}

SDL_JoystickGUID SDL_JoystickGetGUID(SDL_Joystick* joystick)
{
    (void)joystick;
    SDL_JoystickGUID guid;
    memset(&guid, 0, sizeof(guid));
    return guid;
}

void SDL_JoystickGetGUIDString(SDL_JoystickGUID guid, char* pszGUID, int cbGUID)
{
    static const char hex[] = "0123456789abcdef";
    if (pszGUID == NULL || cbGUID <= 0) {
        return;
    }
    int n = 0;
    for (size_t i = 0; i < sizeof(guid.data) && n + 2 < cbGUID; i++) {
        pszGUID[n++] = hex[guid.data[i] >> 4];
        pszGUID[n++] = hex[guid.data[i] & 15];
    }
    pszGUID[n] = '\0';
}

SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick* joystick)
{
    (void)joystick;
    return -1;
}

const char* SDL_JoystickNameForIndex(int device_index)
{
    (void)device_index;
    return NULL;
}

int SDL_JoystickNumAxes(SDL_Joystick* joystick)
{
    (void)joystick;
    return -1;
}

int SDL_JoystickNumBalls(SDL_Joystick* joystick)
{
    (void)joystick;
    return -1;
}

int SDL_JoystickNumButtons(SDL_Joystick* joystick)
{
    (void)joystick;
    return -1;
}

int SDL_JoystickNumHats(SDL_Joystick* joystick)
{
    (void)joystick;
    return -1;
}

Sint16 SDL_JoystickGetAxis(SDL_Joystick* joystick, int axis)
{
    (void)joystick;
    (void)axis;
    return 0;
}

Uint8 SDL_JoystickGetButton(SDL_Joystick* joystick, int button)
{
    (void)joystick;
    (void)button;
    return 0;
}

Uint8 SDL_JoystickGetHat(SDL_Joystick* joystick, int hat)
{
    (void)joystick;
    (void)hat;
    return SDL_HAT_CENTERED;
}

SDL_bool SDL_IsGameController(int joystick_index)
{
    (void)joystick_index;
    return SDL_FALSE;
}

// ---- Badge input ----

static bool fn_held;

// Keys that are another key with Fn held. `sent` is what the key sent when
// it went down, so that it releases the same key whatever Fn does.
static struct {
    uint32_t     pc;
    SDL_Scancode plain;
    SDL_Scancode with_fn;
    SDL_Scancode sent;
} fn_keys[] = {
    {BSP_INPUT_SCANCODE_F1, SDL_SCANCODE_F1, SDL_SCANCODE_F7, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_F2, SDL_SCANCODE_F2, SDL_SCANCODE_F8, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_F3, SDL_SCANCODE_F3, SDL_SCANCODE_F9, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_F4, SDL_SCANCODE_F4, SDL_SCANCODE_F10, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_F5, SDL_SCANCODE_F5, SDL_SCANCODE_F11, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_F6, SDL_SCANCODE_F6, SDL_SCANCODE_F12, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_UP, SDL_SCANCODE_UP, SDL_SCANCODE_PAGEUP, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_DOWN, SDL_SCANCODE_DOWN, SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_LEFT, SDL_SCANCODE_LEFT, SDL_SCANCODE_HOME, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_RIGHT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_END, SDL_SCANCODE_UNKNOWN},
    {BSP_INPUT_SCANCODE_BACKSPACE, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_DELETE, SDL_SCANCODE_UNKNOWN},
};

static void handle_scancode(uint32_t code)
{
    const bool release = (code & BSP_INPUT_SCANCODE_RELEASE_MODIFIER) != 0;
    const bool pressed = !release;
    code &= ~(uint32_t)BSP_INPUT_SCANCODE_RELEASE_MODIFIER;
    switch (code) {
        case BSP_INPUT_SCANCODE_FN: fn_held = pressed; return;
        default: break;
    }
    for (size_t i = 0; i < sizeof(fn_keys) / sizeof(fn_keys[0]); i++) {
        if (fn_keys[i].pc == code) {
            if (pressed) {
                fn_keys[i].sent = fn_held ? fn_keys[i].with_fn : fn_keys[i].plain;
            }
            push_key(fn_keys[i].sent, pressed);
            return;
        }
    }
    push_key(to_scancode(code), pressed);
}

// Typed characters, for the names of saved games and ships. The badge sends
// them apart from the scancodes, with Shift and the symbols applied.
static bool text_input;

void SDL_StartTextInput(void)
{
    text_input = true;
}

void SDL_StopTextInput(void)
{
    text_input = false;
}

static void handle_text(const bsp_input_event_args_keyboard_t* key)
{
    if (!text_input || (unsigned char)key->ascii < 0x20 || (unsigned char)key->ascii == 0x7F) {
        return;  // control characters arrive as keys
    }
    SDL_Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type           = SDL_TEXTINPUT;
    ev.text.timestamp = SDL_GetTicks();
    ev.text.windowID  = 1;
    ev.text.text[0]   = key->ascii;
    push(&ev);
}

static void handle_navigation(const bsp_input_event_args_navigation_t* nav)
{
    if (!nav->state) {
        return;
    }
    switch (nav->key) {
        case BSP_INPUT_NAVIGATION_KEY_VOLUME_UP: tpk_audio_set_volume(tpk_audio_get_volume() + 5); break;
        case BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN: tpk_audio_set_volume(tpk_audio_get_volume() - 5); break;
        default: break;
    }
}

// Lift every key that is down: after events were lost, an up may be among
// them, and the key would stay down for the game.
static void release_all(void)
{
    for (int sc = 0; sc < SDL_NUM_SCANCODES; sc++) {
        if (key_state[sc]) {
            push_key((SDL_Scancode)sc, false);
        }
    }
    fn_held = false;
}

// ---- The input task ----

// The BSP's input queue has 32 places, and what does not fit is lost. A
// task takes the events from it at once, and keeps the ones the game wants
// in a queue with more room.
static QueueHandle_t bsp_queue, game_queue;
static TaskHandle_t  drain_handle;
static volatile bool drain_lost;  // the game's queue was full: an event is gone
static bool          events_started;

// uqm_events_stop() asks the task to end; the task says it has. The task
// ends by itself: deleted from outside, it could be in uqm_tanmatsu_quit()
// (a second press of the power button) and hold the log's or the card's
// lock, and the badge would hang instead of restarting.
static volatile bool drain_stop, drain_stopped;

// How long the task waits for an event before it looks at drain_stop again.
#define DRAIN_POLL_MS 50

static void drain_task(void* arg)
{
    (void)arg;
    bsp_input_event_t event;
    while (!drain_stop) {
        if (xQueueReceive(bsp_queue, &event, pdMS_TO_TICKS(DRAIN_POLL_MS)) != pdTRUE) {
            continue;
        }
        if (drain_stop) {
            // The event is for whoever reads the BSP's queue now (the error
            // screen waits for a key).
            xQueueSendToFront(bsp_queue, &event, 0);
            break;
        }
        bool wanted = false;
        switch (event.type) {
            case INPUT_EVENT_TYPE_SCANCODE:
            case INPUT_EVENT_TYPE_KEYBOARD: wanted = true; break;
            case INPUT_EVENT_TYPE_ACTION:
                // Here, not in the game's task: a game that no longer
                // looks for events can still be left.
                if (event.args_action.type == BSP_INPUT_ACTION_TYPE_POWER_BUTTON && event.args_action.state) {
                    uqm_tanmatsu_leave();
                }
                break;
            case INPUT_EVENT_TYPE_NAVIGATION:
                // Everything else also arrives as a scancode.
                wanted = event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_UP ||
                         event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN;
                break;
            default: break;
        }
        if (wanted && xQueueSend(game_queue, &event, 0) != pdTRUE) {
            drain_lost = true;
        }
    }
    drain_stopped = true;
    vTaskDelete(NULL);
}

void uqm_events_start(void)
{
    if (drain_handle != NULL) {
        return;
    }
    events_started = true;
    if (bsp_queue == NULL && (bsp_input_get_queue(&bsp_queue) != ESP_OK || bsp_queue == NULL)) {
        bsp_queue = NULL;
        ESP_LOGE(TAG, "No input queue from the BSP");
        return;
    }
    uqm_pad_start(bsp_queue);
    if (game_queue == NULL) {
        game_queue = xQueueCreate(256, sizeof(bsp_input_event_t));
        if (game_queue == NULL) {
            game_queue = bsp_queue;  // no memory: read the BSP's queue
            return;
        }
    }
    if (game_queue == bsp_queue) {
        return;
    }
    drain_stop    = false;
    drain_stopped = false;
    // Above the USB host's tasks, below the picture and the sound. 8 KB, in
    // internal RAM: a second press of the power button runs
    // uqm_tanmatsu_quit() on this task (logging, I2C, FAT on the card).
    if (xTaskCreatePinnedToCore(drain_task, "uqm-input", 8192, NULL, 6, &drain_handle, 1) != pdPASS) {
        drain_handle = NULL;
        vQueueDelete(game_queue);
        game_queue = bsp_queue;
    }
}

void uqm_events_stop(void)
{
    if (game_queue == bsp_queue) {
        game_queue = NULL;  // the game reads the BSP's queue itself: stop that
    }
    if (drain_handle == NULL) {
        return;
    }
    drain_stop = true;
    // A task in uqm_tanmatsu_quit() does not stop, and need not: it
    // restarts the badge. Do not wait for it for ever.
    for (int waited = 0; !drain_stopped && waited < 4 * DRAIN_POLL_MS; waited += 10) {
        vTaskDelay(pdMS_TO_TICKS(10) > 0 ? pdMS_TO_TICKS(10) : 1);
    }
    drain_handle = NULL;
}

void SDL_PumpEvents(void)
{
    // The game looks for events in every loop, also in a menu that waits
    // for a key: it is not stuck while it does.
    uqm_core_progress();
    if (!events_started) {
        uqm_events_start();
    }
    if (quit_pending && room() > 0) {
        SDL_Event quit;
        memset(&quit, 0, sizeof(quit));
        quit.type           = SDL_QUIT;
        quit.quit.timestamp = SDL_GetTicks();
        quit_pending        = false;
        push(&quit);
    }
    QueueHandle_t     input = game_queue;
    bsp_input_event_t event;
    // Room for the keys release_all() may add.
    while (input != NULL && room() > 4 && xQueueReceive(input, &event, 0) == pdTRUE) {
        switch (event.type) {
            case INPUT_EVENT_TYPE_SCANCODE: handle_scancode(event.args_scancode.scancode); break;
            case INPUT_EVENT_TYPE_KEYBOARD: handle_text(&event.args_keyboard); break;
            case INPUT_EVENT_TYPE_NAVIGATION: handle_navigation(&event.args_navigation); break;
            case INPUT_EVENT_TYPE_ACTION:
                // Only without the input task: it takes the power button.
                if (event.args_action.type == BSP_INPUT_ACTION_TYPE_POWER_BUTTON && event.args_action.state) {
                    uqm_tanmatsu_leave();
                }
                break;
            default: break;
        }
    }
    if (room() > 16) {
        uqm_pad_poll(push_key);
    }
    if (drain_lost && (input == NULL || uxQueueMessagesWaiting(input) == 0)) {
        drain_lost = false;
        release_all();
    }
}

int SDL_PollEvent(SDL_Event* event)
{
    SDL_PumpEvents();
    if (event == NULL) {
        return room() < QUEUE_SIZE ? 1 : 0;  // only asks: leaves the event
    }
    return pop(event) ? 1 : 0;
}
