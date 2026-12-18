using System;
using System.Collections.Generic;
using System.Numerics;
using AetherEngine;

namespace HelloScripts
{
    // Creates small spheres that circle this game object. The spheres exist only while the scene runs: they
    // are made in OnCreate and removed in OnDestroy (which also runs before a hot reload).
    public class Spawner : Script
    {
        [Range(1, 32)]
        public int count = 6;

        public float radius = 1.2f;

        public List<Color> colors = new List<Color>
        {
            new Color(1f, 0.3f, 0.2f),
            new Color(1f, 0.85f, 0.2f),
            new Color(0.3f, 0.9f, 0.4f),
            new Color(0.2f, 0.6f, 1f),
        };

        private readonly List<GameObject> m_spawned = new List<GameObject>();

        public override void OnCreate()
        {
            for (int i = 0; i < count; ++i)
            {
                GameObject orb = GameObject.Create($"Orb {i + 1}");
                orb.Transform.Scale = new Vector3(0.18f);
                MeshRenderer renderer = orb.AddMeshRenderer();
                renderer.Mesh = "builtin/Sphere";
                renderer.BaseColor = colors.Count > 0 ? colors[i % colors.Count] : Color.White;
                renderer.Roughness = 0.3f;

                Orbiter orbiter = orb.AddScript<Orbiter>();
                orbiter.center = GameObject;
                orbiter.radius = radius;
                orbiter.angle = i * 2f * MathF.PI / count;
                m_spawned.Add(orb);
            }
            Log.Info($"{GameObject.Name}: spawned {count} orbs");
        }

        public override void OnDestroy()
        {
            foreach (GameObject orb in m_spawned)
            {
                orb.Destroy();
            }
            m_spawned.Clear();
        }
    }

    // Circles another game object.
    public class Orbiter : Script
    {
        public GameObject center;
        public float radius = 1f;

        [Tooltip("Radians per second")]
        public float speed = 1.2f;

        public float angle;

        public override void OnUpdate(float dt)
        {
            if (!center.IsValid)
            {
                return;
            }
            angle += speed * dt;
            Vector3 offset = new Vector3(MathF.Cos(angle), 0.15f * MathF.Sin(3f * angle), MathF.Sin(angle)) * radius;
            Transform.Position = center.Transform.WorldPosition + offset;
        }
    }
}
