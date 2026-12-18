using System;
using System.Collections.Generic;
using System.Numerics;
using AetherEngine;

namespace TestScripts
{
    public enum Mode : byte
    {
        Idle,
        Spin = 5,
        Fly,
    }

    // Every supported field kind, with defaults the tests check.
    public class Mover : Script
    {
        public float speed = 2.5f;
        public int counter;
        public bool active = true;
        public uint flags = 9;
        public string label = "hello";
        public Vector2 size = new Vector2(3, 4);
        public Vector3 direction = new Vector3(1, 0, 0);
        public Vector4 extra = new Vector4(1, 2, 3, 4);
        public Quaternion spin = Quaternion.Identity;
        public Color tint = new Color(1f, 0.5f, 0.25f, 1f);
        public Mode mode = Mode.Spin;
        public AssetRef mesh = "builtin/Cube";
        public GameObject target;
        public List<float> weights = new List<float> { 1, 2, 3 };
        public List<string> tags = new List<string> { "a", "b" };
        public List<Mode> modes = new List<Mode> { Mode.Fly };
        [Range(0, 10), Tooltip("Between zero and ten")]
        public float ranged = 5;
        [HideInInspector]
        public int hidden = 7;
        [NonSerialized]
        public int skipped = 3;
        public readonly int constant = 1;
        public int created;
        public int updated;

        public static int Destroyed;

        public override void OnCreate()
        {
            ++created;
            Log.Info($"Mover created on {GameObject.Name}");
        }

        public override void OnUpdate(float dt)
        {
            Transform.Position += direction * speed * dt;
            ++updated;
            ++counter;
            label = "updated";
        }

        public override void OnDestroy()
        {
            ++Destroyed;
        }
    }

    // Adds objects and scripts from OnCreate.
    public class Spawner : Script
    {
        public override void OnCreate()
        {
            GameObject child = GameObject.Create("Spawned", GameObject);
            Mover mover = child.AddScript<Mover>();
            mover.speed = 1;
            child.AddMeshRenderer().Mesh = "builtin/Sphere";
            child.Transform.Position = new Vector3(0, 5, 0);
            if (child.GetScript<Mover>() != mover || child.Transform.Parent != GameObject)
            {
                throw new InvalidOperationException("GetScript or Parent returned the wrong object");
            }
        }
    }

    // Throws in OnUpdate: logged once, then paused.
    public class Thrower : Script
    {
        public int calls;

        public override void OnUpdate(float dt)
        {
            ++calls;
            throw new InvalidOperationException("boom");
        }
    }

    // Uses the engine API from a worker thread, which must throw instead of touching the scene.
    public class ThreadChecker : Script
    {
        public bool threw;

        public override void OnCreate()
        {
            GameObject self = GameObject;
            System.Threading.Thread thread = new System.Threading.Thread(() =>
            {
                try
                {
                    _ = self.Name;
                }
                catch (InvalidOperationException)
                {
                    threw = true;
                }
            });
            thread.Start();
            thread.Join();
            Log.Info("Log works from any thread");
        }
    }
}
