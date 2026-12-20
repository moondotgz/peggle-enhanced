using System;
using System.Diagnostics;
using System.Threading;

namespace Sexy
{
    /// <summary>
    /// Timing counters printed to the console: Main's once-a-second [perf] line, frames slower than
    /// SLOW_FRAME_MS, images slower than SLOW_IMAGE_MS and each level load (Board.LoadLevel2). On with
    /// SEXY_PERF=1, and always on the Switch, where mono-nx has no way to set environment variables.
    /// Events are added up rather than logged one by one: on the Switch every log line is a write to the
    /// SD card, which would slow down what is being measured.
    /// </summary>
    public static class PerfStats
    {
#if PEGGLE_SWITCH
        public static readonly bool Enabled = true;
#else
        public static readonly bool Enabled = Environment.GetEnvironmentVariable("SEXY_PERF") == "1";
#endif
        public const double SLOW_FRAME_MS = 30.0;
        public const double SLOW_IMAGE_MS = 15.0;

        /// <summary>Totals since startup (any thread): images loaded, and the time spent reading their
        /// files, decoding them, preparing the pixels (premultiply, atlas edges) and uploading them.</summary>
        public static long ImageCount, ReadTicks, DecodeTicks, PrepTicks, UploadTicks;

        // The image being loaded on this thread (ImageFileLoader.Load can run on the loading thread).
        [ThreadStatic] private static long tRead, tDecode;

        public static long Now() => Stopwatch.GetTimestamp();

        public static double Ms(long theTicks) => theTicks * 1000.0 / Stopwatch.Frequency;

        public static void AddRead(long theTicks)
        {
            tRead += theTicks;
            Interlocked.Add(ref ReadTicks, theTicks);
        }

        public static void AddDecode(long theTicks)
        {
            tDecode += theTicks;
            Interlocked.Add(ref DecodeTicks, theTicks);
        }

        /// <summary>Starts timing one image (ImageFileLoader.Load / LoadAtlas).</summary>
        public static long BeginImage()
        {
            tRead = tDecode = 0;
            return Now();
        }

        /// <summary>Ends timing one image: theStart from BeginImage, thePrepStart and theUploadStart when
        /// preparing the pixels and uploading them began.</summary>
        public static void EndImage(string thePath, long theStart, long thePrepStart, long theUploadStart)
        {
            long anEnd = Now();
            Interlocked.Increment(ref ImageCount);
            Interlocked.Add(ref PrepTicks, theUploadStart - thePrepStart);
            Interlocked.Add(ref UploadTicks, anEnd - theUploadStart);
            if (Ms(anEnd - theStart) >= SLOW_IMAGE_MS)
            {
                Console.WriteLine($"[perf] slow image {Ms(anEnd - theStart):F1}ms: read {Ms(tRead):F1} decode {Ms(tDecode):F1} " +
                    $"prep {Ms(theUploadStart - thePrepStart):F1} upload {Ms(anEnd - theUploadStart):F1} {thePath}");
            }
        }

        /// <summary>Garbage collections so far: gen0 (nursery) and gen1 (mono's major collections).</summary>
        public struct GcSnapshot
        {
            public int mMinor, mMajor;

            public static GcSnapshot Take() => new GcSnapshot { mMinor = GC.CollectionCount(0), mMajor = GC.CollectionCount(1) };

            /// <summary>"gc 2+1" (minor + major collections since theFrom), or "gc 0".</summary>
            public string Since(GcSnapshot theFrom)
            {
                int aMinor = mMinor - theFrom.mMinor;
                int aMajor = mMajor - theFrom.mMajor;
                return aMinor == 0 && aMajor == 0 ? "gc 0" : $"gc {aMinor}+{aMajor} major";
            }
        }

        /// <summary>A copy of the image totals, to report what happened between two points.</summary>
        public struct ImageSnapshot
        {
            public long mCount, mRead, mDecode, mPrep, mUpload;

            public static ImageSnapshot Take() => new ImageSnapshot
            {
                mCount = Interlocked.Read(ref ImageCount),
                mRead = Interlocked.Read(ref ReadTicks),
                mDecode = Interlocked.Read(ref DecodeTicks),
                mPrep = Interlocked.Read(ref PrepTicks),
                mUpload = Interlocked.Read(ref UploadTicks),
            };

            /// <summary>"img N (read X decode Y prep Z upload W ms)" for the images loaded since theFrom, or
            /// "img 0".</summary>
            public string Since(ImageSnapshot theFrom)
            {
                long aCount = mCount - theFrom.mCount;
                if (aCount == 0)
                {
                    return "img 0";
                }
                return $"img {aCount} (read {Ms(mRead - theFrom.mRead):F1} decode {Ms(mDecode - theFrom.mDecode):F1} " +
                    $"prep {Ms(mPrep - theFrom.mPrep):F1} upload {Ms(mUpload - theFrom.mUpload):F1} ms)";
            }
        }
    }
}
