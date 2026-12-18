using System;
using System.Numerics;
using System.Runtime.CompilerServices;
using AetherEngine.Interop;

namespace AetherEngine
{
    /// <summary>
    /// A game object's position, rotation and scale relative to its parent (or the world for a root object).
    /// Reads and writes go straight to the engine's component data: no copies, no allocations.
    /// Conventions: right-handed, +Y up, -Z forward, angles in radians.
    /// <see cref="Script.Transform"/> is created once per script; <see cref="AetherEngine.GameObject.Transform"/>
    /// creates a small object on each call, so keep it in a field when you use it every frame.
    /// </summary>
    public sealed unsafe class Transform
    {
        private readonly uint m_entity;

        internal Transform(uint entity)
        {
            m_entity = entity;
        }

        /// <summary>The game object this Transform belongs to.</summary>
        public GameObject GameObject => new GameObject(m_entity);

        private byte* Data
        {
            [MethodImpl(MethodImplOptions.AggressiveInlining)]
            get
            {
                Native.CheckMainThread();
                byte* data = (byte*)Native.Api.TransformGet(m_entity);
                if (data == null)
                {
                    ThrowDestroyed();
                }
                return data;
            }
        }

        private static void ThrowDestroyed()
        {
            throw new InvalidOperationException("The game object was destroyed.");
        }

        /// <summary>Position relative to the parent.</summary>
        public Vector3 Position
        {
            get => Unsafe.ReadUnaligned<Vector3>(Data + Native.Api.TransformPositionOffset);
            set => Unsafe.WriteUnaligned(Data + Native.Api.TransformPositionOffset, value);
        }

        /// <summary>Rotation relative to the parent, a unit quaternion.</summary>
        public Quaternion Rotation
        {
            get => Unsafe.ReadUnaligned<Quaternion>(Data + Native.Api.TransformRotationOffset);
            set => Unsafe.WriteUnaligned(Data + Native.Api.TransformRotationOffset, value);
        }

        /// <summary>Scale relative to the parent.</summary>
        public Vector3 Scale
        {
            get => Unsafe.ReadUnaligned<Vector3>(Data + Native.Api.TransformScaleOffset);
            set => Unsafe.WriteUnaligned(Data + Native.Api.TransformScaleOffset, value);
        }

        /// <summary>Turns the object by <paramref name="radians"/> about <paramref name="axis"/> (in the parent's space).</summary>
        public void Rotate(Vector3 axis, float radians)
        {
            Quaternion delta = Quaternion.CreateFromAxisAngle(Vector3.Normalize(axis), radians);
            Rotation = Quaternion.Normalize(delta * Rotation);
        }

        /// <summary>Moves the object by <paramref name="offset"/> (in the parent's space).</summary>
        public void Translate(Vector3 offset)
        {
            Position += offset;
        }

        /// <summary>
        /// The object's matrix in the world, as 16 floats in column-major order (the engine's layout: column 3
        /// holds the position).
        /// </summary>
        public void GetWorldMatrix(Span<float> columnMajor)
        {
            if (columnMajor.Length < 16)
            {
                throw new ArgumentException("The span needs 16 floats.", nameof(columnMajor));
            }
            Native.CheckMainThread();
            fixed (float* values = columnMajor)
            {
                Native.Api.TransformGetWorldMatrix(m_entity, values);
            }
        }

        /// <summary>The position in the world.</summary>
        public Vector3 WorldPosition
        {
            get
            {
                float* m = stackalloc float[16];
                Native.CheckMainThread();
                Native.Api.TransformGetWorldMatrix(m_entity, m);
                return new Vector3(m[12], m[13], m[14]);
            }
        }

        /// <summary>The direction the object faces in the world (its -Z axis).</summary>
        public Vector3 Forward => -WorldAxis(2);

        /// <summary>The object's +X axis in the world.</summary>
        public Vector3 Right => WorldAxis(0);

        /// <summary>The object's +Y axis in the world.</summary>
        public Vector3 Up => WorldAxis(1);

        private Vector3 WorldAxis(int column)
        {
            float* m = stackalloc float[16];
            Native.CheckMainThread();
            Native.Api.TransformGetWorldMatrix(m_entity, m);
            Vector3 axis = new Vector3(m[column * 4], m[column * 4 + 1], m[column * 4 + 2]);
            float length = axis.Length();
            return length > 0 ? axis / length : Vector3.Zero;
        }

        /// <summary>The parent game object, or <see cref="GameObject.Null"/> for a root object.</summary>
        public GameObject Parent
        {
            get
            {
                Native.CheckMainThread();
                return new GameObject(Native.Api.EntityGetParent(m_entity));
            }
        }

        /// <summary>
        /// Makes <paramref name="parent"/> the parent (or none). With <paramref name="keepWorldTransform"/> the
        /// object stays where it is in the world. False when the parent is the object or one of its children.
        /// </summary>
        public bool SetParent(GameObject parent, bool keepWorldTransform = true)
        {
            Native.CheckMainThread();
            return Native.Api.EntitySetParent(m_entity, parent.Handle, keepWorldTransform ? 1 : 0) != 0;
        }
    }
}
