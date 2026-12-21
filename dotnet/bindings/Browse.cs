using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using static Musikcore.Interop;

namespace Musikcore;

/// <summary>Indicates whether a playlist belongs to the whole library or one source.</summary>
public enum PlaylistOwnership : uint { Global = 0, Source = 1 }

/// <summary>Smart playlists evaluate their saved rules each time they open.</summary>
public enum PlaylistKind : uint { Manual = 0, Smart = 1 }

/// <summary>A playlist, its library or source ownership, and how it selects tracks.</summary>
public sealed record LibraryEntry(long Id, string Name, PlaylistOwnership Ownership = PlaylistOwnership.Global,
    int? SourceId = null, PlaylistKind Kind = PlaylistKind.Manual);

/// <summary>A source in a library. ID zero identifies ordinary files.</summary>
public sealed record LibrarySource(int Id, string Label);

/// <summary>An album with its artist and optional library-scoped artwork ID.</summary>
public sealed record Album(long Id, string Title, string Artist, long ThumbnailId);

/// <summary>A field-scoped category key and its display value.</summary>
public sealed record CategoryEntry(long Key, string Name);

/// <summary>A selected field and its opaque category key.</summary>
public readonly record struct CategorySelection(TrackField Field, long Key);

/// <summary>Track and category constraints shared by browse queries.</summary>
public sealed record LibraryFilter
{
    /// <summary>Match tracks by title, artist, album, or genre.</summary>
    public string TrackFilter { get; init; } = "";
    /// <summary>How to match track text.</summary>
    public SearchMode TrackMatchMode { get; init; } = SearchMode.Substring;
    /// <summary>Intersect these category selections with the track filter.</summary>
    public IReadOnlyList<CategorySelection> Selections { get; init; } = Array.Empty<CategorySelection>();
}

/// <summary>Finds arbitrary category names in a metadata field.</summary>
public sealed record CategoryNameQuery(TrackField Field)
{
    /// <summary>Maximum page size.</summary>
    public const int MaximumPageSize = 1000;
    /// <summary>Filter category names.</summary>
    public string NameFilter { get; init; } = "";
    /// <summary>How to match category names.</summary>
    public SearchMode NameMatchMode { get; init; } = SearchMode.Substring;
    /// <summary>Optional category key to locate.</summary>
    public long? AnchorKey { get; init; }
    /// <summary>Number of values to skip.</summary>
    public int Offset { get; init; }
    /// <summary>Maximum values in the page.</summary>
    public int Limit { get; init; } = 100;
}

/// <summary>Finds categories present on tracks matching a browse filter.</summary>
public sealed record RelatedCategoriesQuery(TrackField Field)
{
    /// <summary>Shared track and category constraints.</summary>
    public LibraryFilter Filter { get; init; } = new();
    /// <summary>Optional category key to locate.</summary>
    public long? AnchorKey { get; init; }
    /// <summary>Number of values to skip.</summary>
    public int Offset { get; init; }
    /// <summary>Maximum values in the page.</summary>
    public int Limit { get; init; } = 100;
}

/// <summary>An owned page and total number of matching category values.</summary>
public sealed record CategoryPage(IReadOnlyList<CategoryEntry> Entries, long TotalCount, long? AnchorIndex);

public sealed unsafe partial class Context
{
    private static nint RowsCallback =>
        (nint)(delegate* unmanaged[Cdecl]<Status, nint, nuint, nint, nint, void>)&CompleteRows;

    /// <summary>Lists all library sources, including empty ones, regardless of the browsing filter.</summary>
    public Task<IReadOnlyList<LibrarySource>> GetLibrarySourcesAsync(Library? library = null,
        CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        return SubmitRows<NativeSource, LibrarySource>(cancellationToken, (nint callback, nint data, out ulong id) =>
            mc_library_list_sources_async(context, borrowed.Handle, callback, data, out id),
            source => new LibrarySource(source.Id, source.Label.Decode() ?? ""));
    }

