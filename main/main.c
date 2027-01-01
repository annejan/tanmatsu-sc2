// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Ur-Quan Masters for the Tanmatsu: brings up the badge, reports a crash
// of the previous run, finds the game's content on the SD card and hands over
// to the game (components/uqm).
//
// The order is the port kit's (examples/minimal/main/main.c): the crash
// record first, then the SD log, the build stamp and the report. A run after
// a crash only reports it and goes back to the launcher. The screens are
// tanmatsu-shadowwarrior's (main/main.c, 11e5f4c): a message closes on a key
// press only.

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bsp/device.h"
#include "bsp/display.h"
#include "bsp/input.h"
#include "bsp/storage.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "pax_fonts.h"
#include "pax_gfx.h"
#include "pax_text.h"
#include "tpk_audio.h"
#include "tpk_crashlog.h"
#include "tpk_sdlog.h"
#include "uqm_sdcache.h"
#include "uqm_tanmatsu.h"

static const char TAG[] = "main";

// A picture as large as the panel, turned the way the panel is, with the
// title on it. Only before the game owns the display.
static bool screen_begin(pax_buf_t* fb, size_t* h_res, size_t* v_res) {
    bsp_display_color_format_t format = 0;
    bsp_display_endianness_t   endian = 0;
    if (bsp_display_get_parameters(h_res, v_res, &format, &endian) != ESP_OK) {
        return false;
    }
    pax_buf_init(fb, NULL, *h_res, *v_res, PAX_BUF_16_565RGB);
    pax_buf_reversed(fb, endian == BSP_DISPLAY_ENDIAN_BIG);
    switch (bsp_display_get_default_rotation()) {
        case BSP_DISPLAY_ROTATION_90:
            pax_buf_set_orientation(fb, PAX_O_ROT_CCW);
            break;
        case BSP_DISPLAY_ROTATION_180:
            pax_buf_set_orientation(fb, PAX_O_ROT_HALF);
            break;
        case BSP_DISPLAY_ROTATION_270:
            pax_buf_set_orientation(fb, PAX_O_ROT_CW);
            break;
        default:
            break;
    }
    pax_background(fb, 0xFF000000);
    pax_draw_text(fb, 0xFFE03020, pax_font_sky_mono, 24, 48, 40, "The Ur-Quan Masters");
    return true;
}

static void screen_end(pax_buf_t* fb, size_t h_res, size_t v_res, const char* footer) {
    pax_draw_text(fb, 0xFFA0A0A0, pax_font_sky_mono, 16, 48, pax_buf_get_height(fb) - 56, footer);
    bsp_display_blit(0, 0, h_res, v_res, pax_buf_get_pixels(fb));
    bsp_display_wait(UINT32_MAX);
    pax_buf_destroy(fb);
}

static void show_screen(const char* message, const char* footer) {
    pax_buf_t fb    = {0};
    size_t    h_res = 0, v_res = 0;
    if (screen_begin(&fb, &h_res, &v_res)) {
        pax_draw_text(&fb, 0xFFFFFFFF, pax_font_sky_mono, 16, 48, 80, message);
        screen_end(&fb, h_res, v_res, footer);
    }
}

// Shows a message until a key goes down, then returns to the launcher.
static void fatal_message(const char* message) {
    ESP_LOGE(TAG, "%s", message);
    tpk_sdlog_flush();
    show_screen(message, "Press any key to return to the launcher");
    QueueHandle_t queue = NULL;
    if (bsp_input_get_queue(&queue) == ESP_OK) {
        // A key that was down when the game stopped is released about now:
        // that is not an answer. A mouse sends no scancodes.
        vTaskDelay(pdMS_TO_TICKS(500));
        xQueueReset(queue);
        bsp_input_event_t event;
        while (xQueueReceive(queue, &event, portMAX_DELAY) == pdTRUE) {
            if (event.type == INPUT_EVENT_TYPE_SCANCODE &&
                (event.args_scancode.scancode & BSP_INPUT_SCANCODE_RELEASE_MODIFIER) == 0) {
                break;
            }
        }
    }
    tpk_sdlog_stop();
    bsp_device_restart_to_launcher();
}

