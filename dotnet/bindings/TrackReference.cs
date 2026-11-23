using Microsoft.Win32.SafeHandles;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>An owned track identity scoped to the catalog that originally supplied it.</summary>
public sealed class TrackReference : SafeHandleZeroOrMinusOneIsInvalid
{
    private TrackReference(nint value) : base(ownsHandle: true) => SetHandle(value);

    /// <summary>The track's catalog-scoped ID.</summary>
    public long Id => mc_track_ref_get_id(this);

    /// <summary>Opens the original catalog independently of the current selection.</summary>
    public Library OpenLibrary()
    {
        nint value = 0;
        try
        {
            ThrowIfFailed(mc_track_ref_get_library(this, ref value));
            return Library.Adopt(ref value);
        }
        finally
        {
            mc_library_destroy(ref value);
        }
    }

    internal static TrackReference Adopt(ref nint value)
    {
        var track = new TrackReference(value);
        value = 0;
        return track;
    }

    protected override bool ReleaseHandle()
    {
        mc_track_ref_destroy(ref handle);
        return true;
    }
}

/// <summary>How to place a catalog track into playback.</summary>
public enum TrackAction : uint
{
    PlayNow = 1,
    Next,
    Append,
    Prepend
}

public sealed partial class Playback
{
    /// <summary>Returns the active track identity, or null when no track is active.</summary>
    public TrackReference? OpenCurrentTrack()
    {
        var playback = DangerousGetHandle();
        nint value = 0;
        try
        {
            var status = mc_playback_get_current_track(playback, ref value);
            if (status == Status.NotFound)
            {
                return null;
            }

            ThrowIfFailed(status);
            return TrackReference.Adopt(ref value);
        }
        finally
        {
            mc_track_ref_destroy(ref value);
        }
    }

    /// <summary>Plays or inserts a track in the context of its original catalog.</summary>
    public void UseTrack(TrackReference track, TrackAction action)
    {
        ArgumentNullException.ThrowIfNull(track);
        ThrowIfFailed(mc_playback_use_track(DangerousGetHandle(), track, action));
    }
}

public sealed unsafe partial class Context
{
    /// <summary>Reads a track's current metadata using its original catalog.</summary>
    public Task<TrackPage> ReadTrackAsync(TrackReference track, IReadOnlyList<TrackField>? fields = null,
        CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(track);
        return SubmitPage(fields, cancellationToken,
            (nint address, nuint count, nint callback, nint data, out ulong id) =>
                mc_track_ref_read_async(context, track, address, count, callback, data, out id));
    }

    /// <summary>Writes a rating from zero through five in the track's originating catalog.</summary>
    public Task SetTrackRatingAsync(TrackReference track, uint rating, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(track);
        delegate* unmanaged[Cdecl]<Status, nint, nint, void> callback = &CompleteRating;
        return Submit<bool>(cancellationToken, (nint complete, nint data, out ulong id) =>
            mc_track_set_rating_async(context, track, rating, complete, data, out id),
            (ref nint _) => true, callbackAddress: (nint)callback);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CompleteRating(Status status, nint error, nint data) =>
        FinishRequest(status, 0, error, data);
}

internal static unsafe partial class Interop
{
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern byte mc_track_result_starts_album(TrackResult result, nuint row);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ulong mc_track_result_get_album_duration(TrackResult result, nuint row);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_track_result_get_ref(TrackResult result, nuint row, ref nint track);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern long mc_track_ref_get_id(TrackReference track);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_track_ref_get_library(TrackReference track, ref nint library);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_track_ref_destroy(ref nint track);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_track_ref_read_async(
        nint context, TrackReference track, nint fields, nuint count, nint complete, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_track_set_rating_async(
        nint context, TrackReference track, uint rating, nint complete, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_get_current_track(nint playback, ref nint track);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_use_track(nint playback, TrackReference track, TrackAction action);
}
