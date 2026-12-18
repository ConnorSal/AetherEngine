using AetherEngine;

namespace HelloScripts
{
    // Walks its Mesh Renderer's colour around the colour wheel.
    public class ColorCycler : Script
    {
        public float cyclesPerSecond = 0.15f;

        [Range(0, 1)]
        public float saturation = 0.75f;

        [Range(0, 1)]
        public float hue;

        public override void OnUpdate(float dt)
        {
            hue = (hue + cyclesPerSecond * dt) % 1f;
            if (GameObject.TryGetMeshRenderer(out MeshRenderer renderer))
            {
                renderer.BaseColor = Color.FromHsv(hue, saturation, 1f);
            }
        }
    }
}
