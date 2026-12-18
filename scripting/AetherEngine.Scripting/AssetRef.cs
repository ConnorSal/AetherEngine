using System;

namespace AetherEngine
{
    /// <summary>
    /// A reference to an asset by its ID. Until the asset importer (milestone 6) the ID is a name the engine
    /// registers, such as "builtin/Cube"; then it becomes the asset's stable GUID.
    /// </summary>
    public readonly struct AssetRef : IEquatable<AssetRef>
    {
        private readonly string? m_id;

        /// <summary>A reference to the asset with this ID.</summary>
        public AssetRef(string id)
        {
            m_id = id;
        }

        /// <summary>The asset ID, or an empty string for none.</summary>
        public string Id => m_id ?? string.Empty;

        /// <summary>True when an asset is set.</summary>
        public bool IsSet => !string.IsNullOrEmpty(m_id);

        /// <summary>Lets a string stand for an asset reference: <c>renderer.Mesh = "builtin/Sphere";</c></summary>
        public static implicit operator AssetRef(string id) => new AssetRef(id);

        /// <inheritdoc/>
        public bool Equals(AssetRef other) => Id == other.Id;

        /// <inheritdoc/>
        public override bool Equals(object? obj) => obj is AssetRef other && Equals(other);

        /// <inheritdoc/>
        public override int GetHashCode() => Id.GetHashCode(StringComparison.Ordinal);

        /// <summary>The ID.</summary>
        public override string ToString() => Id;
    }
}
