using System;
using System.IO;
using Microsoft.Xna.Framework;
using Sexy;

namespace Peggle.Switch
{
    public static class Program
    {
        /// <summary>The Switch's screen, handheld and docked alike (SDL's Switch window is always 1280x720).</summary>
        private static readonly Point SCREEN_SIZE = new Point(1280, 720);

        public static void Main(string[] args)
        {
            // mono-nx doesn't read runtimeconfig.json, so the class library's feature switches are set here, before
            // anything starts the types that read them. EventSource (runtime tracing) has nothing to send events to
            // on the Switch, and in AOT builds starting it fails: ArrayPoolEventSource's static constructor sets up
            // an EventSource, which loads a resource string, which rents from ArrayPool<byte>, which reads
            // ArrayPoolEventSource.Log while that constructor is still running (null) and throws, recursively.
            AppContext.SetSwitch("System.Diagnostics.Tracing.EventSource.IsSupported", false);

            // mono-nx starts in the .nro's folder (sdmc:/switch/<name>), which holds the game data next to it.
            // .NET treats paths the Unix way: a full path must start with '/', and "sdmc:/..." is taken as a
            // relative path (a debug assertion in the class library). libnx sends "/..." to the SD card anyway.
            string aBaseDir = StripDevice(Directory.GetCurrentDirectory());
            Directory.SetCurrentDirectory(aBaseDir);
            Console.WriteLine("Peggle: base folder " + aBaseDir);

            ContentFS.Root = Path.Combine(aBaseDir, "Content");
            string aStorage = Path.Combine(aBaseDir, "save");
            Directory.CreateDirectory(aStorage);

            string aLevelPacks = Path.Combine(aBaseDir, "levelpacks");
            CustomLevelPacks.sFolders.Add(aLevelPacks);
            try
            {
                Directory.CreateDirectory(aLevelPacks);
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
            {
            }

            // Images are decoded natively (stb_image in the .nro): managed decoding under the interpreter is very slow.
            ImageFileLoader.PlatformDecoder = NativeImageDecoder.Decode;
            // Text fields (player names) open the console's software keyboard.
            EditManager.TextPromptHandler = NativeTextPrompt.Show;
            Sexy.Main.NativeScreenSize = SCREEN_SIZE;
            Sexy.Main.AppFactory = game => new ThunderballApp(game);
            Console.WriteLine("Peggle: creating the game");
            using (Sexy.Main game = new Sexy.Main())
            {
                game.applicationStoragePath = aStorage;
                Console.WriteLine("Peggle: running");
                game.Run();
            }
            Console.WriteLine("Peggle: exited normally");
        }

        /// <summary>"sdmc:/switch/PeggleHD" becomes "/switch/PeggleHD"; paths without a device are kept.</summary>
        private static string StripDevice(string thePath)
        {
            int aColon = thePath.IndexOf(":/", StringComparison.Ordinal);
            return aColon >= 0 && thePath.IndexOf('/') > aColon ? thePath.Substring(aColon + 1) : thePath;
        }
    }
}
