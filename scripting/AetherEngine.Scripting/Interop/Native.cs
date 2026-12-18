using System;
using System.Buffers;
using System.Text;

namespace AetherEngine.Interop
{
    /// <summary>The engine's function table and helpers to call it.</summary>
    internal static unsafe class Native
    {
        internal const uint InteropVersion = 2;

        internal static NativeApi Api;
        internal static int MainThreadId;
        internal static bool IsReady;

        /// <summary>Throws unless called on the engine's main thread (the scene API is main-thread only).</summary>
        internal static void CheckMainThread()
        {
            if (Environment.CurrentManagedThreadId != MainThreadId)
            {
                ThrowNotMainThread();
            }
        }

        private static void ThrowNotMainThread()
        {
            throw new InvalidOperationException(
                "The AetherEngine scene API can only be used from the main thread (Log works from any thread).");
        }

        internal static string ReadUtf8(byte* text, int length)
        {
            return length <= 0 || text == null ? string.Empty : Encoding.UTF8.GetString(text, length);
        }

        internal static string GetString(void* value, FieldKind kind)
        {
            byte* text;
            int length = Api.StringGet(value, (int)kind, &text);
            return ReadUtf8(text, length);
        }

        internal static void SetString(void* value, FieldKind kind, string? text)
        {
            Span<byte> scratch = stackalloc byte[256];
            using Utf8Text utf8 = new Utf8Text(text, scratch);
            fixed (byte* bytes = utf8.Bytes)
            {
                Api.StringSet(value, (int)kind, bytes, utf8.Bytes.Length);
            }
        }
    }

    /// <summary>
    /// A string encoded as UTF-8 into a caller-provided stack buffer when it fits, or a pooled array, so
    /// passing short strings to the engine does not allocate.
    /// </summary>
    internal ref struct Utf8Text
    {
        private byte[]? m_rented;
        public Span<byte> Bytes;

        public Utf8Text(string? text, Span<byte> scratch)
        {
            m_rented = null;
            text ??= string.Empty;
            int max = Encoding.UTF8.GetMaxByteCount(text.Length);
            Span<byte> buffer = scratch;
            if (max > scratch.Length)
            {
                m_rented = ArrayPool<byte>.Shared.Rent(max);
                buffer = m_rented;
            }
            int length = Encoding.UTF8.GetBytes(text, buffer);
            Bytes = buffer.Slice(0, length);
        }

        public void Dispose()
        {
            if (m_rented != null)
            {
                ArrayPool<byte>.Shared.Return(m_rented);
                m_rented = null;
            }
        }
    }

    /// <summary>Type IDs: 64-bit FNV-1a of the UTF-8 type name, the same function as aether::refl::TypeId.</summary>
    internal static class TypeIds
    {
        internal static ulong FromName(string name)
        {
            ulong hash = 0xcbf29ce484222325ul;
            foreach (byte b in Encoding.UTF8.GetBytes(name))
            {
                hash ^= b;
                hash *= 0x100000001b3ul;
            }
            return hash;
        }
    }
}
