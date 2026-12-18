using System.Numerics;
using AetherEngine;

namespace TestScripts
{
    // After a hot reload: 'label' and most other fields are gone, 'bonus' is new, the default of 'speed'
    // changed and OnUpdate moves up instead of along 'direction'.
    public class Mover : Script
    {
        public float speed = 10f;
        public int counter;
        public float bonus = 42f;
        public int created;
        public int updated;

        public override void OnCreate()
        {
            ++created;
        }

        public override void OnUpdate(float dt)
        {
            Transform.Position += new Vector3(0, speed * dt, 0);
            ++updated;
            ++counter;
        }
    }

    public class Spawner : Script
    {
    }
}
