using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.MusikcoreException;

namespace Musikcore;

public sealed unsafe partial class Context
{
    private readonly List<PendingRequest> pending = [];

    private delegate Status Submission(nint callback, nint data, out ulong id);
    private delegate T ReadPayload<T>(ref nint payload);
    private delegate void ReleasePayload(ref nint payload);

    private Task<T> Submit<T>(CancellationToken token, Submission submit, ReadPayload<T> read,
        ReleasePayload? release = null, nint callbackAddress = 0)
    {
        if (token.IsCancellationRequested)
        {
            return Task.FromCanceled<T>(token);
        }

        var request = new PendingRequest<T>(this, token, read, release);
        var root = GCHandle.Alloc(request);
        ulong id;
        try
        {
            pending.Add(request);
            if (token.CanBeCanceled)
            {
                request.Registration = token.Register(request.Cancel);
            }

            delegate* unmanaged[Cdecl]<Status, nint, nint, nint, void> callback = &CompleteRequest;
            ThrowIfFailed(submit(callbackAddress == 0 ? (nint)callback : callbackAddress,
                GCHandle.ToIntPtr(root), out id));
        }
        catch (Exception error)
        {
            pending.Remove(request);
            request.Registration.Dispose();
            root.Free();
            request.Fail(error);
            return request.Task;
        }

        // A token can fire before native submission returns the request ID.
        Interlocked.Exchange(ref request.Id, id);
        if (token.IsCancellationRequested)
        {
            request.Cancel();
        }
        return request.Task;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CompleteRequest(Status status, nint payload, nint error, nint data) =>
        FinishRequest(status, payload, error, data);

    private static void FinishRequest(Status status, nint payload, nint error, nint data)
    {
        var root = GCHandle.FromIntPtr(data);
        var request = (PendingRequest)root.Target!;
        try
        {
            request.Owner.pending.Remove(request);
            request.Registration.Dispose();
            request.Complete(status, payload, error);
        }
        catch (Exception exception)
        {
            request.Fail(exception);
        }
        finally
        {
            root.Free();
        }
    }

    private abstract class PendingRequest(Context owner, CancellationToken token)
    {
        internal Context Owner { get; } = owner;
        internal CancellationToken Token { get; } = token;
        internal CancellationTokenRegistration Registration;
        internal ulong Id;
        internal abstract Task Task { get; }

        // Native cancellation wakes a blocked dispatcher. Completion disposes
        // the registration before the owning context can release its handle.
        internal void Cancel()
        {
            var id = Volatile.Read(ref Id);
            if (id != 0)
            {
                _ = Interop.mc_request_cancel(Owner.handle, id);
            }
        }

        internal abstract void Complete(Status status, nint payload, nint error);
        internal abstract void Fail(Exception error);
    }

    private sealed class PendingRequest<T>(
        Context owner, CancellationToken token, ReadPayload<T> read, ReleasePayload? release)
        : PendingRequest(owner, token)
    {
        private readonly TaskCompletionSource<T> completion = new(TaskCreationOptions.RunContinuationsAsynchronously);

        internal override Task<T> Task => completion.Task;

        internal override void Complete(Status status, nint payload, nint error)
        {
            T result;
            try
            {
                if (status == Status.Cancelled && Token.IsCancellationRequested)
                {
                    completion.SetCanceled(Token);
                    return;
                }

                ThrowIfFailed(status, error);
                result = read(ref payload);
            }
            finally
            {
                if (payload != 0)
                {
                    release?.Invoke(ref payload);
                }
            }

            completion.SetResult(result);
        }

        internal override void Fail(Exception error) => completion.TrySetException(error);
    }
}
