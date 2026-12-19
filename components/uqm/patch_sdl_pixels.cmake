# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Puts a lock around SDL's lists of blit maps (see CMakeLists.txt).
#   cmake -DIN=SDL_pixels.c -DOUT=patched.c -P patch_sdl_pixels.cmake
# port/sdl2_core.c has the lock. It is recursive: SDL_InvalidateAllBlitMap()
# calls SDL_InvalidateMap().

file(READ ${IN} text)

function(replace_once from to)
    string(FIND "${text}" "${from}" first)
    string(FIND "${text}" "${from}" last REVERSE)
    if(first EQUAL -1 OR NOT first EQUAL last)
        message(FATAL_ERROR "${IN} changed: look at patch_sdl_pixels.cmake. Not found once: ${from}")
    endif()
    string(REPLACE "${from}" "${to}" text "${text}")
    set(text "${text}" PARENT_SCOPE)
endfunction()

replace_once("void SDL_InvalidateAllBlitMap(SDL_Surface *surface)
{
    SDL_ListNode *l = surface->list_blitmap;
" "extern void uqm_blit_map_lock(void);
extern void uqm_blit_map_unlock(void);

void SDL_InvalidateAllBlitMap(SDL_Surface *surface)
{
    uqm_blit_map_lock();
    SDL_ListNode *l = surface->list_blitmap;
")
replace_once("        l = l->next;
        SDL_free(tmp);
    }
" "        l = l->next;
        SDL_free(tmp);
    }
    uqm_blit_map_unlock();
")
replace_once("    if (map->dst) {
        /* Un-register from the destination surface */
" "    uqm_blit_map_lock();
    if (map->dst) {
        /* Un-register from the destination surface */
")
replace_once("    SDL_free(map->info.table);
    map->info.table = NULL;
}
" "    SDL_free(map->info.table);
    map->info.table = NULL;
    uqm_blit_map_unlock();
}
")
replace_once("        SDL_ListAdd((SDL_ListNode **)&(map->dst->list_blitmap), map);
" "        uqm_blit_map_lock();
        SDL_ListAdd((SDL_ListNode **)&(map->dst->list_blitmap), map);
        uqm_blit_map_unlock();
")

file(CONFIGURE OUTPUT ${OUT} CONTENT "${text}" @ONLY)
