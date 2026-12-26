# The Ur-Quan Masters on the Tanmatsu: notes

## The human's answers

- 2026-12-19: "The Ur-Quan Masters (Star Control II) would be a fun port".
- 2026-12-19: "let's go": vanilla UQM and all proposed defaults confirmed.

## Decisions (confirmed 2026-12-19)

- Engine: vanilla UQM, https://git.code.sf.net/p/sc2/uqm at 3ec5f47
  (version 0.8.0 plus later fixes), as an unchanged submodule.
- Platform: SDL 2 path. Model: tanmatsu-keen (SDL 2 submodule for surfaces
  and blitters, `port/sdl2_*.c` for the rest) with tanmatsu-port-kit.
- Build defines: `GFXMODULE_SDL THREADLIB_SDL USE_INTERNAL_MIKMOD HAVE_ZIP
  HAVE_OGG ZLIB_CONST`. Integer Vorbis decoder (Tremor, `OVCODEC_TREMOR`).
- Left out: netplay, OpenGL, OpenAL, MMX/SSE/3DNow scalers, `libs/cdp`,
  `abxadec`, `msgbox_win.c`.
- Data: `uqm-0.8.0-content.uqm` (11.5 MB zip, 10,559 files) on the SD card.

## Feasibility, measured on the PC (2026-12-19). Nothing ran on the badge yet

- Engine objects with riscv32-esp-elf GCC 15.2.0: text 843,359 bytes at -Os,
  1,039,813 at -O2; data 26,047; bss 1,107,612. Without SDL, libpng, zlib,
  Vorbis and ESP-IDF.
- Biggest bss: `dcqueue.c` 589,876 (16384 draw commands; upstream has a
  512-entry variant), `plangen.c` 202,500, `scalers.c` 149,512.
- Peak heap on x86-64 with SDL's software renderer: 7.3 MB at the menu,
  10.6 MB in a new game (Sol system, star map). This includes desktop X11
  and SDL overhead. Not measured: Super Melee, conversations, planet landings.
- The game draws 320x240 in 32-bit colour. Battle runs at 24 frames a second
  by design (`BATTLE_FRAME_RATE`).
- Desktop OpenGL adds about 30 MB to the heap: measure with
  `SDL_RENDER_DRIVER=software SDL_FRAMEBUFFER_ACCELERATION=0`.

## Known traps

- `uqm.c` calls `Alarm_init()` without its header: build it with
  `-include libs/alarm.h`.
- The content needs a file `version` next to `packages/`; the release zip does
  not have it.
- The zip's central directory (10,559 entries) is read at every start: expect
  this to be the slow part of the start from the SD card.

## Badge protocol

- Ask the human before the first use. Claim with `sd_folders` `/sd/uqm` (and
  `/sd/apps/com.annejan.uqm` for an install on the card).
