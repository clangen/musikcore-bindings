using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>Services selected when opening a context.</summary>
[Flags]
public enum Services : uint
{
    None = 0,
    Library = 1,
    Plugins = 2,
    Indexer = 4,
    Playback = 8,
    All = Library | Plugins | Indexer | Playback
}

/// <summary>Startup settings for a musikcore context.</summary>
public sealed record ContextOptions
{
    /// <summary>Indexing and playback automatically enable their prerequisites.</summary>
    public Services Services { get; init; } = Services.All;

    /// <summary>Open the local library without connecting to a saved remote server.</summary>
    public bool StartLocal { get; init; }

    /// <summary>Override the directory used for native plugin discovery.</summary>
    public string? PluginDirectory { get; init; }

    /// <summary>The default number of rows per page. Zero uses the native default.</summary>
    public int DefaultPageSize { get; init; }

    /// <summary>The maximum number of rows per page. Zero uses the native maximum.</summary>
    public int MaxPageSize { get; init; }

    /// <summary>The maximum number of fields per query. Zero uses the native maximum.</summary>
    public int MaxMetadataFields { get; init; }

    /// <summary>Enables native runtime logging.</summary>
    public bool EnableLogging { get; init; }

    /// <summary>Optional observer of copied diagnostics delivered during Dispatch.</summary>
    public Action<LogEntry>? LogObserver { get; init; }

    /// <summary>Reports a wake-hook failure on the signaling thread. Keep the handler thread-safe and nonblocking.</summary>
    public Action<Exception>? WakeFailureHandler { get; init; }
}

/// <summary>Owns the runtime on its creating thread. Dispose on that thread before exiting.</summary>
public sealed unsafe partial class Context : IDisposable
{
    [ThreadStatic]
    private static bool signaling;

    private readonly int owner = Environment.CurrentManagedThreadId;
    private readonly Action? signal;
    private readonly Action<Exception>? wakeFailureHandler;
    private Exception? lastWakeFailure;
    private GCHandle wakeRoot;
    private nint handle;

    /// <summary>
    /// Starts the selected services. The optional wake callback can run on native worker threads.
    /// Use it to schedule Dispatch on the owner thread. Keep the callback short and free of exceptions.
    /// </summary>
    public Context(ContextOptions? options = null, Action? wake = null)
    {
        NativeRuntime.VerifyLoaded();
        options ??= new ContextOptions();
        signal = wake;
        wakeFailureHandler = options.WakeFailureHandler;
        nint error = 0;

        try
        {
            if (wake is not null)
            {
                wakeRoot = GCHandle.Alloc(this);
            }

            var logData = RegisterLog(options.LogObserver);
            delegate* unmanaged[Cdecl]<nint, LogLevel, StringView, StringView, void> log = &DeliverLog;
            var directory = AllocateUtf8(options.PluginDirectory ?? "");
            try
            {
                var native = new Options
                {
                    Size = (uint)sizeof(Options),
                    AbiVersion = 3,
                    PluginDirectory = directory.Data,
                    Flags = (options.StartLocal ? 4u : 0) | (options.EnableLogging ? 2u : 0),
                    Wake = wake is null ? null : &Wake,
                    WakeData = wake is null ? 0 : GCHandle.ToIntPtr(wakeRoot),
                    DefaultLimit = options.DefaultPageSize,
                    MaxLimit = options.MaxPageSize,
                    MaxFields = options.MaxMetadataFields,
                    Log = logData == 0 ? 0 : (nint)log,
                    LogData = logData,
                    Services = options.Services
                };

                ThrowIfFailed(mc_context_create(in native, ref handle, ref error), error);
                if (options.Services == Services.None)
                {
                    ThrowIfFailed(mc_context_bind_dispatcher(handle));
                }
            }
            finally
            {
                Marshal.FreeCoTaskMem(directory.Data);
            }
        }
        catch
        {
            if (handle != 0)
            {
                mc_context_destroy(ref handle);
            }
            ReleaseLog();
            if (wakeRoot.IsAllocated)
            {
                wakeRoot.Free();
            }

            throw;
        }
        finally
        {
            if (error != 0)
            {
                mc_error_destroy(ref error);
            }
        }
    }

