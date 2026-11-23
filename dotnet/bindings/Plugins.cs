using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>Information about an installed plugin, including whether it is enabled in preferences.</summary>
public sealed record PluginInfo(string Id, string Name, string Version, string Filename, bool Enabled);

/// <summary>A plugin setting and the editing constraints declared by its schema.</summary>
public sealed record PluginSetting(string Key, PreferenceValue Value, double Minimum, double Maximum,
    int Precision, IReadOnlyList<string> Choices, bool AllowEmpty);

public sealed unsafe partial class Context
{
    /// <summary>Lists installed plugins, including disabled plugins.</summary>
    public IReadOnlyList<PluginInfo> GetPlugins()
    {
        _ = DangerousGetHandle();
        var plugins = new List<PluginInfo>();
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_plugins_list((_, native) =>
        {
            try
            {
                plugins.Add(new PluginInfo(native->Id.Decode() ?? "", native->Name.Decode() ?? "",
                    native->Version.Decode() ?? "", native->Filename.Decode() ?? "", native->Enabled != 0));
            }
            catch (Exception error)
            {
                failure = ExceptionDispatchInfo.Capture(error);
            }
        }, 0));
        failure?.Throw();
        return plugins.AsReadOnly();
    }

    /// <summary>Persists the enabled state by installed filename. Existing instances remain valid.</summary>
    public void SetPluginEnabled(string filename, bool enabled)
    {
        _ = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(filename);
        var name = AllocateUtf8(filename);
        try
        {
            ThrowIfFailed(mc_plugin_set_enabled(name, enabled ? (byte)1 : (byte)0));
        }
        finally
        {
            Marshal.FreeCoTaskMem(name.Data);
        }
    }

    /// <summary>Copies the settings schema for a plugin. A plugin without a schema reports Unsupported.</summary>
    public IReadOnlyList<PluginSetting> GetPluginSettings(string pluginId)
    {
        _ = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(pluginId);
        var id = AllocateUtf8(pluginId);
        try
        {
            var settings = new List<PluginSetting>();
            ExceptionDispatchInfo? failure = null;
            ThrowIfFailed(mc_plugin_read_settings(id, (_, native) =>
            {
                try
                {
                    var choices = new string[checked((int)native->ChoiceCount)];
                    for (int i = 0; i < choices.Length; i++)
                    {
                        choices[i] = native->Choices[i].Decode() ?? "";
                    }

                    settings.Add(new PluginSetting(native->Key.Decode() ?? "", DecodePreference(native->Value),
                        native->Minimum, native->Maximum, native->Precision, Array.AsReadOnly(choices),
                        native->AllowEmpty != 0));
                }
                catch (Exception error)
                {
                    failure = ExceptionDispatchInfo.Capture(error);
                }
            }, 0));
            failure?.Throw();
            return settings.AsReadOnly();
        }
        finally
        {
            Marshal.FreeCoTaskMem(id.Data);
        }
    }

    /// <summary>Validates and persists a setting declared by the plugin.</summary>
    public void SetPluginSetting(string pluginId, string key, PreferenceValue value)
    {
        _ = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(pluginId);
        ArgumentException.ThrowIfNullOrEmpty(key);
        var id = AllocateUtf8(pluginId);
        NativePreferenceEntry entry = default;
        try
        {
            entry.Key = AllocateUtf8(key);
            entry.Value = EncodePreference(value);
            ThrowIfFailed(mc_plugin_write_setting(id, in entry));
        }
        finally
        {
            FreePreference(entry.Value);
            Marshal.FreeCoTaskMem(entry.Key.Data);
            Marshal.FreeCoTaskMem(id.Data);
        }
    }
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePluginInfo
    {
        internal StringView Id;
        internal StringView Name;
        internal StringView Version;
        internal StringView Filename;
        internal byte Enabled;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePluginSetting
    {
        internal StringView Key;
        internal NativePreference Value;
        internal double Minimum;
        internal double Maximum;
        internal int Precision;
        internal StringView* Choices;
        internal nuint ChoiceCount;
        internal byte AllowEmpty;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadPlugin(nint data, NativePluginInfo* plugin);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadPluginSetting(nint data, NativePluginSetting* setting);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_plugins_list(ReadPlugin read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_plugin_set_enabled(StringView filename, byte enabled);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_plugin_read_settings(StringView id, ReadPluginSetting read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_plugin_write_setting(StringView id, in NativePreferenceEntry entry);
}
