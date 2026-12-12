using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The setting store to read or update.</summary>
public enum SettingScope : uint
{
    Settings,
    Session
}

/// <summary>A value stored in a musikcore setting or plugin setting.</summary>
public abstract record SettingValue
{
    private SettingValue()
    {
    }

    /// <summary>A Boolean setting.</summary>
    public sealed record Boolean(bool Value) : SettingValue;

    /// <summary>A signed 32-bit integer setting.</summary>
    public sealed record Integer(int Value) : SettingValue;

    /// <summary>A finite numeric setting.</summary>
    public sealed record Number(double Value) : SettingValue;

    /// <summary>A Unicode text setting.</summary>
    public sealed record Text(string Value) : SettingValue;
}

/// <summary>A setting key with the value type used by the native store.</summary>
public sealed class SettingKey<T>
{
    internal SettingKey(string name, Func<T, SettingValue> encode, Func<SettingValue, T> decode)
    {
        Name = name;
        Encode = encode;
        Decode = decode;
    }

    /// <summary>The name used in the native store.</summary>
    public string Name { get; }

    internal Func<T, SettingValue> Encode { get; }
    internal Func<SettingValue, T> Decode { get; }
}

public sealed unsafe partial class Context
{
    /// <summary>Reads a setting using its declared value type.</summary>
    public T GetSetting<T>(SettingScope scope, SettingKey<T> key, T fallback)
    {
        ArgumentNullException.ThrowIfNull(key);
        return key.Decode(GetCustomSetting(scope, key.Name, key.Encode(fallback)));
    }

    /// <summary>Updates a setting using its declared value type.</summary>
    public void SetSetting<T>(SettingScope scope, SettingKey<T> key, T value)
    {
        ArgumentNullException.ThrowIfNull(key);
        SetCustomSettings(scope, [new(key.Name, key.Encode(value))]);
    }

    /// <summary>Opens an app-owned store. Save changes before disposing the last handle.</summary>
    public SettingsStore OpenSettings(string name)
    {
        _ = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(name);
        if (name.Contains('\0')) throw new ArgumentException("The name contains a NUL character.", nameof(name));
        ThrowIfFailed(mc_settings_open_named(name, out var store));
        return new SettingsStore(store);
    }

    /// <summary>Opens the application or session store.</summary>
    public SettingsStore OpenSettings(SettingScope scope)
    {
        _ = DangerousGetHandle();
        ThrowIfFailed(mc_settings_open(scope, out var store));
        return new SettingsStore(store);
    }

    public SettingValue GetCustomSetting(SettingScope scope, string key, SettingValue fallback)
    {
        using var store = OpenSettings(scope);
        return store.GetCustomSetting(key, fallback);
    }

    public void SetCustomSettings(SettingScope scope, IEnumerable<KeyValuePair<string, SettingValue>> values)
    {
        using var store = OpenSettings(scope);
        store.SetCustomSettings(values);
    }

    public void SaveSettings(SettingScope scope)
    {
        using var store = OpenSettings(scope);
        store.SaveSettings();
    }

    public IReadOnlyList<string> GetSettingKeys(SettingScope scope)
    {
        using var store = OpenSettings(scope);
        return store.GetSettingKeys();
    }

    internal static SettingValue DecodeSetting(NativeSetting value) => value.Type switch
    {
        SettingType.Boolean => new SettingValue.Boolean(value.Data.Boolean != 0),
        SettingType.Integer => new SettingValue.Integer(value.Data.Integer),
        SettingType.Number => new SettingValue.Number(value.Data.Number),
        SettingType.Text => new SettingValue.Text(value.Data.Text.Decode() ?? ""),
        _ => throw new MusikcoreException(Status.Unsupported, "Unknown native setting value type.")
    };

    internal static NativeSetting EncodeSetting(SettingValue value) => value switch
    {
        SettingValue.Boolean flag => new(SettingType.Boolean, new NativeSettingData { Boolean = flag.Value ? (byte)1 : (byte)0 }),
        SettingValue.Integer integer => new(SettingType.Integer, new NativeSettingData { Integer = integer.Value }),
        SettingValue.Number number => new(SettingType.Number, new NativeSettingData { Number = number.Value }),
        SettingValue.Text text => new(SettingType.Text, new NativeSettingData { Text = AllocateUtf8(text.Value) }),
        _ => throw new ArgumentNullException(nameof(value))
    };

