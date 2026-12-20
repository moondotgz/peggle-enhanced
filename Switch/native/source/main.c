// Switch homebrew entry point: starts the mono runtime (mono-nx, interpreter mode) and runs the
// managed game that sits next to the .nro, e.g. sdmc:/switch/HelloSwitch/HelloSwitch.dll.
// Based on mono-nx native/interpreter/source/main.c (MIT, see ../LICENSE.mono-nx).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"
#include <mono/metadata/loader.h>

#ifndef LAUNCH_ASSEMBLY
#error "Define LAUNCH_ASSEMBLY to the managed .dll file name, e.g. -DLAUNCH_ASSEMBLY=\"HelloSwitch.dll\""
#endif

// Folder of the running .nro (argv[0] from hbmenu), or the default install folder.
static char *assembly_path(int argc, char *argv[])
{
    const char *nro = argc > 0 && argv[0] && argv[0][0] ? argv[0] : NULL;
    const char *fallback = "sdmc:/switch/" APP_FOLDER "/";
    size_t dir_len;
    const char *dir;

    if (nro && strrchr(nro, '/'))
    {
        dir = nro;
        dir_len = strrchr(nro, '/') - nro + 1;
    }
    else
    {
        dir = fallback;
        dir_len = strlen(fallback);
    }

    size_t len = dir_len + strlen(LAUNCH_ASSEMBLY) + 1;
    char *path = malloc(len);
    if (!path)
        return NULL;
    memcpy(path, dir, dir_len);
    strcpy(path + dir_len, LAUNCH_ASSEMBLY);
    return path;
}

// mono-nx's file log (file_io_redirect in config.ini, opened with fopen(path, "a") in io_util.c) is fully
// buffered, so a crash or a hard exit loses its last few KiB, which is where the error is. The Makefile links
// with -Wl,--wrap=fopen so the log can be made line buffered: each line reaches the SD card when it is written.
FILE *__real_fopen(const char *path, const char *mode);

FILE *__wrap_fopen(const char *path, const char *mode)
{
    FILE *f = __real_fopen(path, mode);
    if (f && mode && mode[0] == 'a' && path && strstr(path, "/mono/"))
        setvbuf(f, NULL, _IOLBF, 0);
    return f;
}

#ifdef PEGGLE_AOT
#include <sys/stat.h>

// An AOT module is tied to the exact assemblies it was compiled against, so when one loads, mono immediately
// looks all of them up by name (load_image in aot-runtime.c) and stops ("a dependency cannot be found") if one
// is missing. That lookup only probes the framework folders, not the game's folder, which the interpreter finds
// later through other means. This preload hook finds the game's assemblies next to the launch assembly.
static char g_app_dir[512];

static MonoAssembly *app_dir_preload_hook(MonoAssemblyName *aname, char **assemblies_path, void *user_data)
{
    const char *name = mono_assembly_name_get_name(aname);
    char path[sizeof(g_app_dir) + 256];
    struct stat st;

    if (!name || !g_app_dir[0] || snprintf(path, sizeof(path), "%s/%s.dll", g_app_dir, name) >= (int)sizeof(path))
        return NULL;
    if (stat(path, &st) != 0)
        return NULL;

    MonoImageOpenStatus status = MONO_IMAGE_OK;
    MonoAssembly *assembly = mono_assembly_open(path, &status);
    io_debugf("preload: %s -> %s%s", name, path, assembly ? "" : " FAILED");
    return assembly;
}

static void install_app_dir_preload_hook(const char *launch_dll)
{
    const char *slash = strrchr(launch_dll, '/');
    size_t len = slash ? (size_t)(slash - launch_dll) : 0;
    if (len == 0 || len >= sizeof(g_app_dir))
        return;
    memcpy(g_app_dir, launch_dll, len);
    g_app_dir[len] = '\0';
    mono_install_assembly_preload_hook(app_dir_preload_hook, NULL);
}
#endif

