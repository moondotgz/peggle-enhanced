using System;
using System.Runtime.InteropServices;
using System.Text;

namespace Peggle.Switch
{
    /// <summary>
    /// EditManager.TextPromptHandler for the Switch: the console's software keyboard
    /// (Switch/native/source/peggle_swkbd.c), as Android shows its keyboard dialog.
    /// </summary>
    internal static unsafe class NativeTextPrompt
    {
        [DllImport("peggle_native")]
        private static extern int peggle_text_prompt(byte* theInitial, byte* theOut, int theOutSize, int theMaxChars);

        /// <summary>UTF-8 bytes the keyboard can return; names are far shorter.</summary>
        private const int OUT_SIZE = 512;

        public static void Show(string theText, Action<string> theDone)
        {
            byte[] anInitial = Encoding.UTF8.GetBytes((theText ?? "") + "\0");
            byte[] anOut = new byte[OUT_SIZE];
            int aResult;
            fixed (byte* anInitialPtr = anInitial)
            fixed (byte* anOutPtr = anOut)
            {
                aResult = peggle_text_prompt(anInitialPtr, anOutPtr, anOut.Length, 0);
            }
            if (aResult < 0)
            {
                Console.WriteLine("NativeTextPrompt: the software keyboard couldn't be shown");
            }
            if (aResult <= 0)
            {
                theDone(null);
                return;
            }
            int aLength = Array.IndexOf(anOut, (byte)0);
            theDone(Encoding.UTF8.GetString(anOut, 0, aLength < 0 ? anOut.Length : aLength));
        }
    }
}