    /// <summary>Lists metadata fields available for category browsing.</summary>
    public Task<IReadOnlyList<TrackField>> GetCategoryFieldsAsync(Library? library = null, CancellationToken cancellationToken = default)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        return SubmitRows<nint, TrackField>(cancellationToken, (nint callback, nint data, out ulong id) =>
            mc_library_list_category_fields_async(context, borrowed.Handle, callback, data, out id),
            view => new TrackField(Marshal.PtrToStringUTF8(view) ?? throw new InvalidOperationException("musikcore returned an unnamed category field.")));
    }

    /// <summary>Looks up category names and returns their total and optional anchor position.</summary>
    public Task<CategoryPage> FilterCategoriesByNameAsync(CategoryNameQuery query, Library? library = null,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(query);
        ArgumentNullException.ThrowIfNull(query.NameFilter);
        ValidateCategoryPage(query.Offset, query.Limit);
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        var field = AllocateUtf8(query.Field.Name);
        StringView name = default;
        nint anchor = 0;
        try
        {
            name = AllocateUtf8(query.NameFilter);
            anchor = AllocateAnchor(query.AnchorKey);
            var native = new NativeCategoryNameQuery
            {
                Size = (uint)sizeof(NativeCategoryNameQuery),
                Field = field.Data,
                NameFilter = name.Data,
                NameMatchMode = query.NameMatchMode,
                AnchorKey = anchor,
                Offset = (nuint)query.Offset,
                Limit = (nuint)query.Limit
            };
            return SubmitCategoryPage(cancellationToken, (nint callback, nint data, out ulong id) =>
                mc_library_filter_categories_by_name_async(context, borrowed.Handle, in native, callback, data, out id));
        }
        finally { Marshal.FreeCoTaskMem(field.Data); Marshal.FreeCoTaskMem(name.Data); Marshal.FreeCoTaskMem(anchor); }
    }

    /// <summary>Browses categories on tracks matching a filter, with total and optional anchor position.</summary>
    public Task<CategoryPage> GetRelatedCategoriesAsync(RelatedCategoriesQuery query, Library? library = null,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(query);
        ArgumentNullException.ThrowIfNull(query.Filter);
        ValidateCategoryPage(query.Offset, query.Limit);
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        var field = AllocateUtf8(query.Field.Name);
        nint anchor = 0;
        try
        {
            anchor = AllocateAnchor(query.AnchorKey);
            return WithLibraryFilter(query.Filter, filter =>
            {
                var native = new NativeRelatedCategoriesQuery
                {
                    Size = (uint)sizeof(NativeRelatedCategoriesQuery),
                    Field = field.Data,
                    Filter = filter,
                    AnchorKey = anchor,
                    Offset = (nuint)query.Offset,
                    Limit = (nuint)query.Limit
                };
                return SubmitCategoryPage(cancellationToken, (nint callback, nint data, out ulong id) =>
                    mc_library_get_related_categories_async(context, borrowed.Handle, in native, callback, data, out id));
            });
        }
        finally { Marshal.FreeCoTaskMem(field.Data); Marshal.FreeCoTaskMem(anchor); }
    }

    private static nint AllocateAnchor(long? key)
    {
        if (!key.HasValue) return 0;
        var pointer = Marshal.AllocCoTaskMem(sizeof(long));
        Marshal.WriteInt64(pointer, key.Value);
        return pointer;
    }

    private static void ValidateCategoryPage(int offset, int limit)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(offset);
        ArgumentOutOfRangeException.ThrowIfNegativeOrZero(limit);
        ArgumentOutOfRangeException.ThrowIfGreaterThan(limit, CategoryNameQuery.MaximumPageSize);
    }

    private delegate Status CategorySubmission(nint callback, nint data, out ulong id);
    private Task<CategoryPage> SubmitCategoryPage(CancellationToken token, CategorySubmission submit) =>
        Submit<CategoryPage>(token, (nint callback, nint data, out ulong id) => submit(callback, data, out id),
            (ref nint payload) =>
            {
                ref var page = ref *(CategoryRows*)payload;
                var entries = new CategoryEntry[checked((int)page.Count)];
                var values = (NativeEntry*)page.Data;
                for (int index = 0; index < entries.Length; index++)
                    entries[index] = new CategoryEntry(values[index].Id, values[index].Name.Decode() ?? "");
                return new CategoryPage(Array.AsReadOnly(entries), checked((long)page.Total),
                    page.AnchorIndex == nuint.MaxValue ? null : checked((long)page.AnchorIndex));
            }, callbackAddress: (nint)(delegate* unmanaged[Cdecl]<Status, nint, nint, nint, void>)&CompleteCategoryPage);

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
                mc_library_list_albums_async(context, borrowed.Handle, query.Data, callback, data, out id),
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

    private Task<IReadOnlyList<LibraryEntry>> SubmitEntries(CancellationToken token, Submission submit) =>
        SubmitRows<NativePlaylistEntry, LibraryEntry>(token, submit,
            entry => new LibraryEntry(entry.Id, entry.Name.Decode() ?? "", entry.Ownership,
                entry.Ownership == PlaylistOwnership.Source ? entry.SourceId : null, entry.Kind));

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
    private static void CompleteCategoryPage(Status status, nint page, nint error, nint data) =>
        FinishRequest(status, page, error, data);

    private readonly record struct CategoryRows(nint Data, nuint Count, nuint Total, nuint AnchorIndex);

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
    internal struct NativeSource
    {
        internal int Id;
        internal StringView Label;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePlaylistEntry
    {
        internal long Id;
        internal StringView Name;
        internal PlaylistOwnership Ownership;
        internal int SourceId;
        internal PlaylistKind Kind;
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
    internal static extern Status mc_library_list_sources_async(
        nint context, nint library, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_list_category_fields_async(
        nint context, nint library, nint callback, nint data, out ulong request);

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeCategorySelection
    {
        internal nint Field;
        internal long Key;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeCategoryNameQuery
    {
        internal uint Size;
        internal nint Field;
        internal nint NameFilter;
        internal SearchMode NameMatchMode;
        internal nint AnchorKey;
        internal nuint Offset;
        internal nuint Limit;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeRelatedCategoriesQuery
    {
        internal uint Size;
        internal nint Field;
        internal NativeLibraryFilter Filter;
        internal nint AnchorKey;
        internal nuint Offset;
        internal nuint Limit;
        internal nint NameFilter;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_filter_categories_by_name_async(nint context, nint library, in NativeCategoryNameQuery query, nint callback, nint data, out ulong request);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_get_related_categories_async(nint context, nint library, in NativeRelatedCategoriesQuery query, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_list_albums_async(
        nint context, nint library, nint filter, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_read_thumbnail_async(
        nint context, nint library, long id, nint callback, nint data, out ulong request);
}
