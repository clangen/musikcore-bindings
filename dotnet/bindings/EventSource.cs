using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>A typed synchronous event source. Create, publish, subscribe, and dispose on one thread.</summary>
public sealed class EventSource<T> : IDisposable
{
    private static readonly EventNotice Deliver = Receive;
    private readonly int owner = Environment.CurrentManagedThreadId;
    private nint source;
    private int publishing;

    /// <summary>Creates an event source without a musikcore context.</summary>
    public EventSource()
    {
        NativeRuntime.VerifyLoaded();
        ThrowIfFailed(mc_event_source_create(ref source));
    }

    /// <summary>Registers a callback in delivery order. The returned subscription disconnects when disposed.</summary>
    public Subscription Subscribe(Action<T> callback)
    {
        VerifyOwner();
        ObjectDisposedException.ThrowIf(source == 0, this);
        ArgumentNullException.ThrowIfNull(callback);
        var subscription = new Subscription(owner, callback);
        try
        {
            ThrowIfFailed(mc_event_source_subscribe(source, Deliver, subscription.Data, ref subscription.Handle));
            return subscription;
        }
        catch
        {
            subscription.Dispose();
            throw;
        }
    }

    /// <summary>
    /// Delivers synchronously in registration order. Exceptions reach the publisher after native delivery returns.
    /// Subscribers can disconnect themselves and publish again.
    /// </summary>
    public void Publish(T value)
    {
        VerifyOwner();
        ObjectDisposedException.ThrowIf(source == 0, this);
        var item = new Delivery(value);
        var root = GCHandle.Alloc(item);
        publishing++;
        try
        {
            ThrowIfFailed(mc_event_source_publish(source, GCHandle.ToIntPtr(root)));
            item.Failure?.Throw();
        }
        finally
        {
            publishing--;
            root.Free();
        }
    }

    /// <summary>Closes the source. Subscriptions can still be disposed separately.</summary>
    public void Dispose()
    {
        VerifyOwner();
        if (publishing != 0)
        {
            throw new InvalidOperationException("The event source cannot close during delivery.");
        }

        mc_event_source_destroy(ref source);
    }

    private void VerifyOwner()
    {
        if (Environment.CurrentManagedThreadId != owner)
        {
            throw new InvalidOperationException("Use the event source on its creating thread.");
        }
    }

    private static void Receive(nint data, nint argument)
    {
        var callback = (Action<T>)GCHandle.FromIntPtr(data).Target!;
        var item = (Delivery)GCHandle.FromIntPtr(argument).Target!;
        try
        {
            callback(item.Value);
        }
        catch (Exception error)
        {
            item.Failure ??= ExceptionDispatchInfo.Capture(error);
        }
    }

    private sealed class Delivery(T value)
    {
        internal T Value { get; } = value;
        internal ExceptionDispatchInfo? Failure { get; set; }
    }
}

/// <summary>An independent callback registration. Dispose it to stop receiving events.</summary>
public sealed class Subscription : IDisposable
{
    private readonly int owner;
    private GCHandle callback;
    internal nint Handle;

    internal Subscription(int owner, Delegate callback)
    {
        this.owner = owner;
        this.callback = GCHandle.Alloc(callback);
    }

    internal static Subscription Create(Delegate callback, Func<Subscription, Status> register)
    {
        var subscription = new Subscription(Environment.CurrentManagedThreadId, callback);
        try
        {
            ThrowIfFailed(register(subscription));
            return subscription;
        }
        catch
        {
            subscription.Dispose();
            throw;
        }
    }

    internal nint Data => GCHandle.ToIntPtr(callback);

    /// <summary>Disconnects on the creating thread. It is safe to disconnect from a subscriber callback.</summary>
    public void Dispose()
    {
        if (Environment.CurrentManagedThreadId != owner)
        {
            throw new InvalidOperationException("Dispose the subscription on its creating thread.");
        }

        mc_unregister_listener(ref Handle);
        if (callback.IsAllocated)
        {
            callback.Free();
        }
    }
}

internal static unsafe partial class Interop
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void EventNotice(nint data, nint payload);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_event_source_create(ref nint source);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_event_source_destroy(ref nint source);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_event_source_subscribe(
        nint source, EventNotice callback, nint data, ref nint subscription);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_event_source_publish(nint source, nint payload);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_unregister_listener(ref nint subscription);
}
