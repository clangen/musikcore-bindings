using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

public enum PlaybackDestination : uint { Local, Remote }
public enum PlaybackAvailability : uint { Unavailable, Connecting, Ready }
public readonly record struct PlaybackStatus(PlaybackDestination Destination, PlaybackAvailability Availability, Status Result);

public sealed partial class Context
{
    /// <summary>Selects where existing and future playback handles send commands.</summary>
    public void ConfigurePlaybackDestination(PlaybackDestination destination, Library? server = null)
    {
        if (!Enum.IsDefined(destination) || (server != null && destination == PlaybackDestination.Local))
        {
            throw new ArgumentException("Only a remote destination accepts a server library.");
        }
        using var borrowed = new LibraryBorrow(server);
        ThrowIfFailed(mc_context_configure_playback_destination(DangerousGetHandle(), destination, borrowed.Handle));
    }
}

/// <summary>A command for the playback session's transport.</summary>
public enum PlaybackCommand : uint
{
    TogglePause = 1,
    Stop,
    Next,
    Previous,
    SeekBack,
    SeekForward,
    SeekBackProportional,
    SeekForwardProportional,
    VolumeUp,
    VolumeDown,
    ToggleMute,
    ToggleRepeat,
    ToggleShuffle,
    Pause = 16,
    Resume = 17
}

/// <summary>The transport's current state.</summary>
public enum PlaybackTransportState : uint
{
    Stopped = 1,
    Paused,
    Prepared,
    Playing
}

/// <summary>The current audio stream's state.</summary>
public enum StreamState : uint
{
    Stopped,
    Buffering,
    Buffered,
    Playing,
    AlmostDone,
    Finished,
    Destroyed,
    OpenFailed
}

/// <summary>The transport's repeat mode.</summary>
public enum RepeatMode : uint
{
    Off,
    Track,
    List
}

/// <summary>
/// Playback state at one instant. Position and duration are in seconds.
/// A nonpositive duration indicates an unknown length. Volume ranges from zero to one.
/// </summary>
public sealed record PlaybackState(
    PlaybackTransportState TransportState, double Position, double Duration, double Volume, bool Muted,
    StreamState Stream, RepeatMode Repeat, bool Shuffled, bool HasReplayGain);

public sealed unsafe partial class Context
{
    /// <summary>Opens an owned handle to the current playback session. Dispose it on this thread.</summary>
    public Playback OpenPlayback()
    {
        var context = DangerousGetHandle();
        var playback = new Playback(this);
        ThrowIfFailed(mc_context_get_playback(context, ref playback.Handle));
        return playback;
    }

    /// <summary>Selects an available output driver by name. Reload playback to apply it to the current stream.</summary>
    public void SelectOutputDriver(string name)
    {
        _ = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(name);
        var view = AllocateUtf8(name);
        try
        {
            ThrowIfFailed(mc_output_select_driver(view.Data));
        }
        finally
        {
            Marshal.FreeCoTaskMem(view.Data);
        }
    }
}

/// <summary>Accesses managed playback on its context's owner thread.</summary>
public sealed unsafe partial class Playback : IDisposable
{
    private readonly Context context;
    internal nint Handle;

    internal Playback(Context context) => this.context = context;

    /// <summary>Reads the selected destination and its availability.</summary>
    public PlaybackStatus GetStatus()
    {
        var native = new NativePlaybackStatus { Size = (uint)sizeof(NativePlaybackStatus) };
        ThrowIfFailed(mc_playback_get_status(DangerousGetHandle(), ref native));
        return new(native.Destination, native.Availability, native.Result);
    }

    /// <summary>Samples transport, stream, volume, and queue mode state.</summary>
    public PlaybackState GetState()
    {
        var native = new NativePlaybackState { Size = (uint)sizeof(NativePlaybackState) };
        ThrowIfFailed(mc_playback_get_state(DangerousGetHandle(), ref native));
        return new PlaybackState(native.TransportState, native.Position, native.Duration, native.Volume,
            native.Muted != 0, native.Stream, native.Repeat, native.Shuffled != 0, native.HasReplayGain != 0);
    }

    /// <summary>Copies metadata already loaded by playback, or returns null when no track is active.</summary>
    public TrackPage? GetCurrentTrackMetadata()
    {
        var playback = DangerousGetHandle();
        nint page = 0;
        try
        {
            var status = mc_playback_get_current_track_metadata(playback, ref page);
            if (status == Status.NotFound)
            {
                return null;
            }

            ThrowIfFailed(status);
            return Context.CopyPage(page);
        }
        finally
        {
            mc_track_page_destroy(ref page);
        }
    }

    private const PlaybackCommand SetPositionCommand = (PlaybackCommand)14;
    private const PlaybackCommand SetVolumeCommand = (PlaybackCommand)15;

    /// <summary>Applies a transport command that takes no argument.</summary>
    public void Control(PlaybackCommand command)
    {
        if (!Enum.IsDefined(command))
        {
            throw new ArgumentOutOfRangeException(nameof(command));
        }

        ApplyCommand(command, 0);
    }

    /// <summary>Seeks to a nonnegative position in the active track.</summary>
    public void Seek(TimeSpan position)
    {
        ArgumentOutOfRangeException.ThrowIfLessThan(position, TimeSpan.Zero);
        ApplyCommand(SetPositionCommand, position.TotalSeconds);
    }

    /// <summary>Sets the normalized playback volume from zero to one.</summary>
    public void SetVolume(double volume)
    {
        if (!double.IsFinite(volume) || volume is < 0 or > 1)
        {
            throw new ArgumentOutOfRangeException(nameof(volume), "Volume must be between zero and one.");
        }

        ApplyCommand(SetVolumeCommand, volume);
    }

    private void ApplyCommand(PlaybackCommand command, double value) =>
        ThrowIfFailed(mc_playback_control(DangerousGetHandle(), command, value));

    /// <summary>
    /// Replaces the queue with tracks from the currently selected catalog, then plays from the given index.
    /// Native playback retains the queue and the catalog after the call returns.
    /// </summary>
    public void PlayTracks(ReadOnlySpan<long> trackIds, int startIndex = 0)
    {
        using var result = context.CreateTrackList(trackIds);
        Play(result, startIndex);
    }

    /// <summary>Replaces the queue with a retained result and plays the track at the given index.</summary>
    public void Play(TrackList result, int startIndex = 0)
    {
        ArgumentNullException.ThrowIfNull(result);
        ArgumentOutOfRangeException.ThrowIfNegative(startIndex);
        ArgumentOutOfRangeException.ThrowIfGreaterThanOrEqual(startIndex, result.Count);
        ThrowIfFailed(mc_playback_play_result(DangerousGetHandle(), result, (nuint)startIndex));
    }

    /// <summary>Borrows the native playback handle until this instance or its context is disposed.</summary>
    public nint DangerousGetHandle()
    {
        _ = context.DangerousGetHandle();
        ObjectDisposedException.ThrowIf(Handle == 0, this);
        return Handle;
    }

    /// <summary>Releases the handle on the owner thread. The playback session keeps running.</summary>
    public void Dispose()
    {
        if (Handle != 0)
        {
            context.VerifyOwner();
            mc_playback_destroy(ref Handle);
            changedObserver.Release(context);
            queueObserver.Release(context);
        }
    }
}
