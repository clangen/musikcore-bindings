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
    private const string ServerPluginId = "9fc897a3-dfd5-4524-a0fc-b02f46aea4a9";

    /// <summary>Copies the local server plugin's configuration on the owner thread.</summary>
    public ServerConfiguration GetServerConfiguration()
    {
        var values = GetPluginSettings(ServerPluginId).ToDictionary(setting => setting.Key, setting => setting.Value);
        return new ServerConfiguration
        {
            MetadataEnabled = ((SettingValue.Boolean)values["websocket_server_enabled"]).Value,
            AudioEnabled = ((SettingValue.Boolean)values["http_server_enabled"]).Value,
            UseIpv6 = ((SettingValue.Boolean)values["use_ipv6"]).Value,
            SynchronousTranscoding = ((SettingValue.Boolean)values["transcoder_synchronous"]).Value,
            MetadataPort = checked((ushort)((SettingValue.Integer)values["websocket_server_port"]).Value),
            AudioPort = checked((ushort)((SettingValue.Integer)values["http_server_port"]).Value),
            CacheCount = ((SettingValue.Integer)values["transcoder_cache_count"]).Value,
            ActiveTranscodeLimit = ((SettingValue.Integer)values["transcoder_max_active_count"]).Value,
            Password = ((SettingValue.Text)values["password"]).Value,
        };
    }

    /// <summary>Persists the configuration and reloads the local server plugin.</summary>
    public void ConfigureServer(ServerConfiguration configuration)
    {
        ArgumentNullException.ThrowIfNull(configuration);
        ArgumentNullException.ThrowIfNull(configuration.Password);
        SetPluginSettings(ServerPluginId, new Dictionary<string, SettingValue>
        {
            ["websocket_server_enabled"] = new SettingValue.Boolean(configuration.MetadataEnabled),
            ["http_server_enabled"] = new SettingValue.Boolean(configuration.AudioEnabled),
            ["use_ipv6"] = new SettingValue.Boolean(configuration.UseIpv6),
            ["transcoder_synchronous"] = new SettingValue.Boolean(configuration.SynchronousTranscoding),
            ["websocket_server_port"] = new SettingValue.Integer(configuration.MetadataPort),
            ["http_server_port"] = new SettingValue.Integer(configuration.AudioPort),
            ["transcoder_cache_count"] = new SettingValue.Integer(configuration.CacheCount),
            ["transcoder_max_active_count"] = new SettingValue.Integer(configuration.ActiveTranscodeLimit),
            ["password"] = new SettingValue.Text(configuration.Password),
        });
        ApplyPluginSettings(ServerPluginId);
    }
}
