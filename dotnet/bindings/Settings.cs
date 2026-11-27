using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The setting store to read or update.</summary>
public enum SettingScope : uint
{
    Settings,
    Session,
    Hotkeys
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

/// <summary>A built-in setting key with the value type used by the native store.</summary>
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
    /// <summary>Reads a built-in setting using its declared value type.</summary>
    public T GetSetting<T>(SettingScope scope, SettingKey<T> key, T fallback)
    {
        ArgumentNullException.ThrowIfNull(key);
        return key.Decode(GetCustomSetting(scope, key.Name, key.Encode(fallback)));
    }

    /// <summary>Updates a built-in setting using its declared value type.</summary>
    public void SetSetting<T>(SettingScope scope, SettingKey<T> key, T value)
    {
        ArgumentNullException.ThrowIfNull(key);
        SetCustomSettings(scope, [new(key.Name, key.Encode(value))]);
    }

    /// <summary>
    /// Reads a stored value using the supplied fallback's type. Missing or incompatible values use the fallback.
    /// </summary>
    public SettingValue GetCustomSetting(SettingScope scope, string key, SettingValue fallback)
    {
        _ = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(key);
        ArgumentNullException.ThrowIfNull(fallback);
        var name = AllocateUtf8(key);
        NativeSetting value = default;
        try
        {
            value = EncodeSetting(fallback);
            SettingValue? result = null;
            ExceptionDispatchInfo? failure = null;
            ThrowIfFailed(mc_settings_read(scope, name, in value, (_, native) =>
            {
                try
                {
                    result = DecodeSetting(*native);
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
            FreeSetting(value);
            Marshal.FreeCoTaskMem(name.Data);
        }
    }

    /// <summary>Applies a batch in memory. Invalid entries leave the store unchanged.</summary>
    public void SetCustomSettings(SettingScope scope, IEnumerable<KeyValuePair<string, SettingValue>> values)
    {
        _ = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(values);
        var entries = values.ToArray();
        var native = new NativeSettingEntry[entries.Length];
        try
        {
            for (int i = 0; i < entries.Length; i++)
            {
                ArgumentException.ThrowIfNullOrEmpty(entries[i].Key);
                native[i].Key = AllocateUtf8(entries[i].Key);
                native[i].Value = EncodeSetting(entries[i].Value);
            }

            fixed (NativeSettingEntry* pointer = native)
            {
                ThrowIfFailed(mc_settings_write(scope, pointer, (nuint)native.Length));
            }
        }
        finally
        {
            foreach (var entry in native)
            {
                FreeSetting(entry.Value);
                Marshal.FreeCoTaskMem(entry.Key.Data);
            }
        }
    }

    /// <summary>Persists the current contents of the selected setting store.</summary>
    public void SaveSettings(SettingScope scope)
    {
        _ = DangerousGetHandle();
        ThrowIfFailed(mc_settings_save(scope));
    }

    /// <summary>Copies the names of all keys in the selected store.</summary>
    public IReadOnlyList<string> GetSettingKeys(SettingScope scope)
    {
        _ = DangerousGetHandle();
        var result = new List<string>();
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_settings_list_keys(scope, (_, value) =>
        {
            try
            {
                result.Add(value.Decode() ?? string.Empty);
            }
            catch (Exception error)
            {
                failure = ExceptionDispatchInfo.Capture(error);
            }
        }, 0));
        failure?.Throw();
        return result.AsReadOnly();
    }

    private static SettingValue DecodeSetting(NativeSetting value) => value.Type switch
    {
        0 => new SettingValue.Boolean(value.Data.Boolean != 0),
        1 => new SettingValue.Integer(value.Data.Integer),
        2 => new SettingValue.Number(value.Data.Number),
        3 => new SettingValue.Text(value.Data.Text.Decode() ?? ""),
        _ => throw new MusikcoreException(Status.Unsupported, "Unknown native setting value type.")
    };

    private static NativeSetting EncodeSetting(SettingValue value) => value switch
    {
        SettingValue.Boolean flag => new(0, new NativeSettingData { Boolean = flag.Value ? (byte)1 : (byte)0 }),
        SettingValue.Integer integer => new(1, new NativeSettingData { Integer = integer.Value }),
        SettingValue.Number number => new(2, new NativeSettingData { Number = number.Value }),
        SettingValue.Text text => new(3, new NativeSettingData { Text = AllocateUtf8(text.Value) }),
        _ => throw new ArgumentNullException(nameof(value))
    };

    private static void FreeSetting(NativeSetting value)
    {
        if (value.Type == 3)
        {
            Marshal.FreeCoTaskMem(value.Data.Text.Data);
        }
    }
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Explicit)]
    internal struct NativeSettingData
    {
        [FieldOffset(0)] internal byte Boolean;
        [FieldOffset(0)] internal int Integer;
        [FieldOffset(0)] internal double Number;
        [FieldOffset(0)] internal StringView Text;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal readonly struct NativeSetting(uint type, NativeSettingData data)
    {
        internal readonly uint Type = type;
        internal readonly NativeSettingData Data = data;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeSettingEntry
    {
        internal StringView Key;
        internal NativeSetting Value;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadSetting(nint data, NativeSetting* setting);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadText(nint data, StringView text);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_read(SettingScope scope, StringView key,
        in NativeSetting fallback, ReadSetting read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_write(
        SettingScope scope, NativeSettingEntry* entries, nuint count);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_save(SettingScope scope);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_settings_list_keys(SettingScope scope, ReadText read, nint data);
}
