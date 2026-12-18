using System;

namespace AetherEngine
{
    /// <summary>The field is saved with the scene but not shown in the Inspector.</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class HideInInspectorAttribute : Attribute
    {
    }

    /// <summary>The Inspector shows a slider between <see cref="Min"/> and <see cref="Max"/>.</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class RangeAttribute : Attribute
    {
        /// <summary>The smallest value.</summary>
        public float Min { get; }

        /// <summary>The largest value.</summary>
        public float Max { get; }

        /// <summary>A slider from min to max.</summary>
        public RangeAttribute(float min, float max)
        {
            Min = min;
            Max = max;
        }
    }

    /// <summary>Text shown when the mouse rests on the field in the Inspector.</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class TooltipAttribute : Attribute
    {
        /// <summary>The tooltip.</summary>
        public string Text { get; }

        /// <summary>A tooltip for the field.</summary>
        public TooltipAttribute(string text)
        {
            Text = text;
        }
    }
}
