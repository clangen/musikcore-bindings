using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>A directory used by the native runtime.</summary>
public enum PathKind : uint
{
    Application,
    Home,
    Data,
    Plugins
}

public sealed unsafe partial class Context
{
    /// <summary>Returns a native runtime directory. Reading Data can create the directory.</summary>
    public string GetPath(PathKind kind)
    {
        _ = DangerousGetHandle();
        string? path = null;
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_path_read(kind, (_, value) =>
        {
            try { path = value.Decode(); }
            catch (Exception error) { failure = ExceptionDispatchInfo.Capture(error); }
        }, 0));
        failure?.Throw();
        return path ?? string.Empty;
    }

    /// <summary>Loads locale resources from a directory and restores the saved locale.</summary>
    public void LoadLocales(string directory) => WithResourceText(directory, view => mc_locale_load(view.Data));

    /// <summary>Lists the locale identifiers available from loaded resources.</summary>
    public IReadOnlyList<string> GetLocales() => ReadTextValues(read => mc_locale_list(read, 0));

    /// <summary>Returns the selected locale identifier.</summary>
    public string GetSelectedLocale() => ReadTextValues(read => mc_locale_read_selected(read, 0)).Single();

    /// <summary>Selects a loaded locale.</summary>
    public void SelectLocale(string locale) => WithResourceText(locale, view => mc_locale_select(view.Data));

    /// <summary>Returns a localized value, falling back to the key itself.</summary>
    public string Translate(string key)
    {
        string? value = null;
        WithResourceText(key, text =>
        {
            value = ReadTextValues(read => mc_locale_translate(text.Data, read, 0)).Single();
            return Status.Success;
        });
        return value!;
    }

    /// <summary>Reads an integer from the locale resources, or returns null when it is absent.</summary>
    public int? GetLocaleInteger(string key)
    {
        int? result = null;
        WithResourceText(key, text =>
        {
            var status = mc_locale_read_integer(text.Data, out var number);
            if (status == Status.Success)
            {
                result = number;
            }

            return status == Status.NotFound ? Status.Success : status;
        });
        return result;
    }

    /// <summary>Returns the visualizers available in the current runtime in display order.</summary>
    public IReadOnlyList<string> GetVisualizers()
    {
        var context = DangerousGetHandle();
        IReadOnlyList<string> names = [];
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(mc_visualizer_list(context, (_, values, count) =>
        {
            try
            {
                var copied = new string[checked((int)count)];
                for (int i = 0; i < copied.Length; i++)
                {
                    copied[i] = values[i].Decode() ?? string.Empty;
                }

                names = Array.AsReadOnly(copied);
            }
            catch (Exception error)
            {
                failure = ExceptionDispatchInfo.Capture(error);
            }
        }, 0));
        failure?.Throw();
        return names;
    }

    /// <summary>Opens a visualizer by its zero-based position in GetVisualizers.</summary>
    public void ShowVisualizer(int index)
    {
        var context = DangerousGetHandle();
        ArgumentOutOfRangeException.ThrowIfNegative(index);
        ThrowIfFailed(mc_visualizer_show(context, (nuint)index));
    }

    /// <summary>Hides the current visualizer. Returns false if no visualizer is open.</summary>
    public bool HideVisualizer()
    {
        var context = DangerousGetHandle();
        var status = mc_visualizer_hide(context);
        if (status == Status.NotFound)
        {
            return false;
        }

        ThrowIfFailed(status);
        return true;
    }

    /// <summary>Reports whether a native visualizer window is open.</summary>
    public bool IsVisualizerVisible
    {
        get
        {
            var context = DangerousGetHandle();
            ThrowIfFailed(mc_visualizer_is_visible(context, out var visible));
            return visible != 0;
        }
    }

    private void WithResourceText(string value, Func<StringView, Status> action)
    {
        _ = DangerousGetHandle();
        ArgumentNullException.ThrowIfNull(value);
        var view = AllocateUtf8(value);
        try
        {
            ThrowIfFailed(action(view));
        }
        finally
        {
            Marshal.FreeCoTaskMem(view.Data);
        }
    }

    private IReadOnlyList<string> ReadTextValues(Func<ReadText, Status> invoke)
    {
        _ = DangerousGetHandle();
        var result = new List<string>();
        ExceptionDispatchInfo? failure = null;
        ThrowIfFailed(invoke((_, text) =>
        {
            try
            {
                result.Add(Marshal.PtrToStringUTF8(text) ?? string.Empty);
            }
            catch (Exception error)
            {
                failure = ExceptionDispatchInfo.Capture(error);
            }
        }));
        failure?.Throw();
        return result.AsReadOnly();
    }
}

internal static unsafe partial class Interop
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadVisualizers(nint data, StringView* names, nuint count);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_path_read(PathKind kind, ReadPath read, nint data);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void ReadPath(nint data, StringView path);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_locale_load(nint directory);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_locale_list(ReadText read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_locale_read_selected(ReadText read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_locale_select(nint locale);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_locale_translate(nint key, ReadText read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_locale_read_integer(nint key, out int value);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_visualizer_list(nint context, ReadVisualizers read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_visualizer_show(nint context, nuint index);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_visualizer_hide(nint context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_visualizer_is_visible(nint context, out byte visible);
}
