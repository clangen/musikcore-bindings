using System.Runtime.InteropServices;

namespace Musikcore;

internal static unsafe partial class Interop
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeOwner(PlaylistOwner owner)
    {
        internal PlaylistOwnership Ownership = owner.SourceId.HasValue ? PlaylistOwnership.Source : PlaylistOwnership.Global;
        internal int SourceId = owner.SourceId ?? 0;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePlaylistOptions
    {
        internal nint Name;
        internal NativeOwner Owner;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeField
    {
        internal nint Key;
        internal PredicateFieldType Type;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeTest
    {
        internal PredicateFieldType Type;
        internal PredicateComparison Comparison;
        internal PredicateOperand Operand;
        internal long Minimum, Maximum;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeSchema
    {
        internal NativeField* Fields;
        internal nuint FieldCount;
        internal PredicateFieldType CustomTagType;
        internal NativeTest* Tests;
        internal nuint TestCount;
        internal TrackSort* Orders;
        internal nuint OrderCount;
    }

    internal enum GroupOp : uint { All, Any, Not, MatchAll }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeNode
    {
        internal uint Op, Children;
        internal nint Field, Text;
        internal long Number;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativePredicateQuery
    {
        internal uint Size;
        internal NativeNode* Nodes;
        internal nuint Count;
        internal TrackSort Order;
        internal uint MaxTracks;
    }

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_get_track_predicate_query_schema_async(
        nint context, nint library, NativeOwner* scope, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_open_track_predicate_query_async(
        nint context, nint library, NativeOwner* scope, in NativePredicateQuery query,
        nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_read_smart_playlist_definition_async(
        nint context, nint library, long playlistId, nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_create_smart_playlist_async(
        nint context, nint library, in NativePlaylistOptions options, in NativePredicateQuery query,
        nint callback, nint data, out ulong request);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern Status mc_library_update_smart_playlist_async(
        nint context, nint library, long playlistId, ulong expectedRevision,
        in NativePlaylistOptions options, in NativePredicateQuery query, nint callback, nint data, out ulong request);
}
