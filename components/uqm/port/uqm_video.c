// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// UQM's graphics backend for the Tanmatsu, in the place of upstream's
// libs/graphics/sdl/sdl2_pure.c (same functions, no SDL window or renderer).
//
// The game draws 320x240 pictures of 32 bits a pixel. A swap puts up to four
// things on top of each other: the main screen, the old screen during a
// transition, a fade to black or white, and a system box that does not fade.
// The calls only note what is asked; the postprocess call then makes one pass
// over the picture, a line at a time, straight to RGB565, and offers it to
// the panel (tpk_display: the PPA scales it 2x to 640x480).

#include "libs/graphics/sdl/pure.h"
#include "libs/graphics/bbox.h"
#include "libs/log.h"
#include "libs/graphics/sdl/scalers.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_timer.h"
#include "tpk_display.h"
#include "uqm_port.h"

#define W 320
#define H 240

// As upstream's little-endian masks: 0xRRGGBBAA.
#define R_MASK 0xff000000u
#define G_MASK 0x00ff0000u
#define B_MASK 0x0000ff00u
#define A_MASK 0x000000ffu

// A fade asks for a new picture as fast as the loop runs: not more than the
// panel can show.
#define FADE_FRAME_US 16000

#define PICTURES 3
static uint16_t*         pictures[PICTURES];
static int               last_picture = -1;
static volatile bool     stopped;
static volatile uint32_t stat_frames, stat_convert_us;

// What this swap asks for.
static struct {
    bool     fading;
    unsigned old_alpha;  // 0..256: how much of the transition screen
    SDL_Rect old_rect;
    unsigned fade_alpha;  // 0..256: how much of the fade colour
    uint32_t fade_color;  // 0x00RRGGBB
    bool     box;
    SDL_Rect box_rect;
} layers;

static void clip(SDL_Rect* r)
{
    const SDL_Rect screen = {0, 0, W, H};
    SDL_Rect       out;
    if (!SDL_IntersectRect(r, &screen, &out)) {
        out = (SDL_Rect){0, 0, 0, 0};
    }
    *r = out;
}

static void preprocess(int force_full_redraw, int transition_amount, int fade_amount)
{
    (void)transition_amount;
    (void)fade_amount;
    memset(&layers, 0, sizeof(layers));
    layers.fading = force_full_redraw == TFB_REDRAW_FADING;
}

static unsigned alpha256(Uint8 a)
{
    return a + (a >> 7);  // 255 is all of it
}

static void screen_layer(SCREEN screen, Uint8 a, SDL_Rect* rect)
{
    if (screen == TFB_SCREEN_TRANSITION) {
        layers.old_alpha = alpha256(a);
        layers.old_rect  = rect != NULL ? *rect : (SDL_Rect){0, 0, W, H};
        clip(&layers.old_rect);
    } else if (rect != NULL) {
        layers.box      = true;
        layers.box_rect = *rect;
        clip(&layers.box_rect);
    }
    // The main screen without a rectangle is always the bottom layer.
}

static void color_layer(Uint8 r, Uint8 g, Uint8 b, Uint8 a, SDL_Rect* rect)
{
    (void)rect;  // the game always fades the whole screen
    layers.fade_alpha = alpha256(a);
    layers.fade_color = (uint32_t)r << 16 | (uint32_t)g << 8 | b;
}

static void upload_transition_screen(void)
{
    // The layers read the surfaces themselves: nothing to copy.
}

static inline uint16_t to_565(uint32_t p)  // 0xRRGGBBxx
{
    return (uint16_t)((p >> 16 & 0xF800) | (p >> 13 & 0x07E0) | (p >> 11 & 0x001F));
}

// a/256 of `top` over `under`, both 0x00RRGGBB.
static inline uint32_t mix(uint32_t under, uint32_t top, unsigned a)
{
    const unsigned b  = 256 - a;
    const uint32_t rb = ((top & 0xFF00FF) * a + (under & 0xFF00FF) * b) >> 8 & 0xFF00FF;
    const uint32_t g  = ((top & 0x00FF00) * a + (under & 0x00FF00) * b) >> 8 & 0x00FF00;
    return rb | g;
}

static const uint32_t* line_of(const SDL_Surface* s, int y)
{
    return (const uint32_t*)((const uint8_t*)s->pixels + (size_t)y * s->pitch);
}

