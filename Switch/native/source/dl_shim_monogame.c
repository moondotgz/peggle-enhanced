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

    // peggle_native, libpeggle_native.so ...
    if (strncmp(base, "peggle_native", 13) == 0 || strncmp(base, "libpeggle_native", 16) == 0)
        return (void *)MG_HANDLE_PEGGLE;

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

// The log is line buffered (see main.c), so these lines survive a hang or a hard crash.
#define mg_gl_log(...) io_debugf(__VA_ARGS__)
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

static void *mg_window; // the last window MonoGame created (touch input scales to its size)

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
    if (window)
        mg_window = window;
    return window;
}

// --- Input ---
//
// Touch screen: MonoGame DesktopGL ignores finger events, and SDL's Switch port neither presses a mouse button
// for them nor moves its mouse where MonoGame reads it (MonoGame saw every tap at 0,0). MonoGame reads the mouse
// with SDL_GetGlobalMouseState, so that answers with the last finger's position, scaled to the window (which
// covers the screen at 0,0), and the left button held while a finger is down: a tap is a click there.
//
// Joy-Cons: MonoGame opens game controllers when it sees SDL_JOYDEVICEADDED, which SDL's Switch port doesn't
// post for the pads present at start (only SDL_CONTROLLERDEVICEADDED), so they are posted here.

extern uint32_t SDL_GetMouseState(int *x, int *y);
extern int SDL_PollEvent(void *event);
extern int SDL_NumJoysticks(void);
extern int SDL_IsGameController(int joystick_index);
extern const char *SDL_JoystickNameForIndex(int device_index);
extern int SDL_PushEvent(void *event);

#define MG_SDL_EVENT_SIZE         56     // sizeof(SDL_Event) in SDL2
#define MG_SDL_JOYDEVICEADDED     0x605
#define MG_SDL_FINGERDOWN         0x700
#define MG_SDL_FINGERUP           0x701
#define MG_SDL_FINGERMOTION       0x702
#define MG_SDL_BUTTON_LMASK       1u

extern void SDL_GetWindowSize(void *window, int *w, int *h);

static int mg_fingers_down;
static int mg_have_finger;       // a finger has touched the screen: the mouse is where it last was
static float mg_finger_x, mg_finger_y; // 0..1 across the screen

static uint32_t mg_SDL_GetGlobalMouseState(int *x, int *y)
{
    uint32_t buttons = SDL_GetMouseState(x, y);
    if (mg_have_finger && mg_window)
    {
        int w = 0, h = 0;
        SDL_GetWindowSize(mg_window, &w, &h);
        if (x)
            *x = (int)(mg_finger_x * w);
        if (y)
            *y = (int)(mg_finger_y * h);
    }
    if (mg_fingers_down > 0)
        buttons |= MG_SDL_BUTTON_LMASK;
    return buttons;
}

// Posts SDL_JOYDEVICEADDED for every joystick present at start (SDL_JoyDeviceEvent: type, timestamp, which).
static void post_initial_joysticks(int count)
{
    for (int i = 0; i < count; i++)
    {
        uint8_t event[MG_SDL_EVENT_SIZE];
        memset(event, 0, sizeof(event));
        uint32_t type = MG_SDL_JOYDEVICEADDED;
        int32_t which = i;
        memcpy(event, &type, sizeof(type));
        memcpy(event + 8, &which, sizeof(which));
        if (SDL_PushEvent(event) < 0)
            io_debugf("mg_input: could not post JOYDEVICEADDED for joystick %d", i);
    }
}

// Bring-up: log each kind of SDL event the first time it arrives, and the joysticks SDL sees.
static const char *sdl_event_name(uint32_t type)
{
    switch (type)
    {
    case 0x100: return "QUIT";
    case 0x200: return "WINDOWEVENT";
    case 0x300: return "KEYDOWN";
    case 0x400: return "MOUSEMOTION";
    case 0x401: return "MOUSEBUTTONDOWN";
    case 0x402: return "MOUSEBUTTONUP";
    case 0x600: return "JOYAXISMOTION";
    case 0x603: return "JOYBUTTONDOWN";
    case 0x605: return "JOYDEVICEADDED";
    case 0x650: return "CONTROLLERAXISMOTION";
    case 0x651: return "CONTROLLERBUTTONDOWN";
    case 0x653: return "CONTROLLERDEVICEADDED";
    case 0x700: return "FINGERDOWN";
    case 0x701: return "FINGERUP";
    case 0x702: return "FINGERMOTION";
    default:    return "other";
    }
}

static int mg_SDL_PollEvent(void *event)
{
    static uint32_t seen[64];
    static int seen_count;
    static int joysticks_logged;

    if (!joysticks_logged)
    {
        joysticks_logged = 1;
        int count = SDL_NumJoysticks();
        io_debugf("mg_input: SDL sees %d joystick(s)", count);
        for (int i = 0; i < count; i++)
            io_debugf("mg_input: joystick %d \"%s\" game controller=%d", i, SDL_JoystickNameForIndex(i),
                      SDL_IsGameController(i));
        post_initial_joysticks(count);
    }

    int result = SDL_PollEvent(event);
    if (result && event)
    {
        uint32_t type;
        memcpy(&type, event, sizeof(type));
        if (type == MG_SDL_FINGERDOWN || type == MG_SDL_FINGERMOTION || type == MG_SDL_FINGERUP)
        {
            // SDL_TouchFingerEvent: type, timestamp, touchId (8 bytes), fingerId (8 bytes), x, y (floats, 0..1).
            memcpy(&mg_finger_x, (uint8_t *)event + 24, sizeof(float));
            memcpy(&mg_finger_y, (uint8_t *)event + 28, sizeof(float));
            mg_have_finger = 1;
        }
        if (type == MG_SDL_FINGERDOWN)
        {
            mg_fingers_down++;
            static int logged;
            if (logged < 3)
            {
                int w = 0, h = 0;
                if (mg_window)
                    SDL_GetWindowSize(mg_window, &w, &h);
                io_debugf("mg_input: finger down at %.3f,%.3f of a %dx%d window", mg_finger_x, mg_finger_y, w, h);
                logged++;
            }
        }
        else if (type == MG_SDL_FINGERUP && mg_fingers_down > 0)
            mg_fingers_down--;
    }
    if (result && event && seen_count < 64)
    {
        uint32_t type = *(uint32_t *)event;
        int known = 0;
        for (int i = 0; i < seen_count; i++)
            known |= seen[i] == type;
        if (!known)
        {
            seen[seen_count++] = type;
            io_debugf("mg_input: first SDL event 0x%x (%s)", type, sdl_event_name(type));
        }
    }
    return result;
}

// SDL2 lookups go through here so a few functions can be wrapped; the rest come from the generated table.
void *mg_getsym_sdl2(const char *name)
{
    SYM_RESOLVE_EXISTING_NAMED("SDL_GetGlobalMouseState", mg_SDL_GetGlobalMouseState);
    SYM_RESOLVE_EXISTING_NAMED("SDL_PollEvent", mg_SDL_PollEvent);
    SYM_RESOLVE_EXISTING_NAMED("SDL_CreateWindow", mg_SDL_CreateWindow);
    SYM_RESOLVE_EXISTING_NAMED("SDL_GL_GetProcAddress", mg_SDL_GL_GetProcAddress);
    SYM_RESOLVE_EXISTING_NAMED("SDL_GL_CreateContext", mg_SDL_GL_CreateContext);
    return getsym_MgSDL2(name);
}
