namespace AetherEngine
{
    /// <summary>Frame timing, as the engine passes it to <see cref="Script.OnUpdate"/>.</summary>
    public static class Time
    {
        /// <summary>Seconds since the last frame (the same value OnUpdate receives).</summary>
        public static float DeltaTime { get; private set; }

        /// <summary>Seconds since the scripts started running (the sum of every DeltaTime).</summary>
        public static double TotalTime { get; private set; }

        /// <summary>Frames since the scripts started running.</summary>
        public static long FrameCount { get; private set; }

        internal static void Advance(float dt)
        {
            DeltaTime = dt;
            TotalTime += dt;
            ++FrameCount;
        }
    }
}
