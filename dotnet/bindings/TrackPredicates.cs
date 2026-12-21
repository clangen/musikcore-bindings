namespace Musikcore;

/// <summary>Which sources a smart playlist matches. Global includes every source.</summary>
public readonly record struct PlaylistOwner
{
    /// <summary>Null for global. Source zero means music files.</summary>
    public int? SourceId { get; }
    public static PlaylistOwner Global => default;

    /// <summary>Use a source ID from the same library.</summary>
    public PlaylistOwner(int sourceId)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(sourceId);
        SourceId = sourceId;
    }
}

/// <summary>Leaf comparisons advertised by the library.</summary>
public enum PredicateComparison : uint
{
    Equal = 4,
    Contains = 5,
    StartsWith = 6,
    Missing = 7,
    Less = 8,
    AtMost = 9,
    Greater = 10,
    AtLeast = 11,
    Before = 12,
    OnOrAfter = 13,
    InLastDays = 14,
    OlderThanDays = 15
}

/// <summary>Input type and unit required for a comparison.</summary>
public enum PredicateOperand : uint
{
    None = 0,
    Text = 1,
    Integer = 2,
    Rating = 3,
    Seconds = 4,
    UtcSeconds = 5,
    Days = 6
}

/// <summary>Identifies the tests that apply to a field.</summary>
public enum PredicateFieldType : uint
{
    Text = 0,
    Rating = 1,
    Count = 2,
    Duration = 3,
    Timestamp = 4
}

/// <summary>Metadata key and type used for matching tests.</summary>
public sealed record PredicateField(string Key, PredicateFieldType Type);

/// <summary>Allowed operator, input unit and inclusive numeric bounds for one field type.</summary>
public sealed record PredicateTest(PredicateFieldType Type, PredicateComparison Comparison,
    PredicateOperand Operand, long Minimum, long Maximum);

/// <summary>Available fields, comparisons and orders in the requested scope, default order first.</summary>
public sealed record TrackPredicateQuerySchema(IReadOnlyList<PredicateField> Fields, PredicateFieldType CustomTagType,
    IReadOnlyList<PredicateTest> Tests, IReadOnlyList<TrackSort> Orders)
{
    /// <summary>Includes comparisons for previously indexed tags absent from current discovery.</summary>
    public IEnumerable<PredicateTest> TestsFor(string key)
    {
        var type = Fields.FirstOrDefault(field => field.Key == key)?.Type;
        if (type is null && key.StartsWith("tag:", StringComparison.Ordinal) && key.Length > 4)
            type = CustomTagType;
        return Tests.Where(test => test.Type == type);
    }
}

/// <summary>A condition in a query. Keep exact tag: keys and use the operator's schema unit.</summary>
public abstract record TrackPredicate
{
    private TrackPredicate() { }

    /// <summary>Match every child. Supply at least one child.</summary>
    public sealed record All : TrackPredicate
    {
        /// <summary>Ordered snapshot, independent of subsequent changes to the input array.</summary>
        public IReadOnlyList<TrackPredicate> Children { get; }

        public All(params TrackPredicate[] children) => Children = Array.AsReadOnly(children.ToArray());
    }
    /// <summary>Match at least one child.</summary>
    public sealed record Any : TrackPredicate
    {
        /// <summary>Ordered snapshot, independent of subsequent changes to the input array.</summary>
        public IReadOnlyList<TrackPredicate> Children { get; }

        public Any(params TrackPredicate[] children) => Children = Array.AsReadOnly(children.ToArray());
    }
    /// <summary>Reverse one predicate or group.</summary>
    public sealed record Not(TrackPredicate Child) : TrackPredicate;
    /// <summary>Match every track in scope.</summary>
    public sealed record MatchAll : TrackPredicate;
    /// <summary>Compare a field with literal UTF-8 text.</summary>
    public sealed record Text(string Field, PredicateComparison Comparison, string Value) : TrackPredicate;
    /// <summary>Compare a number in the units specified by the schema, including UTC seconds for dates.</summary>
    public sealed record Number(string Field, PredicateComparison Comparison, long Value) : TrackPredicate;
    /// <summary>Match missing values without supplying an operand.</summary>
    public sealed record Missing(string Field) : TrackPredicate;
}

/// <summary>Order matches before limiting them. A null limit keeps every match.</summary>
public sealed record TrackPredicateQuery(TrackPredicate Predicate, TrackSort Order = TrackSort.Album, int? MaxTracks = null);

/// <summary>Name, owner and rules saved in one transaction.</summary>
public sealed record SmartPlaylist(string Name, TrackPredicateQuery Query, PlaylistOwner Owner = default);

/// <summary>Saved definition with the revision needed for an update. Reread after saving.</summary>
public sealed record SmartPlaylistDefinition(long Id, ulong Revision, SmartPlaylist Playlist);
