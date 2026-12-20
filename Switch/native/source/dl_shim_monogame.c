// Fake dynamic loading for MonoGame DesktopGL on Switch homebrew.
//
// MonoGame reaches native code three ways, and all of them end up here (via dl_shim.c):
//  - SDL2: FuncLoader calls dlopen("libSDL2-2.0.so.0") and dlsym() through [DllImport("libdl.so.2")].
//    We answer with mg_dlopen/mg_dlsym below, which hand out symbols linked into this NRO.
//  - OpenGL: resolved by SDL_GL_GetProcAddress, which SDL implements with Mesa's eglGetProcAddress.
//    We wrap it to fix glGetString(GL_EXTENSIONS) for MonoGame (see the end of this file).
//  - OpenAL: plain [DllImport("openal")], resolved by dlshim_getSymbol (table in dl_shim_monogame_gen.c).
// CurrentPlatform also calls uname() from "libc" to tell Linux from macOS; we say Linux so
// MonoGame takes its Linux paths (libdl, .so names).

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include "core.h"
#include "dl_shim.h"
#include "dl_shim_base.h"
#include "dl_shim_monogame.h"

static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

void *mg_match_library(const char *name)
{
    if (!name)
        return NULL;

    const char *base = base_name(name);

    // libSDL2-2.0.so.0, SDL2.dll, sdl2 ... but not SDL2_image and friends.
    if (strncasecmp(base, "libSDL2-2.0", 11) == 0 || strcasecmp(base, "SDL2.dll") == 0 || strcasecmp(base, "sdl2") == 0)
        return (void *)MG_HANDLE_SDL2;

    // openal, libopenal.so, libopenal.so.1, soft_oal.dll, openal32.dll
    if (strncasecmp(base, "openal", 6) == 0 || strncasecmp(base, "libopenal", 9) == 0 || strncasecmp(base, "soft_oal", 8) == 0)
        return (void *)MG_HANDLE_OPENAL;

    if (strncmp(base, "libdl", 5) == 0)
        return (void *)MG_HANDLE_LIBDL;

    if (strcmp(base, "libc") == 0 || strncmp(base, "libc.so", 7) == 0)
        return (void *)MG_HANDLE_LIBC;

    return NULL;
}

// dlopen as MonoGame's FuncLoader sees it.
static void *mg_dlopen(const char *path, int flags)
{
    void *handle = mg_match_library(path);
    if (g_config.mononx_logging)
        io_debugf("mg_dlopen %s -> %p", path ? path : "(null)", handle);
    return handle;
}

static void *mg_dlsym(void *handle, const char *symbol)
{
    return dlshim_getSymbol(handle, symbol, NULL, NULL);
}

static int mg_dlclose(void *handle)
{
    return 0;
}

static char *mg_dlerror(void)
{
    return NULL;
}

void *getsym_MgLibDl(const char *name)
{
    SYM_RESOLVE_EXISTING_NAMED("dlopen", mg_dlopen);
    SYM_RESOLVE_EXISTING_NAMED("dlsym", mg_dlsym);
    SYM_RESOLVE_EXISTING_NAMED("dlclose", mg_dlclose);
    SYM_RESOLVE_EXISTING_NAMED("dlerror", mg_dlerror);
    return NULL;
}

// struct utsname has five (glibc: six) 65 byte fields. MonoGame only reads the first (sysname)
// but hands us an 8 KiB buffer, so filling the glibc layout is safe.
static int mg_uname(char *buf)
{
    static const char *fields[6] = {"Linux", "switch", "5.0.0-horizon", "#1", "aarch64", "(none)"};
    memset(buf, 0, 65 * 6);
    for (int i = 0; i < 6; i++)
        strncpy(buf + 65 * i, fields[i], 64);
    return 0;
}

void *getsym_MgLibC(const char *name)
{
    SYM_RESOLVE_EXISTING_NAMED("uname", mg_uname);
    return NULL;
}

// --- OpenGL extension string ---
//
// MonoGame's DesktopGL backend reads glGetString(GL_EXTENSIONS) once and refuses to start unless it
// lists GL_ARB_framebuffer_object or GL_EXT_framebuffer_object. In a core profile context
// glGetString(GL_EXTENSIONS) is invalid (NULL + GL_INVALID_ENUM) and extensions are only listed
// through glGetStringi, so MonoGame concludes there are no framebuffer objects. We hand MonoGame a
// glGetString that builds the string from glGetStringi in that case, and that adds
// GL_ARB_framebuffer_object on desktop GL 3.0+, where framebuffer objects are core.

