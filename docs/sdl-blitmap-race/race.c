// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shows the race in SDL 2.32.10 that patch_sdl_pixels.cmake repairs. Build it
// on a PC with a static SDL: with SDL_pixels.c as it is, it crashes in
// seconds; with the patched file and a recursive mutex behind
// uqm_blit_map_lock() and uqm_blit_map_unlock(), it prints "ok".
//   ./race 10     (seconds)
//
// As UQM: shared 8-bit images with a lock each; one thread draws them on the screen, the other on
// its own pictures, which it then frees.
#include "SDL.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#define N 24
static SDL_Surface* img[N]; static pthread_mutex_t lk[N]; static SDL_Surface* screen; static volatile int stop;
static void draw(SDL_Surface* d, unsigned* r){int i=rand_r(r)%N; pthread_mutex_lock(&lk[i]); SDL_Rect p={rand_r(r)%100,rand_r(r)%100}; SDL_BlitSurface(img[i],0,d,&p); pthread_mutex_unlock(&lk[i]);}
static void* a(void* x){unsigned r=1;long n=0;while(!stop){draw(screen,&r);n++;}return (void*)n;}
static void* b(void* x){unsigned r=2;long n=0;while(!stop){SDL_Surface*s=SDL_CreateRGBSurface(0,160,160,32,0xff000000,0xff0000,0xff00,0);for(int i=0;i<8;i++)draw(s,&r);SDL_FreeSurface(s);n+=8;}return (void*)n;}
int main(int c,char**v){screen=SDL_CreateRGBSurface(0,320,240,32,0xff000000,0xff0000,0xff00,0);
for(int i=0;i<N;i++){img[i]=SDL_CreateRGBSurface(0,40,40,8,0,0,0,0);for(int k=0;k<1600;k++)((Uint8*)img[i]->pixels)[k]=k*7+i;SDL_SetColorKey(img[i],1,0);pthread_mutex_init(&lk[i],0);}
pthread_t t,u;pthread_create(&t,0,a,0);pthread_create(&u,0,b,0);struct timespec w={atoi(v[1]),0};nanosleep(&w,0);stop=1;void*x,*y;pthread_join(t,&x);pthread_join(u,&y);printf("ok: %ld + %ld blits\n",(long)x,(long)y);}
