using System;
using System.Runtime.InteropServices;

namespace Peggle.Switch
{
    /// <summary>
    /// ImageFileLoader.PlatformDecoder for the Switch: decodes PNG, JPG and GIF with stb_image in the .nro
    /// (Switch/native/source/peggle_image.c). Managed decoding runs under mono's interpreter there and makes
    /// loading take minutes.
    /// </summary>
    internal static unsafe class NativeImageDecoder
    {
        [DllImport("peggle_native")]
        private static extern int peggle_image_info(byte* theData, int theLength, out int theWidth, out int theHeight);

        [DllImport("peggle_native")]
        private static extern int peggle_image_decode(byte* theData, int theLength, uint* theDest, int theDestPixels);

        private static bool sFailedLogged;

        /// <summary>RGBA pixels as 0xAABBGGRR, or null to let the managed decoder try.</summary>
        public static uint[] Decode(byte[] theFileData, out int theWidth, out int theHeight)
        {
            theWidth = 0;
            theHeight = 0;
            if (theFileData == null || theFileData.Length == 0)
            {
                return null;
            }
            fixed (byte* aData = theFileData)
            {
                if (peggle_image_info(aData, theFileData.Length, out int aWidth, out int aHeight) == 0 ||
                    aWidth <= 0 || aHeight <= 0)
                {
                    LogFailure();
                    return null;
                }
                uint[] aPixels = new uint[aWidth * aHeight];
                fixed (uint* aDest = aPixels)
                {
                    if (peggle_image_decode(aData, theFileData.Length, aDest, aPixels.Length) == 0)
                    {
                        LogFailure();
                        return null;
                    }
                }
                theWidth = aWidth;
                theHeight = aHeight;
                return aPixels;
            }
        }

        private static void LogFailure()
        {
            if (!sFailedLogged)
            {
                sFailedLogged = true;
                Console.WriteLine("NativeImageDecoder: stb_image couldn't decode an image, using the managed decoder for it");
            }
        }
    }
}
