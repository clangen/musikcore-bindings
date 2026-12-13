using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The state of an independently owned URI player.</summary>
public enum PlayerState : uint
{
    Stopped,
    Buffering,
    Playing,
    Paused,
    Finished,
    Failed
}

/// <summary>URI playback state. Time values are in seconds, and volume ranges from zero to one.</summary>
public sealed record PlayerSnapshot(PlayerState State, double Position, double Duration, double Volume);

/// <summary>Plays file paths and provider URIs without requiring a catalog.</summary>
public sealed unsafe class Player : IDisposable
{
    private readonly Context context;
    private nint handle;

    internal Player(Context context, nint handle)
    {
        this.context = context;
        this.handle = handle;
    }

    /// <summary>Starts opening a path or URI. The snapshot reports an eventual open failure.</summary>
    public void Play(string uri)
    {
        var player = GetHandle();
        ArgumentException.ThrowIfNullOrEmpty(uri);
        var view = Context.AllocateUtf8(uri);
        try
        {
            ThrowIfFailed(mc_player_play_uri(player, view.Data));
        }
        finally
        {
            Marshal.FreeCoTaskMem(view.Data);
        }
    }

    /// <summary>Pauses the current stream.</summary>
    public void Pause() => ThrowIfFailed(mc_player_pause(GetHandle()));

    /// <summary>Resumes the current stream.</summary>
    public void Resume() => ThrowIfFailed(mc_player_resume(GetHandle()));

    /// <summary>Stops the current stream.</summary>
    public void Stop() => ThrowIfFailed(mc_player_stop(GetHandle()));

    /// <summary>Seeks to a nonnegative position in seconds and resumes playback.</summary>
    public void Seek(double seconds) => ThrowIfFailed(mc_player_seek(GetHandle(), seconds));

    /// <summary>Sets this player's normalized volume from zero to one.</summary>
    public void SetVolume(double volume) => ThrowIfFailed(mc_player_set_volume(GetHandle(), volume));

    /// <summary>Reads the latest transport snapshot. A nonpositive duration means unknown.</summary>
    public PlayerSnapshot GetSnapshot()
    {
        var value = new NativePlayerSnapshot { Size = (uint)sizeof(NativePlayerSnapshot) };
        ThrowIfFailed(mc_player_get_snapshot(GetHandle(), ref value));
        return new PlayerSnapshot(value.State, value.Position, value.Duration, value.Volume);
    }

    /// <summary>Registers an independent listener on the context dispatcher. Dispose the returned subscription to disconnect.</summary>
    public Subscription RegisterListener(Action<PlayerSnapshot> changed)
    {
        ArgumentNullException.ThrowIfNull(changed);
        var player = GetHandle();
        PlayerNotice callback = (_, value) =>
        {
            if (value->Type != 0)
            {
                return;
            }
            var snapshot = value->Payload;
            context.RunObserver(() => changed(new PlayerSnapshot(snapshot.State, snapshot.Position,
                snapshot.Duration, snapshot.Volume)));
        };
        return Subscription.Create(callback, subscription =>
            mc_player_register_listener(player, callback, 0, ref subscription.Handle));
    }

    /// <summary>Stops the player and releases its handle on the context owner thread.</summary>
    public void Dispose()
    {
        context.VerifyOwner();
        ThrowIfFailed(mc_player_destroy(ref handle));
    }

    private nint GetHandle()
    {
        _ = context.DangerousGetHandle();
        ObjectDisposedException.ThrowIf(handle == 0, this);
        return handle;
    }
}

public sealed unsafe partial class Context
{
    /// <summary>Creates an independent URI player. Requires plugin services.</summary>
    public Player CreatePlayer()
    {
        var context = DangerousGetHandle();
        nint handle = 0;
        try
        {
            ThrowIfFailed(mc_player_create(context, ref handle));
            var player = new Player(this, handle);
            handle = 0;
            return player;
        }
        finally
        {
            if (handle != 0)
            {
                _ = mc_player_destroy(ref handle);
            }
        }
    }
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePlayerSnapshot
    {
        internal uint Size;
        internal PlayerState State;
        internal double Position;
        internal double Duration;
        internal double Volume;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_create(nint context, ref nint player);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_play_uri(nint player, nint uri);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_pause(nint player);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_resume(nint player);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_stop(nint player);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_seek(nint player, double seconds);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_set_volume(nint player, double volume);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_get_snapshot(nint player, ref NativePlayerSnapshot snapshot);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void PlayerNotice(nint data, NativeEvent<NativePlayerSnapshot>* value);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_register_listener(nint player, PlayerNotice callback, nint data, ref nint subscription);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_player_destroy(ref nint player);
}
