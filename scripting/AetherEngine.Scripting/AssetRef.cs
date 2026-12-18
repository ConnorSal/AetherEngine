using System;
using System.Globalization;
using System.Runtime.InteropServices;

namespace AetherEngine
{
    /// <summary>
    /// A reference to an asset by its stable 128-bit GUID, the same value the engine stores in components and
    /// scene files (32 hex digits). The default value refers to no asset.
    /// </summary>
    [StructLayout(LayoutKind.Sequential)]
    public readonly struct AssetRef : IEquatable<AssetRef>
    {
        // Same layout as the native AssetRef (aether/reflection/AssetRef.h): hi, then lo.
        private readonly ulong m_hi;
        private readonly ulong m_lo;

        /// <summary>A reference to the asset with this GUID.</summary>
        public AssetRef(ulong hi, ulong lo)
        {
            m_hi = hi;
            m_lo = lo;
        }

        /// <summary>The engine's cube mesh (1 unit wide).</summary>
        public static AssetRef Cube => new AssetRef(0, 0x101);

        /// <summary>The engine's sphere mesh (radius 0.5).</summary>
        public static AssetRef Sphere => new AssetRef(0, 0x102);

        /// <summary>The engine's plane mesh (1 unit square, facing +Y).</summary>
        public static AssetRef Plane => new AssetRef(0, 0x103);

        /// <summary>The upper 64 bits of the GUID.</summary>
        public ulong Hi => m_hi;

        /// <summary>The lower 64 bits of the GUID.</summary>
        public ulong Lo => m_lo;

        /// <summary>True when an asset is set.</summary>
        public bool IsSet => m_hi != 0 || m_lo != 0;

        /// <summary>
        /// Parses 32 hex digits (dashes allowed), or the name of a built-in asset ("builtin/Cube",
        /// "builtin/Sphere", "builtin/Plane"). An empty string gives the unset reference.
        /// </summary>
        public static bool TryParse(string? text, out AssetRef asset)
        {
            asset = default;
            if (string.IsNullOrEmpty(text))
            {
                return true;
            }
            switch (text)
            {
            case "builtin/Cube": asset = Cube; return true;
            case "builtin/Sphere": asset = Sphere; return true;
            case "builtin/Plane": asset = Plane; return true;
            }
            string digits = text.Replace("-", string.Empty, StringComparison.Ordinal);
            if (digits.Length != 32 ||
                !ulong.TryParse(digits.AsSpan(0, 16), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out ulong hi) ||
                !ulong.TryParse(digits.AsSpan(16, 16), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out ulong lo))
            {
                return false;
            }
            asset = new AssetRef(hi, lo);
            return true;
        }

        /// <summary>Like <see cref="TryParse"/>, but throws <see cref="FormatException"/> for bad text.</summary>
        public static AssetRef Parse(string? text)
        {
            if (!TryParse(text, out AssetRef asset))
            {
                throw new FormatException($"'{text}' is not an asset GUID (32 hex digits) or a built-in asset name.");
            }
            return asset;
        }

        /// <summary>
        /// Lets a GUID or a built-in name stand for an asset reference: <c>renderer.Mesh = "builtin/Sphere";</c>
        /// </summary>
        public static implicit operator AssetRef(string text) => Parse(text);

        /// <inheritdoc/>
        public bool Equals(AssetRef other) => m_hi == other.m_hi && m_lo == other.m_lo;

        /// <inheritdoc/>
        public override bool Equals(object? obj) => obj is AssetRef other && Equals(other);

        /// <inheritdoc/>
        public override int GetHashCode() => HashCode.Combine(m_hi, m_lo);

        /// <summary>Equality.</summary>
        public static bool operator ==(AssetRef a, AssetRef b) => a.Equals(b);

        /// <summary>Inequality.</summary>
        public static bool operator !=(AssetRef a, AssetRef b) => !a.Equals(b);

        /// <summary>The GUID as 32 lowercase hex digits, or an empty string when unset.</summary>
        public override string ToString() =>
            IsSet ? m_hi.ToString("x16", CultureInfo.InvariantCulture) + m_lo.ToString("x16", CultureInfo.InvariantCulture) : string.Empty;
    }
}
