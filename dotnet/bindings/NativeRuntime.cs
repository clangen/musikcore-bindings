using System.ComponentModel;
using System.Runtime.InteropServices;

namespace Musikcore;

/// <summary>Configures native library resolution for the managed bindings.</summary>
public static class NativeRuntime
{
    private static readonly object Gate = new();
    private static string? directory;
    private static nint module;
    private static bool windowsPluginSearchConfigured;

    /// <summary>
    /// Loads the native SDK runtime from the specified directory before creating a context.
    /// The returned module is borrowed for the lifetime of the process.
    /// </summary>
    public static nint LoadFromDirectory(string path)
    {
        path = Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));
        lock (Gate)
        {
            if (module != 0)
            {
                var comparison = OperatingSystem.IsWindows()
                    ? StringComparison.OrdinalIgnoreCase
                    : StringComparison.Ordinal;
                if (!path.Equals(directory, comparison))
                {
                    throw new InvalidOperationException("musikcore is already loaded from another directory.");
                }

                return module;
            }

            var filename = OperatingSystem.IsWindows() ? "musikcore.dll"
                : OperatingSystem.IsMacOS() ? "libmusikcore.dylib" : "libmusikcore.so";
            var libraryPath = Path.Combine(path, filename);
            nint loaded = 0;
            try
            {
                loaded = OperatingSystem.IsWindows() ? LoadWindowsLibrary(libraryPath) : NativeLibrary.Load(libraryPath);
                var resolvedModule = loaded;
                NativeLibrary.SetDllImportResolver(typeof(NativeRuntime).Assembly,
                    (name, _, _) => name == "musikcore" ? resolvedModule : 0);
            }
            catch
            {
                if (loaded != 0)
                {
                    NativeLibrary.Free(loaded);
                }

                throw;
            }

            directory = path;
            module = loaded;
            return module;
        }
    }

    /// <summary>
    /// Opts the Windows host into a process-wide DLL search policy so native plugins can find
    /// vendor dependencies beside musikcore. Call from application startup after loading the runtime.
    /// This affects subsequent DLL loads throughout the process.
    /// </summary>
    [System.Runtime.Versioning.SupportedOSPlatform("windows")]
    public static void ConfigureWindowsPluginSearch()
    {
        if (!OperatingSystem.IsWindows())
        {
            throw new PlatformNotSupportedException();
        }

        lock (Gate)
        {
            VerifyLoaded();
            if (windowsPluginSearchConfigured)
            {
                return;
            }

            var cookie = AddDllDirectory(directory!);
            if (cookie == 0)
            {
                throw new Win32Exception(Marshal.GetLastWin32Error());
            }

            if (!SetDefaultDllDirectories(SearchDefaultDirectories))
            {
                var error = Marshal.GetLastWin32Error();
                _ = RemoveDllDirectory(cookie);
                throw new Win32Exception(error);
            }

            windowsPluginSearchConfigured = true;
        }
    }

    private const uint SearchDefaultDirectories = 0x1000;
    private const uint SearchLoadedDllDirectory = 0x100;

    private static nint LoadWindowsLibrary(string path)
    {
        var handle = LoadLibraryExW(path, 0, SearchDefaultDirectories | SearchLoadedDllDirectory);
        if (handle == 0)
        {
            var error = Marshal.GetLastWin32Error();
            throw new DllNotFoundException($"Could not load the musikcore runtime at '{path}'.", new Win32Exception(error));
        }

        return handle;
    }

    /// <summary>The major and minor ABI version of the loaded SDK.</summary>
    public static Version AbiVersion
    {
        get
        {
            VerifyLoaded();
            var version = Interop.mc_abi_version();
            return new Version((int)(version >> 16), (int)(version & 0xffff));
        }
    }

    /// <summary>
    /// Resolves an original C export name for advanced interoperability.
    /// The caller supplies the native signature and follows the matching SDK header's ownership rules.
    /// </summary>
    public static nint GetExport(string name)
    {
        ArgumentException.ThrowIfNullOrEmpty(name);
        VerifyLoaded();
        return NativeLibrary.GetExport(module, name);
    }

    internal static void VerifyLoaded()
    {
        lock (Gate)
        {
            if (module == 0)
            {
                throw new InvalidOperationException("Call NativeRuntime.LoadFromDirectory before using musikcore.");
            }
        }
    }

    [DllImport("kernel32.dll", ExactSpelling = true, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool SetDefaultDllDirectories(uint flags);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern nint LoadLibraryExW(string path, nint file, uint flags);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern nint AddDllDirectory(string path);

    [DllImport("kernel32.dll", ExactSpelling = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool RemoveDllDirectory(nint cookie);
}
