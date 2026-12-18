using System;
using System.Runtime.CompilerServices;
using AetherEngine.Interop;

namespace AetherEngine
{
    /// <summary>A game object's Mesh Renderer: the mesh and its metallic-roughness material values.</summary>
    public readonly unsafe struct MeshRenderer
    {
        private readonly uint m_entity;

        internal MeshRenderer(uint entity)
        {
            m_entity = entity;
        }

        private byte* Data
        {
            get
            {
                Native.CheckMainThread();
                byte* data = (byte*)Native.Api.ComponentGet(m_entity, Native.Api.MeshRendererTypeId);
                if (data == null)
                {
                    throw new InvalidOperationException("The game object has no Mesh Renderer (or was destroyed).");
                }
                return data;
            }
        }

        /// <summary>The mesh: an imported mesh asset or <see cref="AssetRef.Cube"/>, <see cref="AssetRef.Sphere"/>, <see cref="AssetRef.Plane"/>.</summary>
        public AssetRef Mesh
        {
            get => Unsafe.ReadUnaligned<AssetRef>(Data + Native.Api.MeshRendererMeshOffset);
            set => Unsafe.WriteUnaligned(Data + Native.Api.MeshRendererMeshOffset, value);
        }

        /// <summary>The material asset. When set, its values are used instead of the inline values below.</summary>
        public AssetRef Material
        {
            get => Unsafe.ReadUnaligned<AssetRef>(Data + Native.Api.MeshRendererMaterialOffset);
            set => Unsafe.WriteUnaligned(Data + Native.Api.MeshRendererMaterialOffset, value);
        }

        /// <summary>The base colour (linear).</summary>
        public Color BaseColor
        {
            get => Unsafe.ReadUnaligned<Color>(Data + Native.Api.MeshRendererBaseColorOffset);
            set => Unsafe.WriteUnaligned(Data + Native.Api.MeshRendererBaseColorOffset, value);
        }

        /// <summary>0 for a dielectric, 1 for a metal.</summary>
        public float Metallic
        {
            get => *(float*)(Data + Native.Api.MeshRendererMetallicOffset);
            set => *(float*)(Data + Native.Api.MeshRendererMetallicOffset) = value;
        }

        /// <summary>0 for a mirror, 1 for fully rough.</summary>
        public float Roughness
        {
            get => *(float*)(Data + Native.Api.MeshRendererRoughnessOffset);
            set => *(float*)(Data + Native.Api.MeshRendererRoughnessOffset) = value;
        }
    }
}
