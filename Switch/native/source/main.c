// Switch homebrew entry point: starts the mono runtime (mono-nx, interpreter mode) and runs the
// managed game that sits next to the .nro, e.g. sdmc:/switch/HelloSwitch/HelloSwitch.dll.
// Based on mono-nx native/interpreter/source/main.c (MIT, see ../LICENSE.mono-nx).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"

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

int main(int argc, char *argv[])
{
    if (!application_initialize(CONFIG_INI_PATH))
        return 1;


    mono_jit_set_aot_mode(MONO_AOT_MODE_INTERP_ONLY);

    application_configure_mono();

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
