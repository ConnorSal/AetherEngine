using System;

namespace AetherEngine
{
    /// <summary>Small float helpers. For everything else use <see cref="MathF"/> and System.Numerics.</summary>
    public static class Mathf
    {
        /// <summary>Pi.</summary>
        public const float Pi = MathF.PI;

        /// <summary>Degrees to radians.</summary>
        public static float DegToRad(float degrees) => degrees * (MathF.PI / 180f);

        /// <summary>Radians to degrees.</summary>
        public static float RadToDeg(float radians) => radians * (180f / MathF.PI);

        /// <summary>Blends from a to b (t from 0 to 1, not clamped).</summary>
        public static float Lerp(float a, float b, float t) => a + (b - a) * t;

        /// <summary>Limits value to [min, max].</summary>
        public static float Clamp(float value, float min, float max) => MathF.Min(MathF.Max(value, min), max);
    }
}
