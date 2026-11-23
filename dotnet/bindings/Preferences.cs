using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>The preference store to read or update.</summary>
public enum PreferenceScope : uint
{
    Settings,
    Session,
    Hotkeys
}

/// <summary>A value stored in a musikcore preference or plugin setting.</summary>
public abstract record PreferenceValue
{
    private PreferenceValue()
    {
    }

    /// <summary>A Boolean preference.</summary>
    public sealed record Boolean(bool Value) : PreferenceValue;

    /// <summary>A signed 32-bit integer preference.</summary>
    public sealed record Integer(int Value) : PreferenceValue;

    /// <summary>A finite numeric preference.</summary>
    public sealed record Number(double Value) : PreferenceValue;

    /// <summary>A Unicode text preference.</summary>
    public sealed record Text(string Value) : PreferenceValue;
}

/// <summary>A built-in preference key with the value type used by the native store.</summary>
public sealed class PreferenceKey<T>
{
    internal PreferenceKey(string name, Func<T, PreferenceValue> encode, Func<PreferenceValue, T> decode)
    {
        Name = name;
        Encode = encode;
        Decode = decode;
    }

    /// <summary>The name used in the native store.</summary>
    public string Name { get; }

    internal Func<T, PreferenceValue> Encode { get; }
    internal Func<PreferenceValue, T> Decode { get; }
}

public sealed unsafe partial class Context
{
    /// <summary>Reads a built-in setting using its declared value type.</summary>
    public T GetPreference<T>(PreferenceScope scope, PreferenceKey<T> key, T fallback)
    {
        ArgumentNullException.ThrowIfNull(key);
        return key.Decode(GetCustomPreference(scope, key.Name, key.Encode(fallback)));
    }

    /// <summary>Updates a built-in setting using its declared value type.</summary>
    public void SetPreference<T>(PreferenceScope scope, PreferenceKey<T> key, T value)
    {
        ArgumentNullException.ThrowIfNull(key);
        SetCustomPreferences(scope, [new(key.Name, key.Encode(value))]);
    }

    /// <summary>
    /// Reads a stored value using the supplied fallback's type. Missing or incompatible values use the fallback.
    /// </summary>
    public PreferenceValue GetCustomPreference(PreferenceScope scope, string key, PreferenceValue fallback)
    {
        _ = DangerousGetHandle();
        ArgumentException.ThrowIfNullOrEmpty(key);
        ArgumentNullException.ThrowIfNull(fallback);
        var name = AllocateUtf8(key);
        NativePreference value = default;
        try
        {
            value = EncodePreference(fallback);
            PreferenceValue? result = null;
            ExceptionDispatchInfo? failure = null;
            ThrowIfFailed(mc_preferences_read(scope, name, in value, (_, native) =>
            {
                try
                {
                    result = DecodePreference(*native);
                }
                catch (Exception error)
                {
                    failure = ExceptionDispatchInfo.Capture(error);
                }
            }, 0));
            failure?.Throw();
            return result ?? throw new InvalidOperationException("musikcore did not return a preference.");
        }
        finally
        {
            FreePreference(value);
            Marshal.FreeCoTaskMem(name.Data);
        }
    }

    /// <summary>Applies a batch in memory. Invalid entries leave the store unchanged.</summary>
    public void SetCustomPreferences(PreferenceScope scope, IEnumerable<KeyValuePair<string, PreferenceValue>> values)
    {
        _ = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(values);
        var entries = values.ToArray();
        var native = new NativePreferenceEntry[entries.Length];
        try
        {
            for (int i = 0; i < entries.Length; i++)
            {
                ArgumentException.ThrowIfNullOrEmpty(entries[i].Key);
                native[i].Key = AllocateUtf8(entries[i].Key);
                native[i].Value = EncodePreference(entries[i].Value);
            }

            fixed (NativePreferenceEntry* pointer = native)
            {
                ThrowIfFailed(mc_preferences_write(scope, pointer, (nuint)native.Length));
            }
        }
        finally
        {
            foreach (var entry in native)
            {
                FreePreference(entry.Value);
                Marshal.FreeCoTaskMem(entry.Key.Data);
            }
        }
    }

    /// <summary>Persists the current contents of the selected preference store.</summary>
    public void SavePreferences(PreferenceScope scope)
    {
        _ = DangerousGetHandle();
        ThrowIfFailed(mc_preferences_save(scope));
    }

    /// <summary>Copies the names of all keys in the selected store.</summary>
    public IReadOnlyList<string> GetPreferenceKeys(PreferenceScope scope)
    {
        _ = DangerousGetHandle();
        var result = new List<string>();
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_preferences_list_keys(scope, (_, value) =>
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

    private static PreferenceValue DecodePreference(NativePreference value) => value.Type switch
    {
        0 => new PreferenceValue.Boolean(value.Data.Boolean != 0),
        1 => new PreferenceValue.Integer(value.Data.Integer),
        2 => new PreferenceValue.Number(value.Data.Number),
        3 => new PreferenceValue.Text(value.Data.Text.Decode() ?? ""),
        _ => throw new MusikcoreException(Status.Unsupported, "Unknown native preference value type.")
    };

    private static NativePreference EncodePreference(PreferenceValue value) => value switch
    {
        PreferenceValue.Boolean flag => new(0, new NativePreferenceData { Boolean = flag.Value ? (byte)1 : (byte)0 }),
        PreferenceValue.Integer integer => new(1, new NativePreferenceData { Integer = integer.Value }),
        PreferenceValue.Number number => new(2, new NativePreferenceData { Number = number.Value }),
        PreferenceValue.Text text => new(3, new NativePreferenceData { Text = AllocateUtf8(text.Value) }),
        _ => throw new ArgumentNullException(nameof(value))
    };

    private static void FreePreference(NativePreference value)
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
    internal struct NativePreferenceData
    {
        [FieldOffset(0)] internal byte Boolean;
        [FieldOffset(0)] internal int Integer;
        [FieldOffset(0)] internal double Number;
        [FieldOffset(0)] internal StringView Text;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal readonly struct NativePreference(uint type, NativePreferenceData data)
    {
        internal readonly uint Type = type;
        internal readonly NativePreferenceData Data = data;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePreferenceEntry
    {
        internal StringView Key;
        internal NativePreference Value;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadPreference(nint data, NativePreference* preference);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadText(nint data, StringView text);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_preferences_read(PreferenceScope scope, StringView key,
        in NativePreference fallback, ReadPreference read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_preferences_write(
        PreferenceScope scope, NativePreferenceEntry* entries, nuint count);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_preferences_save(PreferenceScope scope);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_preferences_list_keys(PreferenceScope scope, ReadText read, nint data);
}
