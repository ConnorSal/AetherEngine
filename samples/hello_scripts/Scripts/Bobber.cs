using System;
using System.Numerics;
using AetherEngine;

namespace HelloScripts
{
    // Moves its game object up and down around where it started.
    public class Bobber : Script
    {
        [Tooltip("How far up and down it moves, in metres")]
        public float height = 0.25f;

        [Tooltip("Bobs per second")]
        public float frequency = 0.5f;

        // Where it started. Public (so it survives a hot reload) but hidden from the Inspector.
        [HideInInspector]
        public Vector3 origin;

        [HideInInspector]
        public bool hasOrigin;

        private float m_time;

        public override void OnCreate()
        {
            if (!hasOrigin)
            {
                origin = Transform.Position;
                hasOrigin = true;
            }
        }

        public override void OnUpdate(float dt)
        {
            m_time += dt;
            float offset = MathF.Sin(m_time * frequency * 2f * MathF.PI) * height;
            Transform.Position = origin + Vector3.UnitY * offset;
        }
    }
}
