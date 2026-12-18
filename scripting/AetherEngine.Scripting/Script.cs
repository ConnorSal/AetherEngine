namespace AetherEngine
{
    /// <summary>
    /// Base class for C# script components. The engine calls these methods explicitly through the
    /// binding layer; nothing is looked up by name through reflection. (Wired up in milestone 5.)
    /// </summary>
    public abstract class Script
    {
        /// <summary>Called once, after the component is added and its public fields are set.</summary>
        public virtual void OnCreate() { }

        /// <summary>Called every frame with the frame time in seconds.</summary>
        public virtual void OnUpdate(float dt) { }

        /// <summary>Called once, before the component is removed or its game object is destroyed.</summary>
        public virtual void OnDestroy() { }
    }
}
