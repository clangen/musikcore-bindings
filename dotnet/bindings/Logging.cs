using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The severity of a native diagnostic.</summary>
public enum LogLevel : uint
{
    Verbose,
    Info,
    Warning,
    Error
}

/// <summary>A diagnostic copied from the native log.</summary>
public sealed record LogEntry(LogLevel Level, string Tag, string Message);

public sealed unsafe partial class Context
{
    private GCHandle logRoot;

    /// <summary>Queues a diagnostic for the native log.</summary>
    public void Log(LogLevel level, string tag, string message)
    {
        _ = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(tag);
        ArgumentNullException.ThrowIfNull(message);
        var category = AllocateUtf8(tag);
        StringView text = default;
        try
        {
            text = AllocateUtf8(message);
            ThrowIfFailed(mc_log_write(level, category, text));
        }
        finally
        {
            Marshal.FreeCoTaskMem(text.Data);
            Marshal.FreeCoTaskMem(category.Data);
        }
    }

    private nint RegisterLog(Action<LogEntry>? observer)
    {
        if (observer is null)
        {
            return 0;
        }

        logRoot = GCHandle.Alloc(new LogObserver(this, observer));
        return GCHandle.ToIntPtr(logRoot);
    }

    private void ReleaseLog()
    {
        if (logRoot.IsAllocated)
        {
            logRoot.Free();
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void DeliverLog(nint data, LogLevel level, StringView tag, StringView text)
    {
        var observer = (LogObserver)GCHandle.FromIntPtr(data).Target!;
        observer.Context.RunObserver(() =>
            observer.Handler(new LogEntry(level, tag.Decode() ?? "", text.Decode() ?? "")));
    }

    private sealed record LogObserver(Context Context, Action<LogEntry> Handler);
}

internal static unsafe partial class Interop
{
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_log_write(LogLevel level, StringView tag, StringView message);
}
