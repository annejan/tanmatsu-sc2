# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The Ur-Quan Masters as an ESP-IDF component. The game comes from the uqm/
# submodule, unchanged; port/ has what is different on the badge:
#  - port/uqm_video.c in the place of libs/graphics/sdl/sdl2_pure.c;
#  - port/sdl2_*.c, the SDL 2 calls that are not surfaces. SDL's own surfaces
#    and blitters come from the SDL/ submodule (2.32.10, unchanged), as in
#    tanmatsu-keen.

set(U ${CMAKE_CURRENT_LIST_DIR}/uqm/sc2/src)
set(SDL ${CMAKE_CURRENT_LIST_DIR}/SDL)
set(SDL_INC ${CMAKE_CURRENT_BINARY_DIR}/generated/sdl2)

if(NOT EXISTS ${U}/uqm.c OR NOT EXISTS ${SDL}/src/video/SDL_surface.c
        OR NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/tremor/vorbisfile.c OR NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/ogg/src/framing.c)
    message(FATAL_ERROR "UQM, SDL, Tremor or libogg is missing. Run: git submodule update --init")
endif()

file(GLOB_RECURSE uqm_srcs ${U}/*.c)
# Not in a badge build: other systems, OpenGL, OpenAL, net play, the CD
# player, the tools, and the SIMD scalers.
list(FILTER uqm_srcs EXCLUDE REGEX "/src/(abxadec|darwin|getopt|regex|res|symbian)/")
list(FILTER uqm_srcs EXCLUDE REGEX "/libs/(cdp|network|sound/openal|threads/pthread)/|/supermelee/netplay/")
list(FILTER uqm_srcs EXCLUDE REGEX "/graphics/sdl/(opengl|sdl1_common|pure|sdl2_pure|2xscalers_(mmx|sse|3dnow))\\.c$")
list(FILTER uqm_srcs EXCLUDE REGEX "/libs/log/msgbox_(win|macosx)|/libs/uio/(hashtable|memdebug)\\.c$")
list(FILTER uqm_srcs EXCLUDE REGEX "/libs/mikmod/drv_")
list(APPEND uqm_srcs ${U}/libs/mikmod/drv_nos.c)

# Tremor, the Vorbis decoder with integers only, and libogg: the 3DO music,
# the voices and the remixes.
set(TREMOR ${CMAKE_CURRENT_LIST_DIR}/tremor)
set(OGG ${CMAKE_CURRENT_LIST_DIR}/ogg)
set(vorbis_srcs ${OGG}/src/bitwise.c ${OGG}/src/framing.c)
# UQM was written for an older Tremor, where OggVorbis_File.os was a pointer.
set(OGGAUD ${CMAKE_CURRENT_BINARY_DIR}/uqm_patched/oggaud.c)
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${U}/libs/sound/decoders/oggaud.c)
    file(READ ${U}/libs/sound/decoders/oggaud.c oggaud)
    string(REPLACE "vf.os->pageno" "vf.os.pageno" oggaud_new "${oggaud}")
    if(oggaud_new STREQUAL oggaud)
        message(FATAL_ERROR "oggaud.c changed: look at the Tremor fix in components/uqm/CMakeLists.txt")
    endif()
    file(CONFIGURE OUTPUT ${OGGAUD} CONTENT "${oggaud_new}" @ONLY)
endif()
list(FILTER uqm_srcs EXCLUDE REGEX "/decoders/oggaud\\.c$")
list(APPEND uqm_srcs ${OGGAUD})
foreach(f block codebook floor0 floor1 info mapping0 mdct registry res012 sharedbook synthesis vorbisfile window)
    list(APPEND vorbis_srcs ${TREMOR}/${f}.c)
endforeach()

# SDL's headers with the badge's SDL_config.h: they include it by quotes, from
# their own folder, so the folder is copied.
file(MAKE_DIRECTORY ${SDL_INC})
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    file(GLOB sdl_headers ${SDL}/include/*.h)
    foreach(h ${sdl_headers})
        get_filename_component(name ${h} NAME)
        if(NOT name STREQUAL "SDL_config.h")
            configure_file(${h} ${SDL_INC}/${name} COPYONLY)
        endif()
    endforeach()
    configure_file(${CMAKE_CURRENT_LIST_DIR}/port/SDL_config_tanmatsu.h ${SDL_INC}/SDL_config.h COPYONLY)
endif()

set(sdl_srcs)
foreach(f SDL_error SDL_hints SDL_list SDL_log atomic/SDL_atomic atomic/SDL_spinlock cpuinfo/SDL_cpuinfo
        file/SDL_rwops stdlib/SDL_crc16 stdlib/SDL_crc32 stdlib/SDL_getenv stdlib/SDL_iconv stdlib/SDL_malloc
        stdlib/SDL_qsort stdlib/SDL_stdlib stdlib/SDL_string video/SDL_RLEaccel video/SDL_blit video/SDL_blit_0
        video/SDL_blit_1 video/SDL_blit_A video/SDL_blit_N video/SDL_blit_auto video/SDL_blit_copy
        video/SDL_blit_slow video/SDL_bmp video/SDL_fillrect video/SDL_pixels video/SDL_rect video/SDL_stretch
        video/SDL_surface)
    list(APPEND sdl_srcs ${SDL}/src/${f}.c)
endforeach()
# Each destination surface has a list of the blit maps that point at it, and
# SDL changes it without a lock. UQM draws from two threads: one thread freed
# the colour table that the other was using (a crash in Blit1to4Key).
set(SDL_PIXELS ${CMAKE_CURRENT_BINARY_DIR}/uqm_patched/SDL_pixels.c)
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -DIN=${SDL}/src/video/SDL_pixels.c -DOUT=${SDL_PIXELS}
            -P ${CMAKE_CURRENT_LIST_DIR}/patch_sdl_pixels.cmake
        COMMAND_ERROR_IS_FATAL ANY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SDL}/src/video/SDL_pixels.c
        ${CMAKE_CURRENT_LIST_DIR}/patch_sdl_pixels.cmake)
endif()
list(REMOVE_ITEM sdl_srcs ${SDL}/src/video/SDL_pixels.c)
list(APPEND sdl_srcs ${SDL_PIXELS})

set(port_srcs
    port/sdl2_audio.c
    port/sdl2_core.c
    port/sdl2_events.c
    port/uqm_pad.c
    port/uqm_sdcache.c
    port/uqm_tanmatsu.c
    port/uqm_video.c
)

idf_component_register(
    SRCS ${uqm_srcs} ${sdl_srcs} ${vorbis_srcs} ${port_srcs}
    INCLUDE_DIRS port
    PRIV_INCLUDE_DIRS ${SDL_INC}
    PRIV_REQUIRES badge-bsp esp_pm esp_timer pthread sdmmc
        tpk_audio tpk_badge_hid tpk_crashlog tpk_display tpk_profiler tpk_sdlog
    LDFRAGMENTS linker.lf
)

set(game_srcs ${uqm_srcs} port/uqm_video.c)
set_property(SOURCE ${game_srcs} APPEND PROPERTY COMPILE_OPTIONS -I${CMAKE_CURRENT_LIST_DIR}/port/config -I${U})
set_property(SOURCE ${game_srcs} APPEND PROPERTY COMPILE_DEFINITIONS
    GFXMODULE_SDL THREADLIB_SDL USE_INTERNAL_MIKMOD HAVE_ZIP ZLIB_CONST OVCODEC_TREMOR
)
# <tremor/ivorbisfile.h>, <ogg/ogg.h> and <ogg/config_types.h> (port/config).
set_property(SOURCE ${vorbis_srcs} ${OGGAUD} APPEND PROPERTY COMPILE_OPTIONS
    -I${U}/libs/sound/decoders -I${CMAKE_CURRENT_LIST_DIR} -I${OGG}/include -I${CMAKE_CURRENT_LIST_DIR}/port/config)
set_property(SOURCE ${vorbis_srcs} APPEND PROPERTY COMPILE_DEFINITIONS HAVE_ALLOCA_H)
# main() is started by port/uqm_tanmatsu.c. Upstream's uqm.c calls
# Alarm_init() without including its header.
set_property(SOURCE ${U}/uqm.c APPEND PROPERTY COMPILE_DEFINITIONS main=uqm_main)
set_property(SOURCE ${U}/uqm.c APPEND PROPERTY COMPILE_OPTIONS -include ${U}/libs/alarm.h)

# SDL's own sources: no dynamic API (SDL_Foo, not SDL_Foo_REAL).
set_property(SOURCE ${sdl_srcs} APPEND PROPERTY COMPILE_DEFINITIONS DYNAPI_NEEDS_DLOPEN)
set_property(SOURCE ${sdl_srcs} APPEND PROPERTY COMPILE_OPTIONS -I${SDL}/src -I${SDL}/src/video)
# Other people's code: no warnings.
set_property(SOURCE ${uqm_srcs} ${sdl_srcs} ${vorbis_srcs} APPEND PROPERTY COMPILE_OPTIONS -w)

if(UQM_RELEASE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE UQM_RELEASE=1)
endif()

# exit() goes back to the launcher; the SD card's sectors go through
# port/uqm_sdcache.c.
foreach(sym exit sdmmc_read_sectors sdmmc_write_sectors sdmmc_erase_sectors)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${sym}")
endforeach()
