using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;

namespace Musikcore;

/// <summary>A named item whose ID is scoped to its catalog and collection.</summary>
public sealed record CatalogEntry(long Id, string Name);

/// <summary>An album with its artist and optional catalog-scoped artwork ID.</summary>
public sealed record Album(long Id, string Title, string Artist, long ThumbnailId);

/// <summary>A supported contextual browse column.</summary>
public enum FacetField : uint
{
    Genre = 1,
    Artist,
    Album
}

/// <summary>A contextual browse constraint for a category ID.</summary>
[StructLayout(LayoutKind.Sequential)]
public readonly struct FacetSelection(FacetField field, long id)
{
    /// <summary>The category column that the constraint filters.</summary>
    public FacetField Field { get; } = field;

    /// <summary>The category ID in the selected catalog.</summary>
    public long Id { get; } = id;
}

public sealed unsafe partial class Context
{
    private static nint RowsCallback =>
        (nint)(delegate* unmanaged[Cdecl]<Status, nint, nuint, nint, nint, void>)&CompleteRows;

    /// <summary>Lists metadata fields available for category browsing.</summary>
    public Task<IReadOnlyList<TrackField>> GetCategoryFieldsAsync(Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        return SubmitRows<StringView, TrackField>(cancellationToken, (nint callback, nint data, out ulong id) =>
            mc_library_list_category_fields_async(context, borrowed.Handle, callback, data, out id),
            view => new TrackField(view.Decode() ?? throw new InvalidOperationException("musikcore returned an unnamed category field.")));
    }

    /// <summary>Lists category values for a metadata field, optionally filtered by name.</summary>
    public Task<IReadOnlyList<CatalogEntry>> GetCategoriesAsync(TrackField field, string filter = "",
        SearchMode mode = SearchMode.Substring, Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        ArgumentNullException.ThrowIfNull(filter);
        var key = AllocateUtf8(field.Name);
        StringView query = default;
        try
        {
            query = AllocateUtf8(filter);
            return SubmitEntries(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_library_list_categories_async(context, borrowed.Handle, key, query, mode, callback, data, out id));
        }
        finally
        {
            Marshal.FreeCoTaskMem(query.Data);
            Marshal.FreeCoTaskMem(key.Data);
        }
    }

    /// <summary>Lists values that match a search and all supplied category constraints.</summary>
    public Task<IReadOnlyList<CatalogEntry>> GetFacetsAsync(FacetField field, string search = "",
        ReadOnlySpan<FacetSelection> selections = default, Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        ArgumentNullException.ThrowIfNull(search);
        var query = AllocateUtf8(search);
        try
        {
            var count = (nuint)selections.Length;
            fixed (FacetSelection* pointer = selections)
            {
                var address = (nint)pointer;
                return SubmitEntries(cancellationToken, (nint callback, nint data, out ulong id) =>
                    mc_library_list_facets_async(context, borrowed.Handle, field, query, address, count, callback, data, out id));
            }
        }
        finally
        {
            Marshal.FreeCoTaskMem(query.Data);
        }
    }

    /// <summary>Lists albums and their cover IDs, optionally filtered by title.</summary>
    public Task<IReadOnlyList<Album>> GetAlbumsAsync(string filter = "", Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        ArgumentNullException.ThrowIfNull(filter);
        var query = AllocateUtf8(filter);
        try
        {
            return SubmitRows<NativeAlbum, Album>(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_library_list_albums_async(context, borrowed.Handle, query, callback, data, out id),
                album => new Album(album.Id, album.Title.Decode() ?? "", album.Artist.Decode() ?? "", album.ThumbnailId));
        }
        finally
        {
            Marshal.FreeCoTaskMem(query.Data);
        }
    }

    /// <summary>Copies encoded artwork bytes. Missing artwork reports NotFound.</summary>
    public Task<byte[]> ReadArtworkAsync(long thumbnailId, Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        delegate* unmanaged[Cdecl]<Status, StringView, nint, nint, void> callback = &CompleteArtwork;
        return Submit<byte[]>(cancellationToken, (nint complete, nint data, out ulong id) =>
            mc_library_read_thumbnail_async(context, borrowed.Handle, thumbnailId, complete, data, out id),
            (ref nint payload) =>
            {
                ref var bytes = ref *(StringView*)payload;
                return new ReadOnlySpan<byte>((void*)bytes.Data, checked((int)bytes.Length)).ToArray();
            }, callbackAddress: (nint)callback);
    }

    private Task<IReadOnlyList<CatalogEntry>> SubmitEntries(CancellationToken token, Submission submit) =>
        SubmitRows<NativeEntry, CatalogEntry>(token, submit,
            entry => new CatalogEntry(entry.Id, entry.Name.Decode() ?? ""));

    private Task<IReadOnlyList<T>> SubmitRows<TNative, T>(CancellationToken token, Submission submit,
        Func<TNative, T> project) where TNative : unmanaged =>
        Submit<IReadOnlyList<T>>(token, submit, (ref nint payload) =>
        {
            ref var descriptor = ref *(Rows*)payload;
            var result = new T[checked((int)descriptor.Count)];
            var values = (TNative*)descriptor.Data;
            for (int i = 0; i < result.Length; i++)
            {
                result[i] = project(values[i]);
            }

            return Array.AsReadOnly(result);
        }, callbackAddress: RowsCallback);

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CompleteRows(Status status, nint entries, nuint count, nint error, nint data)
    {
        var rows = new Rows(entries, count);
        FinishRequest(status, (nint)(&rows), error, data);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    private static void CompleteArtwork(Status status, StringView bytes, nint error, nint data) =>
        FinishRequest(status, (nint)(&bytes), error, data);

    private readonly record struct Rows(nint Data, nuint Count);
}

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeEntry
    {
        internal long Id;
        internal StringView Name;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeAlbum
    {
        internal long Id;
        internal StringView Title;
        internal StringView Artist;
        internal long ThumbnailId;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_list_category_fields_async(
        nint context, nint library, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_list_categories_async(
        nint context, nint library, StringView field, StringView filter, SearchMode mode,
        nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_list_facets_async(
        nint context, nint library, FacetField field, StringView filter, nint selections, nuint count,
        nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_list_albums_async(
        nint context, nint library, StringView filter, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_read_thumbnail_async(
        nint context, nint library, long id, nint callback, nint data, out ulong request);
}
