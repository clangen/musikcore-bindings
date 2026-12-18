using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The current state of the local indexer.</summary>
public enum IndexerState : uint
{
    Idle,
    Indexing,
    Stopping,
    Stopped
}

/// <summary>The scope of a scan of the configured music folders.</summary>
public enum ScanMode : uint
{
    All,
    Local,
    Rebuild
}

public sealed unsafe partial class Context
{
    /// <summary>The local indexer's state, even when a remote library is selected.</summary>
    public IndexerState IndexerState
    {
        get
        {
            ThrowIfFailed(mc_indexer_get_state(DangerousGetHandle(), out var state));
            return state;
        }
    }

    /// <summary>Returns a managed snapshot of the configured local folders.</summary>
    public IReadOnlyList<string> GetMusicFolders()
    {
        var context = DangerousGetHandle();
        var result = new FolderSnapshot();
        var root = GCHandle.Alloc(result);
        try
        {
            ThrowIfFailed(mc_indexer_read_paths(context, &CopyFolders, GCHandle.ToIntPtr(root)));
            result.Error?.Throw();
            return result.Paths;
        }
        finally
        {
            root.Free();
        }
    }

    /// <summary>Adds a folder to the local indexer's configured paths.</summary>
    public void AddMusicFolder(string path) => ChangeMusicFolder(path, add: true);

    /// <summary>Removes a folder from the local indexer's configured paths.</summary>
    public void RemoveMusicFolder(string path) => ChangeMusicFolder(path, add: false);

    /// <summary>Queues a scan of the configured folders and returns before it completes.</summary>
    public void ScheduleScan(ScanMode mode = ScanMode.Local) =>
        ThrowIfFailed(mc_indexer_schedule(DangerousGetHandle(), mode));

    /// <summary>Requests cancellation of the current scan. Committed changes are retained.</summary>
    public void CancelScan() => ThrowIfFailed(mc_indexer_cancel(DangerousGetHandle()));

    private void ChangeMusicFolder(string path, bool add)
    {
        var context = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(path);
        var view = AllocateUtf8(path);
        try
        {
            ThrowIfFailed(add ? mc_indexer_add_path(context, view.Data) : mc_indexer_remove_path(context, view.Data));
        }
        finally
        {
            Marshal.FreeCoTaskMem(view.Data);
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CopyFolders(nint data, nint* paths, nuint count)
    {
        var result = (FolderSnapshot)GCHandle.FromIntPtr(data).Target!;
        try
        {
            var copied = new string[checked((int)count)];
            for (int i = 0; i < copied.Length; i++)
            {
                copied[i] = Marshal.PtrToStringUTF8(paths[i]) ?? string.Empty;
            }

            result.Paths = Array.AsReadOnly(copied);
        }
        catch (Exception error)
        {
            result.Error = System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(error);
        }
    }

    private sealed class FolderSnapshot
    {
        internal IReadOnlyList<string> Paths { get; set; } = [];
        internal System.Runtime.ExceptionServices.ExceptionDispatchInfo? Error { get; set; }
    }
}
