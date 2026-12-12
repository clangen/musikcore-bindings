using System.Diagnostics.CodeAnalysis;
using System.Runtime.InteropServices;
using static Musikcore.Interop;
using static Musikcore.MusikcoreException;

namespace Musikcore;

/// <summary>A projected track page copied into managed memory.</summary>
public sealed class TrackPage
{
    internal TrackPage(IReadOnlyList<TrackField> fields, IReadOnlyList<TrackRow> rows, long totalCount)
    {
        Fields = fields;
        Rows = rows;
        TotalCount = totalCount;
    }

    /// <summary>The projected fields in request order.</summary>
    public IReadOnlyList<TrackField> Fields { get; }

    /// <summary>The matching tracks in catalog order.</summary>
    public IReadOnlyList<TrackRow> Rows { get; }

    /// <summary>The total number of tracks in the originating result.</summary>
    public long TotalCount { get; }

    /// <summary>Returns false for an unprojected field and true with an empty list for missing values.</summary>
    public bool TryGetValues(int row, TrackField field, [NotNullWhen(true)] out IReadOnlyList<string>? values)
    {
        var track = Rows[row];
        for (int i = 0; i < Fields.Count; i++)
        {
            if (Fields[i] == field)
            {
                values = track.Values[i];
                return true;
            }
        }

        values = null;
        return false;
    }

    /// <summary>Returns the first value when available. An explicitly empty string is a value.</summary>
    public bool TryGetFirstValue(int row, TrackField field, [NotNullWhen(true)] out string? value)
    {
        if (TryGetValues(row, field, out var values) && values.Count > 0)
        {
            value = values[0];
            return true;
        }

        value = null;
        return false;
    }
}

/// <summary>A catalog track and its values in page field order. Missing fields have no values.</summary>
public sealed class TrackRow
{
    internal TrackRow(long id, IReadOnlyList<IReadOnlyList<string>> values)
    {
        Id = id;
        Values = values;
    }

    /// <summary>The ID in the originating catalog.</summary>
    public long Id { get; }

    /// <summary>Values in the same order as the page's Fields.</summary>
    public IReadOnlyList<IReadOnlyList<string>> Values { get; }
}

public sealed unsafe partial class Context
{
    /// <summary>
    /// Reads a page from the selected catalog. Fields default to title and their order is preserved.
    /// Call on the owner thread and keep dispatching there until the task completes.
    /// </summary>
    public Task<TrackPage> QueryTracksAsync(string search = "", IReadOnlyList<TrackField>? fields = null,
        int offset = 0, int limit = 0, Library? library = null, CancellationToken cancellationToken = default, LibraryFilter? filter = null)
    {
        var context = DangerousGetHandle();
        using var borrowed = new LibraryBorrow(library);
        ArgumentNullException.ThrowIfNull(search);
        ArgumentOutOfRangeException.ThrowIfNegative(offset);
        ArgumentOutOfRangeException.ThrowIfNegative(limit);
        if (cancellationToken.IsCancellationRequested)
        {
            return Task.FromCanceled<TrackPage>(cancellationToken);
        }

        filter ??= new LibraryFilter { TrackFilter = search };
        return WithLibraryFilter(filter, browse =>
        {
            return SubmitPage(fields, cancellationToken, (nint address, nuint count, nint callback, nint data, out ulong id) =>
            {
                var query = new Query
                {
                    Size = (uint)sizeof(Query),
                    Filter = browse,
                    Fields = (StringView*)address,
                    FieldCount = count,
                    Offset = (nuint)offset,
                    Limit = (nuint)limit
                };
                return mc_library_query_tracks_async(context, borrowed.Handle, in query, callback, data, out id);
            });
        });
    }

    private static T WithLibraryFilter<T>(LibraryFilter filter, Func<NativeLibraryFilter, T> action)
    {
        ArgumentNullException.ThrowIfNull(filter.TrackFilter);
        ArgumentNullException.ThrowIfNull(filter.Selections);
        var text = AllocateUtf8(filter.TrackFilter);
        var selections = new NativeCategorySelection[filter.Selections.Count];
        try
        {
            for (int i = 0; i < selections.Length; i++)
            {
                var selection = filter.Selections[i];
                selections[i] = new NativeCategorySelection { Field = AllocateUtf8(selection.Field.Name), Key = selection.Key };
            }
            fixed (NativeCategorySelection* pointer = selections)
            {
                return action(new NativeLibraryFilter
                {
                    TrackFilter = text,
                    TrackMatchMode = filter.TrackMatchMode,
                    Selections = pointer,
                    SelectionCount = (nuint)selections.Length
                });
            }
        }
        finally
        {
            foreach (var selection in selections) Marshal.FreeCoTaskMem(selection.Field.Data);
            Marshal.FreeCoTaskMem(text.Data);
        }
    }

    internal static StringView AllocateUtf8(string value)
    {
        if (value.Contains('\0')) throw new ArgumentException("Text contains an embedded NUL.", nameof(value));
        return new(Marshal.StringToCoTaskMemUTF8(value), (nuint)System.Text.Encoding.UTF8.GetByteCount(value));
    }

    private delegate Status PageSubmission(nint fields, nuint count, nint callback, nint data, out ulong id);

    private Task<TrackPage> SubmitPage(IReadOnlyList<TrackField>? fields, CancellationToken token, PageSubmission submit)
    {
        if (token.IsCancellationRequested)
        {
            return Task.FromCanceled<TrackPage>(token);
        }

        TrackField[] keys = fields is { Count: > 0 } ? [.. fields] : [TrackFields.Title];
        var views = new StringView[keys.Length];
        try
        {
            for (int i = 0; i < keys.Length; i++)
            {
                views[i] = AllocateUtf8(keys[i].Name);
            }

            fixed (StringView* projections = views)
            {
                var address = (nint)projections;
                return Submit<TrackPage>(token, (nint callback, nint data, out ulong id) =>
                    submit(address, (nuint)views.Length, callback, data, out id),
                    (ref nint page) => CopyPage(page), mc_track_page_destroy);
            }
        }
        finally
        {
            foreach (var view in views)
            {
                Marshal.FreeCoTaskMem(view.Data);
            }
        }
    }

    internal static TrackPage CopyPage(nint page)
    {
        var fields = new TrackField[checked((int)mc_track_page_get_field_count(page))];
        for (int field = 0; field < fields.Length; field++)
        {
            fields[field] = new TrackField(mc_track_page_get_field_name(page, (nuint)field).Decode()
                ?? throw new InvalidOperationException("musikcore returned an unnamed metadata field."));
        }

        var rows = new TrackRow[checked((int)mc_track_page_get_count(page))];
        for (int row = 0; row < rows.Length; row++)
        {
            var columns = new IReadOnlyList<string>[fields.Length];
            for (int field = 0; field < fields.Length; field++)
            {
                var count = mc_track_page_get_value_count(page, (nuint)row, (nuint)field);
                var values = new string[checked((int)count)];
                for (int value = 0; value < values.Length; value++)
                {
                    values[value] = mc_track_page_get_string_at(page, (nuint)row, (nuint)field,
                        (nuint)value).Decode() ?? string.Empty;
                }

                columns[field] = Array.AsReadOnly(values);
            }

            rows[row] = new TrackRow(mc_track_page_get_id(page, (nuint)row), Array.AsReadOnly(columns));
        }

        var total = mc_track_page_get_total(page);
        return new TrackPage(Array.AsReadOnly(fields), Array.AsReadOnly(rows), checked((long)total));
    }
}