// The BSP owns the SD card. A card that was busy in the launcher a moment ago
// can need a second try.
static esp_err_t mount_sd_card(void) {
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < 3; attempt++) {
        err = bsp_storage_mount(BSP_STORAGE_TYPE_SDCARD, UQM_SD_MOUNT);
        if (err == ESP_OK) {
            return ESP_OK;
        }
        ESP_LOGW(TAG, "SD mount attempt %d failed: %s", attempt + 1, esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    return err;
}

static bool exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

// The content is a package (a zip file named *.uqm) of more than 8 MB. Its
// name has the version in it, so any name will do.
static bool have_content(void) {
    DIR* dir = opendir(UQM_PACKAGES);
    if (dir == NULL) {
        return false;
    }
    bool           found = false;
    struct dirent* entry;
    while (!found && (entry = readdir(dir)) != NULL) {
        const char* dot = strrchr(entry->d_name, '.');
        if (dot != NULL && strcasecmp(dot, ".uqm") == 0) {
            char        path[300];
            struct stat st;
            snprintf(path, sizeof(path), UQM_PACKAGES "/%s", entry->d_name);
            found = stat(path, &st) == 0 && st.st_size > 8 * 1024 * 1024;
        }
    }
    closedir(dir);
    return found;
}

void app_main(void) {
    const bool crashed = tpk_crashlog_pending();

    esp_err_t res = nvs_flash_init();
    if (res == ESP_ERR_NVS_NO_FREE_PAGES || res == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    const bsp_configuration_t bsp_configuration = {
        .display =
            {
                .requested_color_format = BSP_DISPLAY_COLOR_FORMAT_16_565RGB,
                .num_fbs                = 2,  // the PPA draws into one while the other is on screen
            },
    };
    res = bsp_device_initialize(&bsp_configuration);
    if (res != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize the BSP: %s", esp_err_to_name(res));
        return;
    }

    sdcache_init();
    if (mount_sd_card() != ESP_OK) {
        if (crashed) {
            bsp_device_restart_to_launcher();
        }
        fatal_message("No SD card found.\n\nThe game's content goes in " UQM_FOLDER "/packages\non the SD card.");
        return;
    }

    mkdir(UQM_DIR, 0777);
    mkdir(UQM_PACKAGES, 0777);
    mkdir(UQM_ADDONS, 0777);
#ifndef UQM_RELEASE
    // No serial console on the Tanmatsu: the log goes to the card.
    tpk_sdlog_start(UQM_DIR "/log.txt", UQM_DIR "/log.old.txt");
#endif
    // The game's own messages go to stderr. In a release build too: they name
    // the reason when the game stops with an error.
    // The last run's stay in game.old.txt, for the start after a crash.
    remove(UQM_DIR "/game.old.txt");
    rename(UQM_DIR "/game.txt", UQM_DIR "/game.old.txt");
    FILE* game_log = fopen(UQM_DIR "/game.txt", "w");
    if (game_log != NULL) {
        setvbuf(game_log, NULL, _IOLBF, 512);
        stderr = game_log;
        stdout = game_log;
    }

    // The build stamp changes at every link: it names the build of this log.
    const esp_app_desc_t* app = esp_app_get_description();
    char                  elf[17];
    esp_app_get_elf_sha256(elf, sizeof(elf));
    ESP_LOGI(TAG, "The Ur-Quan Masters for Tanmatsu %s, ELF %s", app->version, elf);

    tpk_crashlog_report();
    tpk_sdlog_flush();
    if (crashed) {
        // This run only reports the crash of the previous one.
        tpk_sdlog_stop();
        bsp_device_restart_to_launcher();
        return;
    }

    if (!have_content()) {
        fatal_message("The game's content was not found.\n\n"
                      "Download uqm-0.8.0-content.uqm from\n"
                      "sc2.sourceforge.net and copy it to the\n"
                      "folder " UQM_FOLDER "/packages on the SD card.");
        return;
    }
    // UQM knows its content folder by this file. The package lacks it.
    if (!exists(UQM_DIR "/version")) {
        FILE* f = fopen(UQM_DIR "/version", "w");
        if (f != NULL) {
            fputs("0.8.0\n", f);
            fclose(f);
        }
    }

    show_screen("Loading...", "Power button: leave the game");
    tpk_sdlog_flush();
    // The volume that the player set in the launcher: the game saves none of
    // its own. Here and not in the game's task, because it reads the flash
    // chip, which a task with its stack in PSRAM must not do.
    tpk_audio_set_volume(tpk_audio_launcher_volume());
    uqm_tanmatsu_start(fatal_message);
}
