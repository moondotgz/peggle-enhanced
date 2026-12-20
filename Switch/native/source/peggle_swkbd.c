// The Switch's software keyboard for the game's text fields (player names), as Android shows its keyboard
// dialog. C# calls it through [DllImport("peggle_native")] (Switch/PeggleSwitch/NativeTextPrompt.cs) from
// EditManager.TextPromptHandler. swkbdShow blocks while the keyboard applet is on screen.

#include <switch.h>
#include "dl_shim_base.h"

// Shows the keyboard with initial (UTF-8) filled in. On OK writes the text, UTF-8 and NUL terminated, to out
// and returns 1; returns 0 if the player cancelled and -1 if the keyboard couldn't be shown.
int peggle_text_prompt(const char *initial, char *out, int out_size, int max_chars)
{
    if (!out || out_size <= 0)
        return -1;
    out[0] = '\0';

    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0)))
        return -1;

    swkbdConfigMakePresetDefault(&kbd);
    if (initial && initial[0])
        swkbdConfigSetInitialText(&kbd, initial);
    if (max_chars > 0)
        swkbdConfigSetStringLenMax(&kbd, (u32)max_chars);

    Result rc = swkbdShow(&kbd, out, (size_t)out_size);
    swkbdClose(&kbd);
    return R_SUCCEEDED(rc) ? 1 : 0;
}
