using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The normalization mode for subsequently loaded tracks.</summary>
public enum ReplayGain : uint
{
    Disabled,
    Track,
    Album
}

/// <summary>Playback gain settings, including a preamp offset in decibels.</summary>
public readonly record struct GainSettings(double PreampDecibels, ReplayGain ReplayGain);

public sealed unsafe partial class Context
{
    /// <summary>Reads the current playback gain settings.</summary>
    public GainSettings GetGainSettings()
    {
        _ = DangerousGetHandle();
        ThrowIfFailed(mc_playback_get_gain_settings(out var native));
        return new GainSettings(native.Decibels, native.Mode);
    }

    /// <summary>Persists a preamp adjustment between -20 and 20 dB for later track loads.</summary>
    public void SetPreamp(double decibels)
    {
        _ = DangerousGetHandle();
        ThrowIfFailed(mc_playback_set_preamp(decibels));
    }

    /// <summary>Persists the normalization mode for later track loads.</summary>
    public void SetReplayGain(ReplayGain mode)
    {
        _ = DangerousGetHandle();
        ThrowIfFailed(mc_playback_set_replay_gain(mode));
    }
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeGain
    {
        internal double Decibels;
        internal ReplayGain Mode;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_get_gain_settings(out NativeGain settings);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_set_preamp(double decibels);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_set_replay_gain(ReplayGain mode);
}
