using AetherEngine.Interop;

namespace AetherEngine
{
    /// <summary>
    /// Base class for C# script components. Derive from it, add public fields (they are saved in the scene and
    /// shown in the Inspector) and override the lifecycle methods you need:
    /// <code>
    /// public class Rotator : Script
    /// {
    ///     public float degreesPerSecond = 90f;
    ///
    ///     public override void OnUpdate(float dt)
    ///     {
    ///         Transform.Rotate(Vector3.UnitY, Mathf.DegToRad(degreesPerSecond) * dt);
    ///     }
    /// }
    /// </code>
    /// The engine calls the lifecycle methods through this base class; nothing is looked up by name. Scripts
    /// need a public constructor without parameters; do the setup in <see cref="OnCreate"/> rather than in the
    /// constructor, which also runs once when the scripts load (to read the field defaults).
    /// </summary>
    public abstract class Script
    {
        /// <summary>The game object this script is attached to.</summary>
        public GameObject GameObject { get; private set; }

        /// <summary>The game object's Transform.</summary>
        public Transform Transform => m_transform ??= GameObject.Transform;

        private Transform? m_transform;

        /// <summary>Called once, after the component is added (or the scene starts) and its fields are set.</summary>
        public virtual void OnCreate() { }

        /// <summary>
        /// Called every frame with the frame time in seconds. If it throws, the error is logged and this
        /// script's updates pause until the scripts reload.
        /// </summary>
        public virtual void OnUpdate(float dt) { }

        /// <summary>
        /// Called once when the component or its game object was removed (at the start of the next frame, so
        /// the game object may already be gone), and before the scripts reload.
        /// </summary>
        public virtual void OnDestroy() { }

        /// <summary>The script of type T on the same game object, or null.</summary>
        public T? GetScript<T>() where T : Script => GameObject.GetScript<T>();

        /// <summary>The script type name and game object.</summary>
        public override string ToString() => $"{GetType().Name} on {GameObject}";

        internal ScriptType? ScriptType;
        internal int InstanceIndex = -1;
        internal bool Faulted;

        internal void Attach(GameObject gameObject, ScriptType type, int index)
        {
            GameObject = gameObject;
            m_transform = null;
            ScriptType = type;
            InstanceIndex = index;
        }

        internal void Detach()
        {
            InstanceIndex = -1;
            ScriptType = null;
        }
    }
}
