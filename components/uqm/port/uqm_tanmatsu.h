// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Ur-Quan Masters on the Tanmatsu: the start, the way back to the
// launcher and the paths on the SD card.

#pragma once

#define UQM_SD_MOUNT "/sd"
// The player sees this folder as /uqm on the card.
#define UQM_FOLDER   "/uqm"
#define UQM_DIR      UQM_SD_MOUNT UQM_FOLDER
#define UQM_PACKAGES UQM_DIR "/packages"
#define UQM_ADDONS   UQM_DIR "/addons"
// Settings, saved games and Super Melee teams.
#define UQM_USER_DIR UQM_DIR "/user"

typedef void (*uqm_fatal_fn)(const char* message);

/// Start the game on its own tasks. `fatal` shows a message for an error that
/// comes later.
void uqm_tanmatsu_start(uqm_fatal_fn fatal);

/// Stop sound, picture and log, and go to the launcher.
void uqm_tanmatsu_quit(void) __attribute__((noreturn));