static void compose(uint16_t* out)
{
    const bool plain = layers.old_alpha == 0 && layers.fade_alpha == 0;
    for (int y = 0; y < H; y++, out += W) {
        const uint32_t* in = line_of(SDL_Screens[TFB_SCREEN_MAIN], y);
        if (plain) {
            for (int x = 0; x < W; x++) {
                out[x] = to_565(in[x]);
            }
            continue;
        }
        static uint32_t line[W];  // 0x00RRGGBB, internal RAM
        for (int x = 0; x < W; x++) {
            line[x] = in[x] >> 8;
        }
        const SDL_Rect* r = &layers.old_rect;
        if (layers.old_alpha != 0 && y >= r->y && y < r->y + r->h) {
            const uint32_t* old = line_of(SDL_Screens[TFB_SCREEN_TRANSITION], y);
            for (int x = r->x; x < r->x + r->w; x++) {
                line[x] = mix(line[x], old[x] >> 8, layers.old_alpha);
            }
        }
        if (layers.fade_alpha != 0) {
            for (int x = 0; x < W; x++) {
                line[x] = mix(line[x], layers.fade_color, layers.fade_alpha);
            }
        }
        r = &layers.box_rect;
        if (layers.box && y >= r->y && y < r->y + r->h) {
            for (int x = r->x; x < r->x + r->w; x++) {
                line[x] = in[x] >> 8;
            }
        }
        for (int x = 0; x < W; x++) {
            out[x] = to_565(line[x] << 8);
        }
    }
}

static void postprocess(void)
{
    if (stopped) {
        return;
    }
    static int64_t last_us;
    if (layers.fading) {
        const int64_t early = last_us + FADE_FRAME_US - esp_timer_get_time();
        if (early > 1000) {
            SDL_Delay((Uint32)(early / 1000));
        }
    }
    // Of three pictures one is on its way to the panel and one waits: there
    // is one to draw in, but for the moment when they change places.
    int next = -1;
    while (next < 0) {
        for (int i = 1; i <= PICTURES; i++) {
            const int n = (last_picture + i) % PICTURES;
            if (n != last_picture && !tpk_display_picture_busy(pictures[n])) {
                next = n;
                break;
            }
        }
        if (next < 0) {
            SDL_Delay(1);
        }
    }
    const int64_t start = esp_timer_get_time();
    compose(pictures[next]);
    last_us = esp_timer_get_time();
    stat_convert_us += (uint32_t)(last_us - start);
    stat_frames++;
    last_picture = next;
    if (!stopped) {
        tpk_display_present_async(pictures[next]);
    }
}

static TFB_GRAPHICS_BACKEND backend = {
    preprocess, postprocess, upload_transition_screen, screen_layer, color_layer,
};

int TFB_Pure_ConfigureVideo(int driver, int flags, int width, int height, int togglefullscreen)
{
    (void)togglefullscreen;
    (void)flags;
    GraphicsDriver = driver;
    if (SDL_Screens[0] == NULL) {
        for (int i = 0; i < TFB_GFX_NUMSCREENS; i++) {
            SDL_Screens[i] = SDL_CreateRGBSurface(0, W, H, 32, R_MASK, G_MASK, B_MASK, 0);
            if (SDL_Screens[i] == NULL) {
                return -1;
            }
        }
        SDL_Screen       = SDL_Screens[0];
        TransitionScreen = SDL_Screens[2];
        format_conv_surf = SDL_CreateRGBSurface(0, 0, 0, 32, R_MASK, G_MASK, B_MASK, A_MASK);
        if (format_conv_surf == NULL || tpk_display_init(W, H) != ESP_OK) {
            return -1;
        }
        for (int i = 0; i < PICTURES; i++) {
            pictures[i] = tpk_display_alloc_buffer(W, H);
            if (pictures[i] == NULL) {
                return -1;
            }
        }
    }
    graphics_backend   = &backend;
    ScreenWidthActual  = width;
    ScreenHeightActual = height;
    return 0;
}

int TFB_Pure_InitGraphics(int driver, int flags, const char* renderer, int width, int height)
{
    (void)renderer;
    ScreenWidth  = W;
    ScreenHeight = H;
    if (TFB_Pure_ConfigureVideo(driver, flags, width, height, 0) != 0) {
        log_add(log_Fatal, "Could not initialize video: %s", SDL_GetError());
        exit(EXIT_FAILURE);
    }
    return 0;
}

void TFB_Pure_UninitGraphics(void)
{
    uqm_video_stop();
}

int SDL_ShowCursor(int toggle)
{
    (void)toggle;
    return 0;
}

void uqm_video_stop(void)
{
    stopped = true;
}

void uqm_video_take_stats(uqm_video_stats_t* out)
{
    static uint32_t frames, us;
    const uint32_t  f = stat_frames, u = stat_convert_us;
    out->frames       = f - frames;
    out->convert_us   = u - us;
    frames            = f;
    us                = u;
}
