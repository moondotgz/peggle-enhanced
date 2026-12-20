// Native image decoding for the Switch build: the game decodes hundreds of PNG/JPG/GIF files while loading,
// and doing that in managed code under mono's interpreter takes minutes. C# reaches these through
// [DllImport("peggle_native")] (Switch/PeggleSwitch/NativeImageDecoder.cs), matched in dl_shim_monogame.c.
//
// Pixels come out as 8-bit RGBA, not premultiplied: as uints that is 0xAABBGGRR, the layout
// ImageFileLoader.PlatformDecoder returns (the same as Texture2D.GetData into a uint[]).

#include <stdint.h>
#include <string.h>
#include "dl_shim_base.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#include "third_party/stb_image.h" // v2.19, public domain (from devkitPro's OpenGL examples)

// Size of an image without decoding it. Returns 1 on success, 0 if the data isn't a supported image.
int peggle_image_info(const unsigned char *data, int len, int *width, int *height)
{
    int comp;
    return stbi_info_from_memory(data, len, width, height, &comp) ? 1 : 0;
}

// Decodes into dst, which holds dst_pixels RGBA pixels. Returns 1 on success, 0 on failure
// (bad data, or a size that doesn't match peggle_image_info's).
int peggle_image_decode(const unsigned char *data, int len, uint32_t *dst, int dst_pixels)
{
    int w, h, comp;
    unsigned char *pixels = stbi_load_from_memory(data, len, &w, &h, &comp, 4);
    if (!pixels)
        return 0;

    int ok = (int64_t)w * h == dst_pixels;
    if (ok)
        memcpy(dst, pixels, (size_t)w * h * 4);
    stbi_image_free(pixels);
    return ok;
}

void *getsym_PeggleNative(const char *name)
{
    SYM_RESOLVE_EXISTING(peggle_image_info);
    SYM_RESOLVE_EXISTING(peggle_image_decode);
    SYM_RESOLVE(peggle_text_prompt); // peggle_swkbd.c
    return NULL;
}
