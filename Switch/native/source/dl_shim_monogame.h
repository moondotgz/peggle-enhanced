#pragma once

// Library handles handed out by the MonoGame shims. Same 0xABC... scheme as dl_shim.c.
#define MG_HANDLE_SDL2   ((intptr_t)(0xABC00000 | 0x200))
#define MG_HANDLE_OPENAL ((intptr_t)(0xABC00000 | 0x201))
#define MG_HANDLE_LIBDL  ((intptr_t)(0xABC00000 | 0x202))
#define MG_HANDLE_LIBC   ((intptr_t)(0xABC00000 | 0x203))
// Peggle's own native helpers (peggle_image.c), [DllImport("peggle_native")].
#define MG_HANDLE_PEGGLE ((intptr_t)(0xABC00000 | 0x204))

// Returns the handle for a library name or path MonoGame asks for, or NULL.
void *mg_match_library(const char *name);

void *getsym_MgSDL2(const char *name);
void *getsym_MgOpenAL(const char *name);
void *getsym_MgLibDl(const char *name);
void *getsym_MgLibC(const char *name);
void *getsym_PeggleNative(const char *name);

// getsym_MgSDL2 plus the SDL functions wrapped in dl_shim_monogame.c.
void *mg_getsym_sdl2(const char *name);