#define MG_GL_VENDOR         0x1F00
#define MG_GL_RENDERER       0x1F01
#define MG_GL_VERSION        0x1F02
#define MG_GL_EXTENSIONS     0x1F03
#define MG_GL_NUM_EXTENSIONS 0x821D

typedef const unsigned char *(*mg_glGetString_t)(unsigned int name);
typedef const unsigned char *(*mg_glGetStringi_t)(unsigned int name, unsigned int index);
typedef void (*mg_glGetIntegerv_t)(unsigned int pname, int *data);
typedef unsigned int (*mg_glGetError_t)(void);

extern void *SDL_GL_GetProcAddress(const char *proc);
extern void *SDL_GL_CreateContext(void *window);
extern const char *SDL_GetError(void);

static mg_glGetString_t real_glGetString;

// mono-nx's file log is fully buffered; flush so the GL bring-up steps survive a hang or a hard crash.
#define mg_gl_log(...) do { io_debugf(__VA_ARGS__); fflush(NULL); } while (0)
static char *mg_gl_extensions;

static const char *gl_str(unsigned int name)
{
    const unsigned char *s = real_glGetString ? real_glGetString(name) : NULL;
    return s ? (const char *)s : "(null)";
}

// True for desktop OpenGL 3.0 or newer. OpenGL ES version strings start with "OpenGL ES".
static int gl_is_desktop_3_or_newer(void)
{
    const char *version = gl_str(MG_GL_VERSION);
    if (strncmp(version, "OpenGL ES", 9) == 0)
        return 0;
    return version[0] >= '3' && version[0] <= '9';
}

static int has_extension(const char *list, const char *ext)
{
    size_t len = strlen(ext);
    for (const char *p = list; (p = strstr(p, ext)) != NULL; p += len)
        if ((p == list || p[-1] == ' ') && (p[len] == ' ' || p[len] == '\0'))
            return 1;
    return 0;
}

static char *build_extension_string(void)
{
    mg_glGetError_t glGetError = (mg_glGetError_t)SDL_GL_GetProcAddress("glGetError");
    const char *base = (const char *)real_glGetString(MG_GL_EXTENSIONS);
    size_t size = 1;
    char *out;

    if (base) {
        size += strlen(base) + 1;
    } else {
        // Core profile: clear the GL_INVALID_ENUM MonoGame would otherwise see, then use glGetStringi.
        if (glGetError)
            glGetError();
        mg_glGetIntegerv_t glGetIntegerv = (mg_glGetIntegerv_t)SDL_GL_GetProcAddress("glGetIntegerv");
        mg_glGetStringi_t glGetStringi = (mg_glGetStringi_t)SDL_GL_GetProcAddress("glGetStringi");
        int count = 0;
        if (glGetIntegerv && glGetStringi)
            glGetIntegerv(MG_GL_NUM_EXTENSIONS, &count);
        for (int i = 0; i < count; i++) {
            const unsigned char *e = glGetStringi(MG_GL_EXTENSIONS, (unsigned int)i);
            if (e)
                size += strlen((const char *)e) + 1;
        }
        size += 32;
        out = malloc(size);
        if (!out)
            return NULL;
        out[0] = '\0';
        for (int i = 0; i < count; i++) {
            const unsigned char *e = glGetStringi(MG_GL_EXTENSIONS, (unsigned int)i);
            if (!e)
                continue;
            if (out[0])
                strcat(out, " ");
            strcat(out, (const char *)e);
        }
        if (g_config.mononx_logging)
            io_debugf("mg_gl: GL_EXTENSIONS was NULL, built from glGetStringi (%d extensions)", count);
        goto add_fbo;
    }

    size += 32;
    out = malloc(size);
    if (!out)
        return NULL;
    strcpy(out, base);

add_fbo:
    if (!has_extension(out, "GL_ARB_framebuffer_object") && !has_extension(out, "GL_EXT_framebuffer_object")
        && gl_is_desktop_3_or_newer()) {
        if (out[0])
            strcat(out, " ");
        strcat(out, "GL_ARB_framebuffer_object");
        if (g_config.mononx_logging)
            io_debugf("mg_gl: added GL_ARB_framebuffer_object (core in desktop GL 3.0+)");
    }
    if (glGetError)
        glGetError();
    return out;
}