- Card layout: `/uqm/packages/uqm-0.8.0-content.uqm`, `/uqm/addons/`,
  `/uqm/user/` (settings, saves). Logs: `/uqm/log.txt` (port), `/uqm/game.txt`
  (the engine's own messages).

## Builds

- Build 1 (2026-12-19), Debug 1,678,608 bytes, release
  1,544,944. No Vorbis decoder: MOD music only. On the PC, port/uqm_video.c
  with the real content shows the title, the menu and the fades correctly.
  First run on the badge (2026-12-19, ELF 1f10fb476, installed on the card):
  it plays, the music is clean (the human), no battle fought yet; the player left through the game's own Quit and the
  badge went back to the launcher. 137 s, no crash. The game's tasks start
  4.5 s after the boot (the 10,559-entry index is no problem). 1.5 to 32
  pictures/s (the game only draws changes), 5 to 12.5 ms to make one, mixer
  under 4% of a core, at least 21.9 MB PSRAM and 306 KB internal RAM free.
  Tasks: game and sound decoder on core 0; drawing, panel and mixer on core 1.

- Build 2 (2026-12-19), not on the badge yet. Tremor (main, 820fb32) and
  libogg: 3DO music, voices, remixes. On the PC, Tremor decodes starbase.ogg
  to within 1 of ffmpeg's samples. USB game controllers as keys
  (port/uqm_pad.c). Debug 1,863,296 bytes, release 1,697,056. README, REUSE,
  CI. To test: a Super Melee battle, the 3DO music (core 0 load), a pad.
  The voice pack (115 MB) is not on this PC; its name on SourceForge is
  uqm-0.8.0-voice.uqm.

  Played (2026-12-19, ELF 89bf10251, 388 s of log): Super Melee smooth with
  clean sound, 3DO music, starbase voices, save and load all good (the
  human). Gamepad not tested. Battles hold 24 pictures/s, 5.4 ms each; mixer
  at most 5.1% of a core; at least 19.2 MB PSRAM and 262 KB internal free.
  Crash at the power button, debug build only: the profiler sampled the game
  task after that task had ended ('Load access fault', tpk_profiler.c:57).
- Build 3: the game's task parks at its end instead of going away.
  Played (2026-12-19, ELF 0f6b7824f): crashed while loading a saved game,
  'Load access fault' in SDL's Blit1to4Key, game task: the colour table of
  the blit map was NULL. SDL 2 keeps, per destination surface, a list of the
  blit maps that point at it, and changes it without a lock. UQM's game and
  drawing threads both blit; its image locks do not cover that list.
- Build 4: a recursive lock around the list (patch_sdl_pixels.cmake). On the
  PC (docs/sdl-blitmap-race/race.c), 10 s runs: SDL as it is crashed 3 of 3;
  patched, 3 of 3 survived about 10 million blits.
  Played (2026-12-19, ELF 524c78f65, 315 s): loading a game several times, a
  planet landing, hyperspace, an encounter with voices and a fight all good
  and smooth (the human). No crash; the power button leaves cleanly. Mixer at
  most 5.7% of a core; at least 19.9 MB PSRAM and 245 KB internal free.

- Release build of eb235e2 (1,697,360 bytes), played on 2026-12-19:
  everything smooth, with a Stadia controller (the human).

- v0.1.0 (5796757), the file from GitHub Actions (sha256 6b0989c7...): checked
  on the badge, perfect (the human).
  In the app repository: Nicolai-Electronics/app-repository#331, merged.

- 0.1.1 (26 December 2026; on the badge only a start check, to the main menu and then the credits,
  68 s without a restart; the controller not tried by hand): the pad check asked for the
  kit's device_connected, which any unplugged USB device clears, so a pad died
  when the mouse beside it was unplugged (found in Tyrian, tanmatsu-tyrian
  2220cfb). Only gamepad_seen counts now. Run on a PC: raw reports of a Stadia
  pad, a mouse and media keys through the kit's badge_hid and port/uqm_pad.c; before the
  change the pad was dead after each unplugging, now it lives.

## Lessons for the skill

- tpk_profiler reads the target's control block until tpk_profiler_stop(). A
  game whose task returns before the app stops crashes it: park the task.
  Source: uqm_tanmatsu.c uqm_tanmatsu_thread_ends(). Badge: yes. Belongs: diagnostics.md.

- Tremor and `int32_t`: with this compiler `int32_t` is `long`, so
  `ogg_int32_t` must be `int` in config_types.h. Source:
  port/config/ogg/config_types.h. Badge: no (compile error). Belongs:
  scaffold/toolchain.md.

- A badgelink upload of 11.5 MB timed out at 63% with the default chunk
  time-out of 0.5 s; `--chunk-timeout 5 --xfer-timeout 30` finished it in under
  6 minutes. Source: first install, 2026-12-19. Badge: yes. Belongs:
  storage-memory.md.
- Keen's SDL 2 split (SDL's own surfaces and blitters, the rest in port files)
  carried over to a second engine and played on its first boot. Source:
  components/uqm/CMakeLists.txt. Badge: yes. Belongs: scaffold.md.
- SDL 2.32.10 blits from two threads race, also between different surfaces
  (SDL_InvalidateMap and the list_blitmap of the destination): a NULL colour
  table in Blit1to4Key. A port whose engine blits from two threads needs the
  lock of components/uqm/patch_sdl_pixels.cmake. Badge: yes. Belongs: symptoms/3-crash-at-load.md.
