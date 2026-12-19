// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// What upstream's build.sh writes from config_unix.h.in, for the badge.
#ifndef CONFIG_UNIX_H_
#define CONFIG_UNIX_H_

// The port gives both folders on the command line (port/uqm_tanmatsu.c).
#define CONTENTDIR "/sd/uqm"
#define USERDIR    "/sd/uqm/user/"
#define CONFIGDIR  USERDIR
#define MELEEDIR   "${UQM_CONFIG_DIR}/teams/"
#define SAVEDIR    "${UQM_CONFIG_DIR}/save/"

#define HAVE_SETENV 1 // as SDL_config.h has it
#define HAVE_READDIR_R
#define HAVE_STRCASECMP_UQM
#define HAVE_GETOPT_LONG
#define HAVE_ISWGRAPH
#define HAVE_WCHAR_T
#define HAVE_WINT_T
#define HAVE__BOOL

#endif
