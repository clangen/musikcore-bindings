using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>Configuration for the local metadata and audio listeners.</summary>
public sealed record ServerConfiguration
{
    /// <summary>Enable the metadata WebSocket listener.</summary>
    public bool MetadataEnabled { get; init; }

    /// <summary>Enable the HTTP audio listener.</summary>
    public bool AudioEnabled { get; init; }

    /// <summary>Bind the listeners using IPv6.</summary>
    public bool UseIpv6 { get; init; }

    /// <summary>Transcode audio synchronously.</summary>
    public bool SynchronousTranscoding { get; init; }

    /// <summary>The metadata listener's TCP port.</summary>
    public ushort MetadataPort { get; init; } = 7905;

    /// <summary>The audio listener's TCP port.</summary>
    public ushort AudioPort { get; init; } = 7906;

    /// <summary>Maximum cached transcodes. Zero disables caching.</summary>
    public int CacheCount { get; init; } = 50;

    /// <summary>Maximum simultaneous transcodes. Zero disables transcoding.</summary>
    public int ActiveTranscodeLimit { get; init; } = 4;

    /// <summary>The server password. Treat the value as a credential.</summary>
    public string Password { get; init; } = string.Empty;

    /// <inheritdoc/>
    public override string ToString() => $"ServerConfiguration({MetadataPort}, {AudioPort})";
}

public sealed unsafe partial class Context
{
    /// <summary>Copies the local server plugin's configuration on the owner thread.</summary>
    public ServerConfiguration GetServerConfiguration()
    {
        _ = DangerousGetHandle();
        ServerConfiguration? result = null;
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_server_read_configuration((_, native) =>
        {
            try
            {
                result = new ServerConfiguration
                {
                    MetadataEnabled = native->MetadataEnabled != 0,
                    AudioEnabled = native->AudioEnabled != 0,
                    UseIpv6 = native->Ipv6 != 0,
                    SynchronousTranscoding = native->SynchronousTranscoding != 0,
                    MetadataPort = native->MetadataPort,
                    AudioPort = native->AudioPort,
                    CacheCount = native->CacheCount,
                    ActiveTranscodeLimit = native->ActiveTranscodeLimit,
                    Password = native->Password.Decode() ?? string.Empty
                };
            }
            catch (Exception error)
            {
                failure = ExceptionDispatchInfo.Capture(error);
            }
        }, 0));
        failure?.Throw();
        return result ?? throw new InvalidOperationException("musikcore did not return the server configuration.");
    }

    /// <summary>Persists the configuration and reloads the local server plugin.</summary>
    public void ConfigureServer(ServerConfiguration configuration)
    {
        _ = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(configuration);
        ArgumentNullException.ThrowIfNull(configuration.Password);
        var password = AllocateUtf8(configuration.Password);
        try
        {
            var native = new NativeServer
            {
                MetadataEnabled = configuration.MetadataEnabled ? (byte)1 : (byte)0,
                AudioEnabled = configuration.AudioEnabled ? (byte)1 : (byte)0,
                Ipv6 = configuration.UseIpv6 ? (byte)1 : (byte)0,
                SynchronousTranscoding = configuration.SynchronousTranscoding ? (byte)1 : (byte)0,
                MetadataPort = configuration.MetadataPort,
                AudioPort = configuration.AudioPort,
                CacheCount = configuration.CacheCount,
                ActiveTranscodeLimit = configuration.ActiveTranscodeLimit,
                Password = password
            };
            ThrowIfFailed(mc_server_configure(in native));
        }
        finally
        {
            Marshal.ZeroFreeCoTaskMemUTF8(password.Data);
        }
    }
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeServer
    {
        internal byte MetadataEnabled;
        internal byte AudioEnabled;
        internal byte Ipv6;
        internal byte SynchronousTranscoding;
        internal ushort MetadataPort;
        internal ushort AudioPort;
        internal int CacheCount;
        internal int ActiveTranscodeLimit;
        internal StringView Password;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadServer(nint data, NativeServer* settings);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_server_read_configuration(ReadServer read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_server_configure(in NativeServer settings);
}
