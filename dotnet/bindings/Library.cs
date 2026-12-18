using Microsoft.Win32.SafeHandles;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The kind of catalog selected in a context.</summary>
public enum LibraryKind : uint
{
    Local,
    Remote,
    None
}

/// <summary>The state of the selected catalog's connection.</summary>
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

/// <summary>A copied snapshot of the selected catalog and its connectivity.</summary>
public sealed record LibraryStatus(LibraryKind Kind, LibraryConnection Connection, LibraryConnectionError Error,
    bool IsConfigured, string Endpoint, string ServerVersion);

/// <summary>An owned catalog identity. Remote identities retain the connection generation they were opened against.</summary>
public sealed class Library : SafeHandleZeroOrMinusOneIsInvalid
{
    private Library(nint value) : base(ownsHandle: true) => SetHandle(value);

    internal static Library Adopt(ref nint value)
    {
        var catalog = new Library(value);
        value = 0;
        return catalog;
    }

    protected override bool ReleaseHandle()
    {
        mc_library_destroy(ref handle);
        return true;
    }
}

public sealed unsafe partial class Context
{
    /// <summary>Opens the explicitly selected catalog as an independent owned handle.</summary>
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

    /// <summary>Inspect an existing local database without creating or migrating it.</summary>
    public Library OpenLocalLibraryReadOnly(string directory) => OpenLocalLibrary(directory, writable: false);

    /// <summary>
    /// Open or create a writable library in a Services.None context. Use SetLibrary to select it.
    /// The context keeps the writer until shutdown. Opening can migrate older databases.
    /// Reopening the same database returns another handle to that writer.
    /// Newer or unrecognized schemas and files with multiple hard links return Status.Unsupported.
    /// </summary>
    public Library OpenLocalLibraryWritable(string directory) => OpenLocalLibrary(directory, writable: true);

    private Library OpenLocalLibrary(string directory, bool writable)
    {
        var context = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(directory);
        var path = AllocateUtf8(directory);
        nint value = 0;
        try
        {
            ThrowIfFailed(writable
                ? mc_library_open_local_writable(context, path.Data, ref value)
                : mc_library_open_local_read_only(path.Data, ref value));
            return Library.Adopt(ref value);
        }
        finally
        {
            mc_library_destroy(ref value);
            Marshal.FreeCoTaskMem(path.Data);
        }
    }

    /// <summary>Sets an explicit catalog for later requests. A request-only context also accepts null.</summary>
    public void SetLibrary(Library? library)
    {
        using var borrowed = new LibraryBorrow(library);
        ThrowIfFailed(mc_context_set_library(DangerousGetHandle(), borrowed.Handle));
    }

    /// <summary>Selects a catalog configured by the runtime.</summary>
    public void SelectLibrary(LibraryKind kind) =>
        ThrowIfFailed(mc_context_select_library(DangerousGetHandle(), kind));

    /// <summary>Reconnects the saved remote catalog using the runtime's current settings.</summary>
    public void ReconnectRemoteLibrary() =>
        ThrowIfFailed(mc_context_reconnect_remote_library(DangerousGetHandle()));

    /// <summary>Reads the current catalog and connection status.</summary>
    public LibraryStatus GetLibraryStatus()
    {
        LibraryStatus? result = null;
        System.Runtime.ExceptionServices.ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_context_read_library_status(DangerousGetHandle(), (_, native) =>
        {
            try
            {
                result = new LibraryStatus(native->Kind, native->Connection, native->Error,
                    native->Configured != 0, Marshal.PtrToStringUTF8(native->Endpoint) ?? "", Marshal.PtrToStringUTF8(native->ServerVersion) ?? "");
            }
            catch (Exception error)
            {
                failure = System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(error);
            }
        }, 0));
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
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadLibraryStatus(nint data, NativeLibraryStatus* status);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_open_local_read_only(nint directory, ref nint library);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_open_local_writable(nint context, nint directory, ref nint library);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_reconnect_remote_library(nint context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_read_library_status(nint context, ReadLibraryStatus read, nint data);
}
