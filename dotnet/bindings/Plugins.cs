using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>Information about an installed plugin, including saved enablement. A skipped binary has empty Id, Name, and Version. Use Filename to re-enable it.</summary>
public sealed record PluginInfo(string Id, string Name, string Version, string Filename, bool Enabled);

/// <summary>A plugin setting and the editing constraints declared by its schema.</summary>
public sealed record PluginSetting(string Key, SettingValue Value, double Minimum, double Maximum,
    int Precision, IReadOnlyList<string> Choices, bool AllowEmpty);

public sealed unsafe partial class Context
{
    /// <summary>Lists installed plugins, including disabled plugins.</summary>
    public IReadOnlyList<PluginInfo> GetPlugins()
    {
        var context = DangerousGetHandle();
        var plugins = new List<PluginInfo>();
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_plugins_list(context, (_, native) =>
        {
            try
            {
                plugins.Add(new PluginInfo(Marshal.PtrToStringUTF8(native->Id) ?? "", Marshal.PtrToStringUTF8(native->Name) ?? "",
                    Marshal.PtrToStringUTF8(native->Version) ?? "", Marshal.PtrToStringUTF8(native->Filename) ?? "", native->Enabled != 0));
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
        var context = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(filename);
        var name = AllocateUtf8(filename);
        try
        {
            ThrowIfFailed(mc_plugin_set_enabled(context, name.Data, enabled ? (byte)1 : (byte)0));
        }
        finally
        {
            Marshal.FreeCoTaskMem(name.Data);
        }
    }

    /// <summary>Copies the settings schema for a plugin. A plugin without a schema reports Unsupported.</summary>
    public IReadOnlyList<PluginSetting> GetPluginSettings(string pluginId)
    {
        var context = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(pluginId);
        var id = AllocateUtf8(pluginId);
        try
        {
            var settings = new List<PluginSetting>();
            ExceptionDispatchInfo? failure = null;
            ThrowIfFailed(mc_plugin_read_settings(context, id.Data, (_, native) =>
            {
                try
                {
                    var choices = new string[checked((int)native->ChoiceCount)];
                    for (int i = 0; i < choices.Length; i++)
                    {
                        choices[i] = native->Choices[i].Decode() ?? "";
                    }

                    settings.Add(new PluginSetting(Marshal.PtrToStringUTF8(native->Key) ?? "", DecodeSetting(native->Value),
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

    /// <summary>Validates and persists a group of plugin settings together.</summary>
    public void SetPluginSettings(string pluginId, IReadOnlyDictionary<string, SettingValue> settings)
    {
        ArgumentException.ThrowIfNullOrEmpty(pluginId);
        ArgumentNullException.ThrowIfNull(settings);
        var entries = new NativeSettingEntry[settings.Count];
        var id = AllocateUtf8(pluginId);
        try
        {
            int i = 0;
            foreach (var (key, value) in settings)
            {
                entries[i].Key = AllocateUtf8(key).Data;
                entries[i].Value = EncodeSetting(value);
                ++i;
            }
            fixed (NativeSettingEntry* data = entries)
            {
                // Caller-supplied enumeration can dispose the context.
                ThrowIfFailed(mc_plugin_write_settings(DangerousGetHandle(), id.Data, data, (nuint)entries.Length));
            }
        }
        finally
        {
            foreach (var entry in entries)
            {
                FreeSetting(entry.Value);
                Marshal.FreeCoTaskMem(entry.Key);
            }
            Marshal.FreeCoTaskMem(id.Data);
        }
    }

    /// <summary>Asks a running plugin to apply its saved settings.</summary>
    public void ApplyPluginSettings(string pluginId)
    {
        var context = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(pluginId);
        var id = AllocateUtf8(pluginId);
        try { ThrowIfFailed(mc_plugin_apply_settings(context, id.Data)); }
        finally { Marshal.FreeCoTaskMem(id.Data); }
    }

    /// <summary>Validates and persists a setting declared by the plugin.</summary>
    public void SetPluginSetting(string pluginId, string key, SettingValue value)
    {
        var context = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(pluginId);
        ArgumentException.ThrowIfNullOrEmpty(key);
        var id = AllocateUtf8(pluginId);
        NativeSettingEntry entry = default;
        try
        {
            entry.Key = AllocateUtf8(key).Data;
            entry.Value = EncodeSetting(value);
            ThrowIfFailed(mc_plugin_write_setting(context, id.Data, in entry));
        }
        finally
        {
            FreeSetting(entry.Value);
            Marshal.FreeCoTaskMem(entry.Key);
            Marshal.FreeCoTaskMem(id.Data);
        }
    }
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePluginInfo
    {
        internal nint Id;
        internal nint Name;
        internal nint Version;
        internal nint Filename;
        internal byte Enabled;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePluginSetting
    {
        internal nint Key;
        internal NativeSetting Value;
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
    internal static extern Status mc_plugins_list(nint context, ReadPlugin read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_plugin_set_enabled(nint context, nint filename, byte enabled);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_plugin_read_settings(nint context, nint id, ReadPluginSetting read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_plugin_write_setting(nint context, nint id, in NativeSettingEntry entry);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_plugin_write_settings(nint context, nint id, NativeSettingEntry* entries, nuint count);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_plugin_apply_settings(nint context, nint id);
}