// mono's fatal errors (g_error, failed g_assert) end in abort(), which returns to hbmenu without mono-nx's
// cleanup. hbmenu and every .nro it starts run in the same process (hbloader), so the JIT code memory mono
// leaves behind stays mapped over the heap the next .nro gets, and that one then crashes in malloc before
// it does anything. The Makefile links with -Wl,--wrap=abort so it ends the whole process instead
// (application_force_exit, as Environment.Exit does), and the next launch starts clean.
static mono_bool log_managed_frame(MonoMethod *method, int32_t native_offset, int32_t il_offset, mono_bool managed,
                                   void *data)
{
    char *name = method ? mono_method_full_name(method, 1) : NULL;
    io_debugf("  at %s [IL 0x%x, native 0x%x]%s", name ? name : "(unknown)", (unsigned)il_offset,
              (unsigned)native_offset, managed ? "" : " (wrapper)");
    free(name);
    return 0; // keep walking
}

void __wrap_abort(void)
{
    static volatile int aborting;
    if (!aborting++)
    {
        io_debugf("abort() called; managed stack of this thread:");
        mono_stack_walk(log_managed_frame, NULL);
    }
    io_debugf("abort() called, exiting the process (see the error above)");
    application_force_exit();
    for (;;)
        svcExitProcess();
}

int main(int argc, char *argv[])
{
    if (!application_initialize(CONFIG_INI_PATH))
        return 1;


#ifdef PEGGLE_AOT
    // Built with ../aot.sh: register the AOT-compiled assemblies, then run their native code, falling back to
    // the interpreter for everything that wasn't compiled.
#define STATIC_MONO_SYM(x) do { extern void *x; mono_aot_register_module(x); } while (0)
#include "mono_symbols.h"
#undef STATIC_MONO_SYM
    mono_jit_set_aot_mode(MONO_AOT_MODE_INTERP);
    io_debugf("AOT build: native code with the interpreter as fallback");
#else
    mono_jit_set_aot_mode(MONO_AOT_MODE_INTERP_ONLY);
#endif

    application_configure_mono();
    // With runtime_logging on in sd:/mono/config.ini, mono-nx logs everything mono says at debug level, which
    // includes a line for every method run for the first time: each one is a write to the SD card, and menus
    // stalled for seconds. Only the garbage collector's reports are kept (one line per collection, with its
    // reason and pause, logged at debug level in sgen-memory-governor.c). For other areas see the masks of
    // mono_trace_set_mask_string (aot, asm, dll, ...).
    mono_trace_set_mask_string("gc");
    mono_trace_set_level_string("debug");

    // mono's default major collector stops the game while it marks the whole heap, which on this Debug runtime
    // took about a second, every few level loads. The concurrent one marks on a background thread. Read when
    // the GC starts, in mono_jit_init.
    setenv("MONO_GC_PARAMS", "major=marksweep-conc", 0);
    io_debugf("MONO_GC_PARAMS=%s", getenv("MONO_GC_PARAMS"));

    MonoDomain *domain = mono_jit_init("peggle");
    if (!domain)
    {
        fatal_error("Failed to initialize mono domain\n");
        return 1;
    }

    char *launch_dll = assembly_path(argc, argv);
    if (!launch_dll)
    {
        fatal_error("Out of memory\n");
        return 1;
    }

    io_debugf("Loading assembly %s", launch_dll);
#ifdef PEGGLE_AOT
    install_app_dir_preload_hook(launch_dll);
#endif
    application_chdir_to_assembly(launch_dll);

    MonoAssembly *assembly = mono_domain_assembly_open(domain, launch_dll);
    if (!assembly)
    {
        fatal_error("Failed to load the game assembly. Copy the whole folder from the build to sd:/switch/.\n");
        return 1;
    }

    char *monoargs[] = {launch_dll};
    int exit_code = mono_jit_exec(domain, assembly, 1, monoargs);
    io_debugf("Game exited with code %d", exit_code);

    mono_jit_cleanup(domain);
    free(launch_dll);
    application_terminate();
    return 0;
}