    internal static void FreeSetting(NativeSetting value)
    {
        if (value.Type == SettingType.Text)
        {
            Marshal.FreeCoTaskMem(value.Data.Text.Data);
        }
    }
}

/// <summary>A settings store. Call SaveSettings to persist edits.</summary>
public sealed unsafe class SettingsStore : SafeHandle
{
    internal SettingsStore(nint store) : base(0, true) => SetHandle(store);
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        mc_settings_close(ref handle);
        return true;
    }

    /// <summary>
    /// Reads a stored value using the supplied fallback's type. Missing or incompatible values use the fallback.
    /// </summary>
    public SettingValue GetCustomSetting(string key, SettingValue fallback)
    {
        ArgumentException.ThrowIfNullOrEmpty(key);
        ArgumentNullException.ThrowIfNull(fallback);
        var name = Context.AllocateUtf8(key);
        NativeSetting value = default;
        try
        {
            value = Context.EncodeSetting(fallback);
            SettingValue? result = null;
            ExceptionDispatchInfo? failure = null;
            ThrowIfFailed(mc_settings_store_read(this, name.Data, in value, (_, native) =>
            {
                try
                {
                    result = Context.DecodeSetting(*native);
                }
                catch (Exception error)
                {
                    failure = ExceptionDispatchInfo.Capture(error);
                }
            }, 0));
            failure?.Throw();
            return result ?? throw new InvalidOperationException("musikcore did not return a setting.");
        }
        finally
        {
            Context.FreeSetting(value);
            Marshal.FreeCoTaskMem(name.Data);
        }
    }

    /// <summary>Applies a batch in memory. Invalid entries leave the store unchanged.</summary>
    public void SetCustomSettings(IEnumerable<KeyValuePair<string, SettingValue>> values)
    {
        ArgumentNullException.ThrowIfNull(values);
        var entries = values.ToArray();
        var native = new NativeSettingEntry[entries.Length];
        try
        {
            for (int i = 0; i < entries.Length; i++)
            {
                ArgumentException.ThrowIfNullOrEmpty(entries[i].Key);
                native[i].Key = Context.AllocateUtf8(entries[i].Key).Data;
                native[i].Value = Context.EncodeSetting(entries[i].Value);
            }

            fixed (NativeSettingEntry* pointer = native)
            {
                ThrowIfFailed(mc_settings_store_write(this, pointer, (nuint)native.Length));
            }
        }
        finally
        {
            foreach (var entry in native)
            {
                Context.FreeSetting(entry.Value);
                Marshal.FreeCoTaskMem(entry.Key);
            }
        }
    }

    /// <summary>Persists the current contents of the selected setting store.</summary>
    public void SaveSettings()
    {
        ThrowIfFailed(mc_settings_store_save(this));
    }

    /// <summary>Copies the names of all keys in the selected store.</summary>
    public IReadOnlyList<string> GetSettingKeys()
    {
        var result = new List<string>();
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_settings_store_list_keys(this, (_, value) =>
        {
            try
            {
                result.Add(Marshal.PtrToStringUTF8(value) ?? string.Empty);
            }
            catch (Exception error)
            {
                failure = ExceptionDispatchInfo.Capture(error);
            }
        }, 0));
        failure?.Throw();
        return result.AsReadOnly();
    }
}

internal static unsafe partial class Interop
{
    internal enum SettingType : uint { Boolean, Integer, Number, Text }

    [StructLayout(LayoutKind.Explicit)]
    internal struct NativeSettingData
    {
        [FieldOffset(0)] internal byte Boolean;
        [FieldOffset(0)] internal int Integer;
        [FieldOffset(0)] internal double Number;
        [FieldOffset(0)] internal StringView Text;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal readonly struct NativeSetting(SettingType type, NativeSettingData data)
    {
        internal readonly SettingType Type = type;
        internal readonly NativeSettingData Data = data;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeSettingEntry
    {
        internal nint Key;
        internal NativeSetting Value;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadSetting(nint data, NativeSetting* setting);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadText(nint data, nint text);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_open(SettingScope scope, out nint store);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_open_named([MarshalAs(UnmanagedType.LPUTF8Str)] string name, out nint store);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_settings_close(ref nint store);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_store_read(SettingsStore store, nint key,
        in NativeSetting fallback, ReadSetting read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_store_write(
        SettingsStore store, NativeSettingEntry* entries, nuint count);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_store_save(SettingsStore store);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_store_list_keys(SettingsStore store, ReadText read, nint data);
}
