# The Ur-Quan Masters for Tanmatsu

[The Ur-Quan Masters](https://sc2.sourceforge.net) (the open-source release
of Star Control II, Toys for Bob, 1992) for the
[Tanmatsu](https://tanmatsu.cloud) badge (ESP32-P4).

Status, version 0.1.0, played on a Tanmatsu (0.1.1 and 0.1.2 only repair
the game controller and set the volume at the start: `CHANGELOG.md`): the menus, Super
Melee, the starbase, planet landings, hyperspace, encounters, saving and
loading, the 3DO music, the voices and a USB game controller (Stadia) work.
Battles run at the game's own 24 pictures a second. Not tested yet: long
play. Network play is not built in.

## Game data

This repository and the app do not include the game's content. Get
`uqm-0.8.0-content.uqm` (11.5 MB) from
[the project's downloads](https://sourceforge.net/projects/sc2/files/UQM/0.8/)
and put it on the SD card. Do not unpack it.

```
uqm/
  packages/
    uqm-0.8.0-content.uqm     needed
  addons/
    uqm-0.8.0-3domusic.uqm    optional: the music of the 3DO version
    uqm-0.8.0-voice.uqm       optional: the voices of the 3DO version
  user/                       settings and saved games: the game makes it
```

The game uses the 3DO music and the voices when the files are there. Setup in
the main menu can switch them off ("3DO Remixes" and "Speech").
If the content is missing, the app says where to put it.

## Controls

The game has no mouse control.

| Key | In flight | In menus |
|---|---|---|
| Arrows | turn, thrust | move |
| Enter | fire | choose |
| Right Shift | special weapon | back |
| Esc | escape from a battle | back |
| Space | | back |
| Fn + up, down | | zoom the star map, page up and down |
| Fn + left, right | | Home, End |
| Fn + Backspace | | Delete |
| F1 | pause | pause |
| Fn + F4 | leave the game (F10) | leave the game |
| Volume keys | speaker volume; the game starts at the launcher's | speaker volume |
| Power button | back to the launcher | back to the launcher |

Save your game before you press the power button. You can change the keys in
the game: Setup, Edit Controls.

A USB game controller sends the same keys (its buttons named by their place,
as on an Xbox pad):

| Controller | In flight | In menus |
|---|---|---|
| Left stick, d-pad | turn, thrust | move |
| A, right trigger | fire | choose |
| B, left trigger | special weapon | back |
| X | | back |
| LB, RB | | zoom the star map |
| Start | pause | pause |
| Back | escape from a battle | back |

With a hub, a mouse or a keyboard can be plugged in and out beside it.

## Building

```
git clone --recursive https://github.com/annejan/tanmatsu-sc2
cd tanmatsu-sc2
echo /path/to/esp-idf > .IDF_PATH   # ESP-IDF v6.0.2
make build                          # debug build: build/tanmatsu/application.bin
make badgelink                      # get the badgelink tool, once
make install                        # the app to AppFS over badgelink
make run                            # start it
```

The debug build writes `/uqm/log.txt` and the game's own messages in
`/uqm/game.txt` on the SD card. `make build RELEASE=1` makes the release
build (`build/tanmatsu-release`), without these.

## How it works

- The engine, SDL 2, Tremor and libogg are unchanged git submodules.
  `components/uqm/CMakeLists.txt` changes what it must at configure time.
- Of SDL 2 only the surfaces and blitters are built. `components/uqm/port`
  has the rest: threads, events, sound and the picture, which the ESP32-P4's
  pixel accelerator scales from 320x240 to 640x480.
- `NOTES.md` has the decisions, the builds and what was measured.

## Licence

GPL-3.0-or-later for the app as a whole. The parts keep their own licences:
see `LICENSE` and `REUSE.toml`. The game's content is under CC BY-NC-SA 2.5
and is not part of this repository.

This project is not affiliated with Toys for Bob or the UQM team.
