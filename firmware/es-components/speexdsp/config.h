// This header is included in most speexdsp files when HAVE_CONFIG_H is defined
// These are requiered to get the AEC component to build an an ESP32 module

#pragma once

#include <assert.h>
#include "esp_heap_caps.h"
#include <strings.h>

#ifndef EXPORT
#define EXPORT
#endif

#if CONFIG_IDF_TARGET_ESP32
#include "esp_dsp.h"
#endif

#pragma GCC optimize("Ofast")

static inline void *speex_alloc (int size)
{
   /* WARNING: this is not equivalent to malloc(). If you want to use malloc()
      or your own allocator, YOU NEED TO CLEAR THE MEMORY ALLOCATED. Otherwise
      you will experience strange bugs */
   void* mem = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
   assert(mem);
   bzero(mem, size);
   return mem;
}

static inline void *speex_alloc_scratch (int size)
{
   /* Scratch space doesn't need to be cleared */
   void* mem = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
   assert(mem);
   return mem;
}

static inline void *speex_realloc (void *ptr, int size)
{
   return heap_caps_realloc(ptr, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}