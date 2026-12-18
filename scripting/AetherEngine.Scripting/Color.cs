using System;
using System.Numerics;
using System.Runtime.InteropServices;

namespace AetherEngine
{
    /// <summary>
    /// A linear RGBA colour. Script fields of this type show a colour picker in the Inspector.
    /// </summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct Color : IEquatable<Color>
    {
        /// <summary>Red.</summary>
        public float R;
        /// <summary>Green.</summary>
        public float G;
        /// <summary>Blue.</summary>
        public float B;
        /// <summary>Alpha (1 is opaque).</summary>
        public float A;

        /// <summary>A colour from its components.</summary>
        public Color(float r, float g, float b, float a = 1f)
        {
            R = r;
            G = g;
            B = b;
            A = a;
        }

        /// <summary>Opaque white.</summary>
        public static Color White => new Color(1, 1, 1);
        /// <summary>Opaque black.</summary>
        public static Color Black => new Color(0, 0, 0);
        /// <summary>Opaque red.</summary>
        public static Color Red => new Color(1, 0, 0);
        /// <summary>Opaque green.</summary>
        public static Color Green => new Color(0, 1, 0);
        /// <summary>Opaque blue.</summary>
        public static Color Blue => new Color(0, 0, 1);

        /// <summary>
        /// A colour from hue (0..1 around the colour wheel), saturation and value, each 0..1.
        /// </summary>
        public static Color FromHsv(float hue, float saturation, float value, float alpha = 1f)
        {
            hue = (hue % 1f + 1f) % 1f * 6f;
            int sector = (int)MathF.Floor(hue);
            float f = hue - sector;
            float p = value * (1f - saturation);
            float q = value * (1f - saturation * f);
            float t = value * (1f - saturation * (1f - f));
            return sector switch
            {
                0 => new Color(value, t, p, alpha),
                1 => new Color(q, value, p, alpha),
                2 => new Color(p, value, t, alpha),
                3 => new Color(p, q, value, alpha),
                4 => new Color(t, p, value, alpha),
                _ => new Color(value, p, q, alpha),
            };
        }

        /// <summary>Blends from <paramref name="a"/> to <paramref name="b"/> (t from 0 to 1).</summary>
        public static Color Lerp(Color a, Color b, float t)
        {
            return new Color(a.R + (b.R - a.R) * t, a.G + (b.G - a.G) * t, a.B + (b.B - a.B) * t,
                             a.A + (b.A - a.A) * t);
        }

        /// <summary>The colour as (R, G, B, A).</summary>
        public Vector4 ToVector4() => new Vector4(R, G, B, A);

        /// <inheritdoc/>
        public bool Equals(Color other) => R == other.R && G == other.G && B == other.B && A == other.A;

        /// <inheritdoc/>
        public override bool Equals(object? obj) => obj is Color other && Equals(other);

        /// <inheritdoc/>
        public override int GetHashCode() => HashCode.Combine(R, G, B, A);

        /// <summary>The components, for messages.</summary>
        public override string ToString() => $"({R}, {G}, {B}, {A})";
    }
}
