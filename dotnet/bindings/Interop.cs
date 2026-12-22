using System.Runtime.InteropServices;

namespace Musikcore;

internal static unsafe partial class Interop
{
    private const string Library = "musikcore";

    [StructLayout(LayoutKind.Sequential)]
    internal readonly struct StringView(nint data, nuint length)
    {
        internal readonly nint Data = data;
        internal readonly nuint Length = length;

        internal string? Decode() =>
            Data == 0 ? null : Marshal.PtrToStringUTF8(Data, checked((int)Length));
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct Options
    {
        internal uint Size;
        internal uint AbiVersion;
        internal nint PluginDirectory;
        internal uint Flags;
        internal delegate* unmanaged[Cdecl]<nint, void> Wake;
        internal nint WakeData;
        internal int DefaultLimit;
        internal int MaxLimit;
        internal int MaxFields;
        internal nint Log;
        internal nint LogData;
        internal Services Services;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeLibraryFilter
    {
        internal nint TrackFilter;
        internal SearchMode TrackMatchMode;
        internal NativeCategorySelection* Selections;
        internal nuint SelectionCount;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct Query
    {
        internal uint Size;
        internal NativeLibraryFilter Filter;
        internal nint* Fields;
        internal nuint FieldCount;
        internal nuint Offset;
        internal nuint Limit;
        internal uint Flags;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePlaybackState
    {
        internal PlaybackTransportState TransportState;
        internal double Position;
        internal double Duration;
        internal double Volume;
        internal byte Muted;
        internal StreamState Stream;
        internal RepeatMode Repeat;
        internal byte Shuffled;
        internal byte HasReplayGain;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern uint mc_abi_version();

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_create(in Options options, ref nint context, ref nint error);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_get_services(nint context, out Services services);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_destroy(ref nint context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_shutdown(nint context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_dispatch(nint context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_wait_and_dispatch(nint context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_request_wait(nint context, ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_bind_dispatcher(nint context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_get_library(nint context, ref nint library);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_get_playback(nint context, ref nint playback);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_playback_destroy(ref nint playback);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_control(nint playback, PlaybackCommand command);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_seek(nint playback, double seconds);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_set_volume(nint playback, double volume);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_get_state(nint playback, ref NativePlaybackState state);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_get_current_track_metadata(nint playback, ref nint page);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_play_result(nint playback, TrackList result, nuint row);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_make_track_list(nint library, long* ids, nuint count, ref nint result);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_track_list_destroy(ref nint result);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern nuint mc_play_queue_get_count(PlayQueue queue);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ulong mc_play_queue_get_revision(PlayQueue queue);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_context_configure_playback_destination(nint context, PlaybackDestination destination, nint library);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_playback_get_status(nint playback, ref NativePlaybackStatus status);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_output_reload(nint context);

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePlaybackStatus
    {
        internal PlaybackDestination Destination;
        internal PlaybackAvailability Availability;
        internal Status Result;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_output_select_driver(nint context, nint driver);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_request_cancel(nint context, ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_query_tracks_async(
        nint context, nint library, in Query query,
        nint completion,
        nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_library_destroy(ref nint library);

    [StructLayout(LayoutKind.Sequential)]
    internal struct Search
    {
        internal uint Size;
        internal NativeLibraryFilter Filter;
        internal TrackSort Sort;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct TrackRange
    {
        internal nuint Offset;
        internal nuint Limit;
        internal nint* Fields;
        internal nuint FieldCount;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_open_track_search_async(
        nint context, nint library, in Search search, nint completion, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_open_category_async(
        nint context, nint library, nint field, long id, TrackSort order,
        nint completion, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_open_playlist_async(
        nint context, nint library, long id, nint completion, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_open_directory_async(
        nint context, nint library, nint directory, nint completion, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_track_list_read_async(
        nint context, TrackList result, in TrackRange range, nint completion, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern nuint mc_track_list_get_count(TrackList result);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_track_list_copy_rows(TrackList result, nuint* rows, nuint count, ref nint selected);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern long mc_track_list_get_id(TrackList result, nuint row);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern nuint mc_track_page_get_count(nint page);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern nuint mc_track_page_get_total(nint page);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern nuint mc_track_page_get_field_count(nint page);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern StringView mc_track_page_get_field_name(nint page, nuint field);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern long mc_track_page_get_id(nint page, nuint row);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern nuint mc_track_page_get_value_count(nint page, nuint row, nuint field);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern StringView mc_track_page_get_string_at(nint page, nuint row, nuint field, nuint value);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_track_page_destroy(ref nint page);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern StringView mc_error_get_message(nint error);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void mc_error_destroy(ref nint error);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_indexer_get_state(nint context, out IndexerState state);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_indexer_read_paths(
        nint context, delegate* unmanaged[Cdecl]<nint, nint*, nuint, void> read, nint data);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_indexer_add_path(nint context, nint path);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_indexer_remove_path(nint context, nint path);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_indexer_schedule(nint context, ScanMode scan);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_indexer_cancel(nint context);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_visualizer_set_spectrum_enabled(nint context, byte enabled);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_visualizer_read_spectrum(nint context, float* bins, nuint capacity, uint* sampleRate);
}
