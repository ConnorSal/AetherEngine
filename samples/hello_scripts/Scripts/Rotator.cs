using System.Numerics;
using AetherEngine;

namespace HelloScripts
{
    public enum Axis
    {
        X,
        Y,
        Z,
    }

    // Turns its game object at a steady rate.
    public class Rotator : Script
    {
        [Range(-360, 360), Tooltip("Turn rate in degrees per second")]
        public float degreesPerSecond = 90f;

        public Axis axis = Axis.Y;

        public override void OnUpdate(float dt)
        {
            Vector3 direction = axis switch
            {
                Axis.X => Vector3.UnitX,
                Axis.Z => Vector3.UnitZ,
                _ => Vector3.UnitY,
            };
            Transform.Rotate(direction, Mathf.DegToRad(degreesPerSecond) * dt);
        }
    }
}
