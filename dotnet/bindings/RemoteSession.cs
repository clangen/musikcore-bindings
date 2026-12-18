using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The current state of a remote connection.</summary>
public enum RemoteState : uint
{
    Disconnected,
    Connecting,
    Connected,
    AuthenticationFailed,
    IncompatibleVersion
}

/// <summary>Connection settings for a remote musikcube library.</summary>
public sealed class RemoteOptions(string host)
{
    /// <summary>The server hostname or address.</summary>
    public string Host { get; } = host;

    /// <summary>The server password, or an empty string for an open server.</summary>
    public string Password { get; init; } = string.Empty;

    /// <summary>The metadata port. Zero selects 7905.</summary>
    public ushort WebSocketPort { get; init; }

    /// <summary>The audio port. Zero selects 7906.</summary>
    public ushort AudioPort { get; init; }

    /// <summary>Use TLS for metadata requests.</summary>
    public bool UseWebSocketTls { get; init; }

    /// <summary>Use TLS for audio and artwork requests.</summary>
    public bool UseAudioTls { get; init; }

    /// <summary>Accept an untrusted HTTPS audio certificate while still checking its hostname.</summary>
    public bool AllowUntrustedAudioCertificate { get; init; }

    /// <summary>The maximum queued queries per connection. Zero selects the native default.</summary>
    public ulong MaxPendingQueries { get; init; }
}

/// <summary>Owns a remote connection. Use and dispose it on the creating context's owner thread.</summary>
public sealed class RemoteSession : IDisposable
{
    internal Context Context { get; }
    private nint handle;

    internal RemoteSession(Context context, nint handle)
    {
        Context = context;
        this.handle = handle;
    }

    /// <summary>The latest connection state.</summary>
    public RemoteState State => mc_remote_session_state(GetHandle());

    /// <summary>Connects asynchronously. Cancelling the task stops delivery and can leave the session connected.</summary>
    public Task<RemoteState> ConnectAsync(CancellationToken cancellationToken = default) =>
        Context.ConnectRemote(this, cancellationToken);

    /// <summary>Disconnects the session. Browsing views keep their filters while offline.</summary>
    public void Disconnect() => ThrowIfFailed(mc_remote_session_disconnect(GetHandle()));

    /// <summary>Registers an independent listener on the context dispatcher. Dispose the returned subscription to disconnect.</summary>
    public unsafe Subscription RegisterListener(Action<RemoteState> changed)
    {
        ArgumentNullException.ThrowIfNull(changed);
        var context = Context.DangerousGetHandle();
        var session = GetHandle();
        RemoteNotice callback = (_, value) =>
        {
            if (value->Type == 0)
            {
                var state = value->Payload;
                Context.RunObserver(() => changed(state));
            }
        };
        return Subscription.Create(callback, subscription =>
            mc_remote_session_register_listener(context, session, callback, 0, ref subscription.Handle));
    }

    /// <summary>Opens an independent view that follows reconnects to the same database.</summary>
    public Library OpenLibrary()
    {
        var session = GetHandle();
        nint library = 0;
        try
        {
            ThrowIfFailed(mc_remote_session_open_library(session, ref library));
            return Library.Adopt(ref library);
        }
        finally
        {
            mc_library_destroy(ref library);
        }
    }

    /// <summary>Disconnects and releases the session.</summary>
    public void Dispose()
    {
        Context.VerifyOwner();
        mc_remote_session_destroy(ref handle);
    }

    internal nint GetHandle()
    {
        Context.VerifyOwner();
        ObjectDisposedException.ThrowIf(handle == 0, this);
        return handle;
    }
}

public sealed unsafe partial class Context
{
    /// <summary>Creates a remote session without starting a connection or changing the selected library.</summary>
    public RemoteSession CreateRemoteSession(RemoteOptions options)
    {
        _ = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(options);
        ArgumentException.ThrowIfNullOrEmpty(options.Host);
        ArgumentNullException.ThrowIfNull(options.Password);
        var host = AllocateUtf8(options.Host);
        StringView password = default;
        nint session = 0;
        try
        {
            password = AllocateUtf8(options.Password);
            var native = new NativeRemoteOptions
            {
                Size = (uint)sizeof(NativeRemoteOptions),
                Host = host.Data,
                Password = password.Data,
                WebSocketPort = options.WebSocketPort,
                AudioPort = options.AudioPort,
                WebSocketTls = options.UseWebSocketTls ? (byte)1 : (byte)0,
                AudioTls = options.UseAudioTls ? (byte)1 : (byte)0,
                AllowUntrustedCertificate = options.AllowUntrustedAudioCertificate ? 1u : 0u,
                MaxPendingQueries = options.MaxPendingQueries
            };
            ThrowIfFailed(mc_remote_session_create(in native, ref session));
            var remote = new RemoteSession(this, session);
            session = 0;
            return remote;
        }
        finally
        {
            mc_remote_session_destroy(ref session);
            if (password.Data != 0)
            {
                Marshal.ZeroFreeCoTaskMemUTF8(password.Data);
            }

            Marshal.FreeCoTaskMem(host.Data);
        }
    }

    /// <summary>Switches to the runtime's local library.</summary>
    public void SelectLocalLibrary() => SelectLibrary(LibraryKind.Local);

    /// <summary>Selects a new browsing view of a connected session created by this context.</summary>
    public void SelectRemoteLibrary(RemoteSession session)
    {
        _ = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(session);
        if (session.Context != this)
        {
            throw new ArgumentException("The remote session belongs to another context.", nameof(session));
        }

        using var library = session.OpenLibrary();
        SetLibrary(library);
    }

    internal Task<RemoteState> ConnectRemote(RemoteSession session, CancellationToken token)
    {
        var context = DangerousGetHandle();
        var handle = session.GetHandle();
        delegate* unmanaged[Cdecl]<Status, RemoteState, nint, nint, void> callback = &CompleteConnection;
        return Submit<RemoteState>(token, (nint complete, nint data, out ulong id) =>
            mc_remote_session_connect_async(context, handle, complete, data, out id),
            (ref nint state) => (RemoteState)state, callbackAddress: (nint)callback);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CompleteConnection(Status status, RemoteState state, nint error, nint data) =>
        FinishRequest(status, (nint)state, error, data);
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeRemoteOptions
    {
        internal uint Size;
        internal nint Host;
        internal nint Password;
        internal ushort WebSocketPort;
        internal ushort AudioPort;
        internal byte WebSocketTls;
        internal byte AudioTls;
        internal uint AllowUntrustedCertificate;
        internal ulong MaxPendingQueries;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_remote_session_create(in NativeRemoteOptions options, ref nint session);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_remote_session_destroy(ref nint session);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern RemoteState mc_remote_session_state(nint session);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_remote_session_connect_async(
        nint context, nint session, nint completion, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_remote_session_disconnect(nint session);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void RemoteNotice(nint data, NativeEvent<RemoteState>* value);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_remote_session_register_listener(
        nint context, nint session, RemoteNotice callback, nint data, ref nint subscription);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_remote_session_open_library(nint session, ref nint library);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_select_library(nint context, LibraryKind kind);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_set_library(nint context, nint library);
}
