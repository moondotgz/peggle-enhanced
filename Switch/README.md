# Nintendo Switch homebrew port (work in progress)

Runs the MonoGame DesktopGL code as a homebrew `.nro` on a Switch running Atmosphère, on top of
[mono-nx](https://github.com/exelix11/mono-nx) (the Mono runtime ported to libnx, .NET 9 class library).

- `native/` builds the `.nro`: mono-nx's runtime, statically linked with devkitPro's SDL2 2.28, Mesa OpenGL and OpenAL Soft.
  There is no dynamic linker on the Switch, so `source/dl_shim_monogame.c` answers MonoGame's `dlopen`/`dlsym`
  (SDL2), `[DllImport("openal")]` and `uname` calls from statically linked code. MonoGame itself is unmodified.
  If a MonoGame update starts using new SDL or OpenAL functions, add them to `native/symbols/*.txt` and run `native/gen_shims.sh`.
  `source/dl_shim_monogame.c` also wraps a few SDL functions: SDL's Switch driver defaults to OpenGL ES, so
  `SDL_CreateWindow` asks for a desktop GL compatibility profile first, and the GL vendor, renderer and version
  are logged when the context is created.
- `HelloSwitch/` is a minimal MonoGame game used to bring up the runtime. The background cycles colours,
  a white square follows the left stick or your finger, A turns the screen red, + quits.

## Building

Needs the .NET SDK, Docker, and a toolchain folder (by default `../peggle-switch-toolchain` next to this repo, or set `PEGGLE_SWITCH_TOOLCHAIN`) containing:

- `mono-nx/`: a clone of mono-nx with `mono-nx-sdk-linux-x64.zip` from its `rel-3` release unpacked in it
- `sdk-dl/sd_files.zip` from the same release

```sh
docker pull devkitpro/devkita64:20260219
Switch/build.sh hello
```

Copy everything inside `Switch/out/HelloSwitch/sdcard` to the root of the SD card.

## Running

Start the Homebrew Menu by **holding R while launching a game** (full application mode). The album applet
doesn't leave enough memory for OpenGL. Logs, including every native library and symbol MonoGame asks for, go to `sd:/mono/log.txt`.
