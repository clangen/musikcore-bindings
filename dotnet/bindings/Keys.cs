namespace Musikcore;

/// <summary>A catalog metadata key. Use TrackFields for built-in keys.</summary>
public readonly record struct TrackField
{
    private readonly string? name;

    internal TrackField(string name) => this.name = name;

    /// <summary>The exact key passed to the native catalog.</summary>
    public string Name => name ?? throw new InvalidOperationException("Choose a built-in or custom metadata field.");

    /// <summary>Creates a field for a custom catalog tag.</summary>
    public static TrackField Custom(string name)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(name);
        if (name.Contains('\0'))
        {
            throw new ArgumentException("A metadata key cannot contain a NUL character.", nameof(name));
        }

        return new TrackField(name);
    }

    /// <inheritdoc/>
    public override string ToString() => name ?? "";
}

/// <summary>Built-in catalog metadata keys.</summary>
public static class TrackFields
{
    public static TrackField Id { get; } = new("id");
    public static TrackField Title { get; } = new("title");
    public static TrackField Track { get; } = new("track");
    public static TrackField Disc { get; } = new("disc");
    public static TrackField Bpm { get; } = new("bpm");
    public static TrackField Duration { get; } = new("duration");
    public static TrackField Filesize { get; } = new("filesize");
    public static TrackField Filename { get; } = new("filename");
    public static TrackField Filetime { get; } = new("filetime");
    public static TrackField ThumbnailId { get; } = new("thumbnail_id");
    public static TrackField VisualGenreId { get; } = new("visual_genre_id");
    public static TrackField VisualArtistId { get; } = new("visual_artist_id");
    public static TrackField AlbumArtistId { get; } = new("album_artist_id");
    public static TrackField AlbumId { get; } = new("album_id");
    public static TrackField PathId { get; } = new("path_id");
    public static TrackField SourceId { get; } = new("source_id");
    public static TrackField ExternalId { get; } = new("external_id");
    public static TrackField Rating { get; } = new("rating");
    public static TrackField Lyrics { get; } = new("lyrics");
    public static TrackField LastPlayed { get; } = new("last_played");
    public static TrackField PlayCount { get; } = new("play_count");
    public static TrackField DateAdded { get; } = new("date_added");
    public static TrackField DateUpdated { get; } = new("date_updated");
    public static TrackField Album { get; } = new("album");
    public static TrackField Artist { get; } = new("artist");
    public static TrackField AlbumArtist { get; } = new("album_artist");
    public static TrackField Genre { get; } = new("genre");
    public static TrackField Directory { get; } = new("directory");
}

/// <summary>Defines typed application setting keys.</summary>
public static class SettingKey
{
    public static SettingKey<bool> Boolean(string name) =>
        new(name, value => new SettingValue.Boolean(value), value => ((SettingValue.Boolean)value).Value);

    public static SettingKey<int> Integer(string name) =>
        new(name, value => new SettingValue.Integer(value), value => ((SettingValue.Integer)value).Value);

    public static SettingKey<string> Text(string name) =>
        new(name, value => new SettingValue.Text(value), value => ((SettingValue.Text)value).Value);
}
