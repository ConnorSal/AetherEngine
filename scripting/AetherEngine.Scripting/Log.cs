using System;
using AetherEngine.Interop;

namespace AetherEngine
{
    /// <summary>Writes to the engine log (the editor's Console, the terminal and the log file). Any thread.</summary>
    public static unsafe class Log
    {
        private enum Level
        {
            Trace = 0,
            Debug = 1,
            Info = 2,
            Warn = 3,
            Error = 4,
        }

        /// <summary>Detailed messages, hidden unless the log level is Debug or lower.</summary>
        public static void Debug(string message) => Write(Level.Debug, message);

        /// <summary>An informational message.</summary>
        public static void Info(string message) => Write(Level.Info, message);

        /// <summary>Something unexpected that did not stop the game.</summary>
        public static void Warning(string message) => Write(Level.Warn, message);

        /// <summary>Something failed.</summary>
        public static void Error(string message) => Write(Level.Error, message);

        private static void Write(Level level, string message)
        {
            if (!Native.IsReady)
            {
                Console.Error.WriteLine(message);
                return;
            }
            Span<byte> scratch = stackalloc byte[512];
            using Utf8Text utf8 = new Utf8Text(message, scratch);
            fixed (byte* bytes = utf8.Bytes)
            {
                Native.Api.Log((int)level, bytes, utf8.Bytes.Length);
            }
        }
    }
}
