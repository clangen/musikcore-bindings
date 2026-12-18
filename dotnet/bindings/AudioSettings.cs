using System.Runtime.CompilerServices;
using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>How playback transitions between tracks.</summary>
public enum OutputTransport : uint
{
    Gapless,
    Crossfade
}

/// <summary>An audio output device. Its ID is scoped to its driver.</summary>
public sealed record OutputDevice(string Id, string Name);

/// <summary>A copied snapshot of drivers, devices for the current driver, and transport settings.</summary>
public sealed record OutputConfiguration(IReadOnlyList<string> Drivers, string SelectedDriver,
    IReadOnlyList<OutputDevice> Devices, OutputDevice SelectedDevice, OutputTransport Transport);

/// <summary>The center frequency in Hz and gain in decibels for an equalizer band.</summary>
public readonly record struct EqualizerBand(uint Frequency, double Gain);

/// <summary>A snapshot of the equalizer, with bands in ascending frequency order.</summary>
public sealed record EqualizerState(bool Enabled, IReadOnlyList<EqualizerBand> Bands);

public sealed unsafe partial class Context
{
    /// <summary>The number of bands supported by the native equalizer.</summary>
    public const int EqualizerBandCount = 18;

    /// <summary>Applies the current output configuration.</summary>
    public void ReloadOutput()
    {
        var context = DangerousGetHandle();
        ThrowIfFailed(mc_output_reload(context));
    }

    /// <summary>Copies the output configuration on the context owner thread.</summary>
    public OutputConfiguration GetOutputConfiguration()
    {
        var context = DangerousGetHandle();
        OutputConfiguration? result = null;
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_output_read_configuration(context, (_, native) =>
        {
            try
            {
                var drivers = new string[checked((int)native->DriverCount)];
                for (int i = 0; i < drivers.Length; i++)
                {
                    drivers[i] = Marshal.PtrToStringUTF8(native->Drivers[i]) ?? string.Empty;
                }

                var devices = new OutputDevice[checked((int)native->DeviceCount)];
                for (int i = 0; i < devices.Length; i++)
                {
                    devices[i] = CopyDevice(native->Devices[i]);
                }

                result = new OutputConfiguration(Array.AsReadOnly(drivers), Marshal.PtrToStringUTF8(native->SelectedDriver) ?? "",
                    Array.AsReadOnly(devices), CopyDevice(native->SelectedDevice), native->Transport);
            }
            catch (Exception error)
            {
                failure = ExceptionDispatchInfo.Capture(error);
            }
        }, 0));
        failure?.Throw();
        return result ?? throw new InvalidOperationException("musikcore did not return an output configuration.");
    }

    /// <summary>Selects a device for the active driver. An empty device ID restores the driver default.</summary>
    public void SelectOutputDevice(string driver, string deviceId)
    {
        var context = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(driver);
        ArgumentNullException.ThrowIfNull(deviceId);
        var name = AllocateUtf8(driver);
        StringView device = default;
        try
        {
            device = AllocateUtf8(deviceId);
            ThrowIfFailed(mc_output_select_device(context, name.Data, device.Data));
        }
        finally
        {
            Marshal.FreeCoTaskMem(device.Data);
            Marshal.FreeCoTaskMem(name.Data);
        }
    }

    /// <summary>Sets the transport for the next output reload.</summary>
    public void SetOutputTransport(OutputTransport transport)
    {
        _ = DangerousGetHandle();
        ThrowIfFailed(mc_output_set_transport(transport));
    }

    /// <summary>Copies the current equalizer state. Throws if the runtime has no equalizer.</summary>
    public EqualizerState GetEqualizer()
    {
        var context = DangerousGetHandle();
        var native = new NativeEqualizer();
        ThrowIfFailed(mc_equalizer_get_state(context, ref native));
        var bands = new EqualizerBand[EqualizerBandCount];
        for (int i = 0; i < bands.Length; i++)
        {
            bands[i] = new EqualizerBand(native.Bands[i].Frequency, native.Bands[i].Gain);
        }

        return new EqualizerState(native.Enabled != 0, Array.AsReadOnly(bands));
    }

    /// <summary>Enables or disables the equalizer.</summary>
    public void SetEqualizerEnabled(bool enabled)
    {
        var context = DangerousGetHandle();
        ThrowIfFailed(mc_equalizer_set_enabled(context, enabled ? (byte)1 : (byte)0));
    }

    /// <summary>Applies 18 ordered gains in decibels. Each must be finite and within -20 to 20.</summary>
    public void SetEqualizerGains(ReadOnlySpan<double> gains)
    {
        var context = DangerousGetHandle();
        fixed (double* values = gains)
        {
            ThrowIfFailed(mc_equalizer_set_gains(context, values, (nuint)gains.Length));
        }
    }

    private static OutputDevice CopyDevice(NativeDevice device) =>
        new(Marshal.PtrToStringUTF8(device.Id) ?? string.Empty, Marshal.PtrToStringUTF8(device.Name) ?? string.Empty);
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeDevice
    {
        internal nint Id;
        internal nint Name;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeOutput
    {
        internal nint* Drivers;
        internal nuint DriverCount;
        internal nint SelectedDriver;
        internal NativeDevice* Devices;
        internal nuint DeviceCount;
        internal NativeDevice SelectedDevice;
        internal OutputTransport Transport;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadOutput(nint data, NativeOutput* output);

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeEqualizerBand
    {
        internal uint Frequency;
        internal double Gain;
    }

    [InlineArray(Context.EqualizerBandCount)]
    internal struct EqualizerBands
    {
        private NativeEqualizerBand first;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeEqualizer
    {
        internal byte Enabled;
        internal EqualizerBands Bands;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_output_read_configuration(nint context, ReadOutput read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_output_select_device(nint context, nint driver, nint device);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_output_set_transport(OutputTransport transport);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_equalizer_get_state(nint context, ref NativeEqualizer state);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_equalizer_set_enabled(nint context, byte enabled);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_equalizer_set_gains(nint context, double* gains, nuint count);
}
