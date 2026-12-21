using Microsoft.Win32.SafeHandles;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The kind of library selected in a context.</summary>
public enum LibraryKind : uint
{
    Local,
    Remote,
    None
}

/// <summary>The state of the selected library's connection.</summary>
public enum LibraryConnection : uint
{
    Disconnected,
    Connecting,
    Connected,
    AuthenticationFailed
}

/// <summary>The last failure reported for the selected connection.</summary>
public enum LibraryConnectionError : uint
{
    None,
    Failed,
    Closed,
    InvalidPassword,
    IncompatibleVersion
}

/// <summary>Supported library operations, independent of connectivity.</summary>
[Flags]
public enum LibraryCapabilities : uint
{
    None = 0,
    Read = 1 << 0,
    Write = 1 << 1,
    Index = 1 << 2,
    PlaylistEvents = 1 << 3,
    /// <summary>Evaluate predicates in the current browsing scope.</summary>
    TrackPredicates = 1 << 4,
    /// <summary>Read smart definitions and evaluate predicates. Saving also requires Write.</summary>
    SmartPlaylists = 1 << 5
}

/// <summary>A copied snapshot of a library and its connectivity.</summary>
public sealed record LibraryStatus(LibraryKind Kind, LibraryConnection Connection, LibraryConnectionError Error,
    bool IsConfigured, string Endpoint, string ServerVersion, LibraryCapabilities Capabilities, Guid? Uuid);

/// <summary>Choose whether to create or modify the local database.</summary>
public enum LibraryAccess : uint
{
    /// <summary>Inspect an existing database on first read.</summary>
    ReadOnly,
    /// <summary>Open or create a writable library and migrate older databases.</summary>
    ReadWrite
}

/// <summary>An owned view that retains its filters across reconnects to the same database.</summary>
public sealed class Library : SafeHandleZeroOrMinusOneIsInvalid
{
    private Library(nint value) : base(ownsHandle: true) => SetHandle(value);

    /// <summary>
    /// Open an independent view for use with any context. Read-write opens run synchronously
    /// and share a writer for the same file. Use Context.SetLibrary to select the view.
    /// </summary>
    public static Library OpenLocal(string directory, LibraryAccess access)
    {
        ArgumentException.ThrowIfNullOrEmpty(directory);
        var path = Context.AllocateUtf8(directory);
        nint value = 0;
        try
        {
            ThrowIfFailed(mc_library_open_local(path.Data, access, ref value));
            return Adopt(ref value);
        }
        finally
        {
            mc_library_destroy(ref value);
            Marshal.FreeCoTaskMem(path.Data);
        }
    }

    internal static Library Adopt(ref nint value)
    {
        var library = new Library(value);
        value = 0;
        return library;
    }

    /// <summary>Reads this view’s status without selecting it.</summary>
    public LibraryStatus GetStatus() => Context.ReadStatus(read => mc_library_read_status(this, read, 0));

    /// <summary>Returns whether both views share IDs, even if their filters differ.</summary>
    public bool SameLibrary(Library other)
    {
        ArgumentNullException.ThrowIfNull(other);
        return mc_library_is_same(this, other);
    }

    protected override bool ReleaseHandle()
    {
        mc_library_destroy(ref handle);
        return true;
    }
}

public sealed unsafe partial class Context
{
    /// <summary>Retains the selected library view, including its filters.</summary>
    public Library OpenSelectedLibrary()
    {
        var context = DangerousGetHandle();
        nint value = 0;
        try
        {
            ThrowIfFailed(mc_context_get_library(context, ref value));
            return Library.Adopt(ref value);
        }
        finally
        {
            mc_library_destroy(ref value);
        }
    }

    /// <summary>Sets an explicit library for later requests. A request-only context also accepts null.</summary>
    public void SetLibrary(Library? library)
    {
        using var borrowed = new LibraryBorrow(library);
        ThrowIfFailed(mc_context_set_library(DangerousGetHandle(), borrowed.Handle));
    }

    /// <summary>Selects a library configured by the runtime.</summary>
    public void SelectLibrary(LibraryKind kind) =>
        ThrowIfFailed(mc_context_select_library(DangerousGetHandle(), kind));

    /// <summary>Reconnects the saved remote library using the runtime's current settings.</summary>
    public void ReconnectRemoteLibrary() =>
        ThrowIfFailed(mc_context_reconnect_remote_library(DangerousGetHandle()));

    /// <summary>Reads the current library and connection status.</summary>
    public LibraryStatus GetLibraryStatus() =>
        ReadStatus(read => mc_context_read_library_status(DangerousGetHandle(), read, 0));

    internal static LibraryStatus ReadStatus(Func<ReadLibraryStatus, Status> read)
    {
        LibraryStatus? result = null;
        System.Runtime.ExceptionServices.ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(read((_, native) =>
        {
            try
            {
                result = new LibraryStatus(native->Kind, native->Connection, native->Error,
                    native->Configured != 0, Marshal.PtrToStringUTF8(native->Endpoint) ?? "", Marshal.PtrToStringUTF8(native->ServerVersion) ?? "",
                    native->Capabilities, Guid.TryParse(Marshal.PtrToStringUTF8(native->Uuid), out var uuid) ? uuid : null);
            }
            catch (Exception error)
            {
                failure = System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(error);
            }
        }));
        failure?.Throw();
        return result ?? throw new InvalidOperationException("musikcore did not return a library status.");
    }

    private readonly struct LibraryBorrow : IDisposable
    {
        private readonly Library? library;

        internal LibraryBorrow(Library? library)
        {
            this.library = library;
            bool added = false;
            library?.DangerousAddRef(ref added);
        }

        internal nint Handle => library?.DangerousGetHandle() ?? 0;

        public void Dispose() => library?.DangerousRelease();
    }
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeLibraryStatus
    {
        internal LibraryKind Kind;
        internal LibraryConnection Connection;
        internal LibraryConnectionError Error;
        internal byte Configured;
        internal nint Endpoint;
        internal nint ServerVersion;
        internal LibraryCapabilities Capabilities;
        internal nint Uuid;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadLibraryStatus(nint data, NativeLibraryStatus* status);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_open_local(nint directory, LibraryAccess access, ref nint library);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_reconnect_remote_library(nint context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    [return: MarshalAs(UnmanagedType.I1)]
    internal static extern bool mc_library_is_same(Musikcore.Library first, Musikcore.Library second);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_read_status(Musikcore.Library library, ReadLibraryStatus read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_read_library_status(nint context, ReadLibraryStatus read, nint data);
}