static const unsigned char *mg_glGetString(unsigned int name)
{
    if (name != MG_GL_EXTENSIONS)
        return real_glGetString(name);
    if (!mg_gl_extensions)
        mg_gl_extensions = build_extension_string();
    return (const unsigned char *)mg_gl_extensions;
}

static void *mg_SDL_GL_GetProcAddress(const char *proc)
{
    void *fn = SDL_GL_GetProcAddress(proc);
    if (proc && fn && strcmp(proc, "glGetString") == 0) {
        real_glGetString = (mg_glGetString_t)fn;
        return (void *)mg_glGetString;
    }
    return fn;
}

static void *mg_SDL_GL_CreateContext(void *window)
{
    mg_gl_log("mg_gl: SDL_GL_CreateContext");
    void *ctx = SDL_GL_CreateContext(window);
    if (!ctx) {
        mg_gl_log("mg_gl: SDL_GL_CreateContext failed: %s", SDL_GetError());
        return ctx;
    }

    // The context is current now; a new context may have different extensions.
    free(mg_gl_extensions);
    mg_gl_extensions = NULL;
    real_glGetString = (mg_glGetString_t)SDL_GL_GetProcAddress("glGetString");
    mg_gl_log("mg_gl: GL_VENDOR=%s", gl_str(MG_GL_VENDOR));
    mg_gl_log("mg_gl: GL_RENDERER=%s", gl_str(MG_GL_RENDERER));
    mg_gl_log("mg_gl: GL_VERSION=%s", gl_str(MG_GL_VERSION));
    if (!gl_is_desktop_3_or_newer())
        mg_gl_log("mg_gl: not desktop OpenGL 3.0+, MonoGame DesktopGL will probably fail");
    return ctx;
}

// --- Desktop OpenGL context ---
//
// SDL's Switch video driver defaults to an OpenGL ES context, but MonoGame's DesktopGL backend needs
// desktop OpenGL (its shaders are desktop GLSL). Ask for a compatibility profile before MonoGame creates
// its window: with EGL the window's config, and so the API, is chosen when the window is created.

#define MG_SDL_GL_CONTEXT_MAJOR_VERSION 17
#define MG_SDL_GL_CONTEXT_MINOR_VERSION 18
#define MG_SDL_GL_CONTEXT_PROFILE_MASK  21
#define MG_SDL_GL_CONTEXT_PROFILE_COMPATIBILITY 0x0002

extern int SDL_GL_SetAttribute(int attr, int value);
extern void *SDL_CreateWindow(const char *title, int x, int y, int w, int h, unsigned int flags);

static void *mg_SDL_CreateWindow(const char *title, int x, int y, int w, int h, unsigned int flags)
{
    SDL_GL_SetAttribute(MG_SDL_GL_CONTEXT_PROFILE_MASK, MG_SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    SDL_GL_SetAttribute(MG_SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(MG_SDL_GL_CONTEXT_MINOR_VERSION, 1);

    mg_gl_log("mg_gl: SDL_CreateWindow %dx%d flags=0x%x, requesting desktop GL compatibility profile", w, h, flags);
    void *window = SDL_CreateWindow(title, x, y, w, h, flags);
    if (!window)
        mg_gl_log("mg_gl: SDL_CreateWindow failed: %s", SDL_GetError());
    else
        mg_gl_log("mg_gl: SDL_CreateWindow ok");
    return window;
}

// SDL2 lookups go through here so a few functions can be wrapped; the rest come from the generated table.
void *mg_getsym_sdl2(const char *name)
{
    SYM_RESOLVE_EXISTING_NAMED("SDL_CreateWindow", mg_SDL_CreateWindow);
    SYM_RESOLVE_EXISTING_NAMED("SDL_GL_GetProcAddress", mg_SDL_GL_GetProcAddress);
    SYM_RESOLVE_EXISTING_NAMED("SDL_GL_CreateContext", mg_SDL_GL_CreateContext);
    return getsym_MgSDL2(name);
}