    /// <summary>The latest wake-hook failure, if any. The host can still call Dispatch manually.</summary>
    public Exception? LastWakeFailure => Volatile.Read(ref lastWakeFailure);

    /// <summary>The enabled services, including dependencies added during startup.</summary>
    public Services EnabledServices
    {
        get
        {
            ThrowIfFailed(mc_context_get_services(DangerousGetHandle(), out var services));
            return services;
        }
    }

    /// <summary>
    /// Borrows the native context for interoperating with the C API on the owner thread.
    /// The handle is valid until disposal. The caller must leave ownership with this instance.
    /// </summary>
    public nint DangerousGetHandle()
    {
        VerifyOwner();
        ObjectDisposedException.ThrowIf(handle == 0, this);
        return handle;
    }

    /// <summary>Delivers ready completions on the owner thread.</summary>
    public void Dispatch() => FinishDispatch(mc_context_dispatch(DangerousGetHandle()));

    /// <summary>
    /// Blocks on the owner thread until work arrives, then runs one dispatch pass.
    /// Check your exit condition after each pass. Never wait in a callback or while holding a lock it needs.
    /// </summary>
    public void WaitAndDispatch() => FinishDispatch(mc_context_wait_and_dispatch(DangerousGetHandle()));

    /// <summary>
    /// Runs the owner thread's dispatcher until a request completes. Other callbacks may run.
    /// Pass the original task returned by this context. Completed tasks are observed immediately.
    /// Propagates the task's error or cancellation. A failed dispatch does not cancel the task.
    /// </summary>
    public void Wait(Task task)
    {
        WaitForDelivery(task);
        task.GetAwaiter().GetResult();
    }

    /// <summary>Dispatches until the original request task completes and returns its result.</summary>
    public T Wait<T>(Task<T> task)
    {
        WaitForDelivery(task);
        return task.GetAwaiter().GetResult();
    }

    private void WaitForDelivery(Task task)
    {
        ArgumentNullException.ThrowIfNull(task);
        var context = DangerousGetHandle();
        if (!task.IsCompleted)
        {
            var request = pending.Find(candidate => ReferenceEquals(candidate.Task, task))
                ?? throw new ArgumentException("Expected a pending request from this context.", nameof(task));
            FinishDispatch(mc_request_wait(context, request.Id));
        }
    }

    private void FinishDispatch(Status status)
    {
        ThrowIfFailed(status);
        if (observerFailures.Count > 1)
        {
            var failures = observerFailures.Select(failure => failure.SourceException).ToArray();
            observerFailures.Clear();
            throw new AggregateException("Multiple musikcore observers failed during dispatch.", failures);
        }

        if (observerFailures.TryDequeue(out var failure))
        {
            failure.Throw();
        }
    }

    /// <summary>Shuts down the runtime and settles accepted work before releasing callback storage.</summary>
    public void Shutdown()
    {
        ThrowIfFailed(mc_context_shutdown(DangerousGetHandle()));
        ReleaseCallbacks();
    }

    /// <summary>Shuts down and releases the context on its owner thread.</summary>
    public void Dispose()
    {
        if (handle == 0)
        {
            return;
        }

        VerifyOwner();
        ThrowIfFailed(mc_context_destroy(ref handle));
        ReleaseCallbacks();
    }

    private void ReleaseCallbacks()
    {
        ReleaseLog();
        if (wakeRoot.IsAllocated)
        {
            wakeRoot.Free();
        }
    }

    internal void VerifyOwner()
    {
        if (signaling)
        {
            throw new MusikcoreException(Status.Busy, "A wake callback can only signal the host loop.");
        }
        if (Environment.CurrentManagedThreadId != owner)
        {
            throw new InvalidOperationException("Use the musikcore context on its creating thread.");
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void Wake(nint data) => ((Context)GCHandle.FromIntPtr(data).Target!).Signal();

    private void Signal()
    {
        var previous = signaling;
        signaling = true;
        try
        {
            signal?.Invoke();
        }
        catch (Exception failure)
        {
            Volatile.Write(ref lastWakeFailure, failure);
            try
            {
                wakeFailureHandler?.Invoke(failure);
            }
            catch (Exception handlerFailure)
            {
                Volatile.Write(ref lastWakeFailure, new AggregateException(failure, handlerFailure));
            }
        }
        finally
        {
            signaling = previous;
        }
    }
}
