# musikcore for .NET

`bindings/` is a .NET 10 class library for the experimental musikcore C ABI 0.3.
[`example/`](example/README.md) is the WinUI sample. It references the library
in this checkout. `tests/` exercises the installed native SDK in an isolated profile.

Use the context with `Services.Plugins` for plugin management, equalizer
controls and listeners, live output configuration, visualizers and spectrum.
A library tab with `Services.None` receives `Status.Unsupported` for those calls.
Rebuild against the matching native SDK.

The managed API covers the same subsystems as the Rust bindings:

- Contexts, service selection, request cancellation, diagnostics, and dispatcher observers.
- Local and remote library identities, retained search results, metadata pages, tracks and ratings, categories, artwork, and playlists.
- Library playback, queue snapshots and edits, independent URI players, output configuration, and equalizer and replay gain settings.
- Local indexing, settings, plugins, server settings, paths, locales, visualizers, and spectrum.
- Lyrics and Last.fm requests, and typed synchronous event sources.

`GetPlaylistsAsync()` now returns `Task<IReadOnlyList<LibraryEntry>>`.
Use `LibraryEntry` wherever you name the playlist entry type and rebuild callers.
Rebuild against the matching SDK and runtime. The native playlist entry now
includes its kind. Check `LibraryEntry.Kind` before offering membership edits.

### Smart playlists

Use `GetLibrarySourcesAsync` for the source picker and
`GetTrackPredicateQuerySchemaAsync` to discover fields, tests, numeric units
and ordering. Pass the same owner to query evaluation. A null owner uses the
browsing scope, `PlaylistOwner.Global` selects every source and
`new PlaylistOwner(0)` selects music files. The context must continue dispatching
while the tasks are pending.

```csharp
var query = new TrackPredicateQuery(
    new TrackPredicate.Number("rating", PredicateComparison.AtLeast, 4),
    TrackSort.DateAddedDescending, 25);
using var matches = await context.OpenTrackPredicateQueryAsync(query, PlaylistOwner.Global);
var id = await context.CreateSmartPlaylistAsync(new SmartPlaylist("Recent favorites", query));
var saved = await context.ReadSmartPlaylistDefinitionAsync(id);
await context.UpdateSmartPlaylistAsync(saved with
{
    Playlist = saved.Playlist with { Name = "My favorites" }
});
```

On `Status.StaleSnapshot`, reread before merging changes. On
`Status.OutcomeUnknown`, check the library before retrying a write.
`OpenPlaylistAsync` evaluates either kind. `CreatePlaylistFromTracksAsync`
saves an exact snapshot as a new manual playlist.

### Requests and ownership

The .NET API uses tasks with cancellation tokens, disposable handles, and managed
snapshots. Calls that accept a library use the current selection by default.
Pass `library:` with an owned `Library` to target a specific view. A remote
view keeps its filters when the session reconnects to the same database.
Keep using playlist IDs, track lists and track references after such a
reconnect. Open a new view after a database change. Interrupted writes
are never replayed automatically.
Borrowed native handles and `NativeRuntime.GetExport` support additional C
interop using the matching SDK headers.

Use `TrackFields.Title` and other named fields when projecting metadata.
`TrackField.Custom(name)` opts in to a library-specific tag. An omitted or
empty projection defaults to the title. `TryGetValues` returns false when the
field was outside the projection and returns an empty list when a projected
field has no values for the row. `TryGetFirstValue` also preserves explicitly
empty text.

`FilterCategoriesByNameAsync(new CategoryNameQuery(TrackFields.Artist))` returns a page of
category values matching a name filter, together with the total count. Use
`GetRelatedCategoriesAsync` with a `LibraryFilter` to narrow values by track text
and category selections. An optional anchor key returns the selected value's index;
keys are opaque, scoped to their category field, and can be zero. Each page observes
the library when it runs, so edits can shift later offsets.
Track metadata pages likewise expose the originating result's `TotalCount`.

Use `library.GetStatus().Uuid` to recognize a database across restarts.
Lazy read-only views return `null`. Use `SameLibrary` for live IDs. Switching
views keeps playback running. A local queue can mix libraries. Use
`PlayQueue.Count` for size and `TrackList.CopyRows([2, 1])` on the list
returned by `OpenTracks()` to preserve each row’s library. Mixed queues
expose no bulk IDs. Keep the remote session alive while streaming.

Use `library.GetStatus().Capabilities` to check whether a view supports
`LibraryCapabilities.PlaylistEvents`. Call
`context.RegisterPlaylistListener(callback, library)` for that tab or omit
the library to follow the current selection. Dispose the subscription when
the tab closes. Use `library.SameLibrary(other)` before sharing track or
playlist IDs between views.

Use `Seek(TimeSpan)` for a playback position and `SetVolume(double)` for a
fraction from zero to one. `CreatePlaylistAsync` and
`ReplacePlaylistTracksAsync` name the two playlist operations. Application-defined
`SettingKey<T>` values carry their value types. Use `GetCustomSetting` and
`SetCustomSettings` for application-defined keys.

## Stage a fresh Windows SDK

With a sibling `musikcube` checkout and its Windows vendor dependencies, run from
`dotnet/` in a Visual Studio Developer PowerShell:

```powershell
cmake --preset windows-x64 -S ../../musikcube -B build/core -DBUILD_TESTING=OFF
cmake --build build/core --config Release
cmake --install build/core --config Release --prefix sdk --component musikcoreSDK
cmake --install build/core --config Release --prefix sdk --component musikcorePlugins
```

`NativeRuntime.LoadFromDirectory` takes the directory containing the shared library
and, on Windows, the vendor DLLs. On Windows it resolves the core's direct
dependencies without changing the host's default search policy. Windows hosts
that use the bundled plugins can explicitly call
`NativeRuntime.ConfigureWindowsPluginSearch()` after loading and before
creating a context. That operation changes the process-wide search policy
so plugins can find the vendor DLLs. The loaded module stays available for
the life of the process.

## Dispatch and ownership

Create, use, and dispose a context on one thread. Call `Dispatch` on that thread
to settle asynchronous work. The wake callback can run on a worker thread.
It should signal a wait handle or enqueue a dispatcher message and return
promptly. The integration executable uses a wait handle, and WinUI uses its
dispatcher queue. If signaling throws, `LastWakeFailure` records the error
and `ContextOptions.WakeFailureHandler` can notify the host on the signaling
thread. The host can recover by dispatching manually on the owner thread.
Cancelling a token signals the native request even when the owner is blocked
in a wait. The task reports the terminal native outcome. A result that already
won the race is still delivered. Disposing the context also settles accepted work.
Managed track pages can be read after disposal.
Dispatcher observers run on the owner thread. A single observer failure is
re-thrown after native dispatch returns. Multiple failures in one dispatch
produce an `AggregateException`. Use `EventSource<T>` for independent,
synchronous delivery on its creating thread.

### Blocking hosts

With an SDK that exports `mc_context_wait_and_dispatch` and `mc_request_wait`,
a console host can wait on its owner thread without a wake hook.

```csharp
using var musikcore = new Context(new ContextOptions { StartLocal = true });
var page = musikcore.Wait(musikcore.QueryTracksAsync("Björk"));
```

Pass the original task returned by this context. `Wait` runs other callbacks
as needed and propagates the task's result, cancellation or error. An unrelated
pending task is rejected. A completed task is observed immediately. To wait
for one dispatch pass, use `WaitAndDispatch()` and recheck your exit condition.
Keep UI hosts on their own event loop. Never block in a callback or hold a
lock that a callback needs.

## Build the sample and run the tests

The WinUI sample opens the normal local library. Set `APPDATA` before launch
to use a separate profile.

```powershell
dotnet build musikcore.slnx -c Release -p:Platform=x64
& .\example\bin\Release\net10.0-windows10.0.19041.0\win-x64\musikcube-winui.exe
dotnet run -c Release --project tests -- sdk/bin ("build/test-" + [guid]::NewGuid().ToString("N"))
dotnet format bindings/Musikcore.csproj --verify-no-changes
dotnet format tests/musikcore-integration.csproj --verify-no-changes
```

The integration executable uses a fresh profile and generates its own WAV
fixture. It exercises context rejection and affinity, Unicode indexing, retained
results, playlist changes, authenticated loopback remote paging and disconnect,
queue revisions, URI playback, spectrum, output and equalizer settings,
settings, diagnostics, and subscription lifetime. Windows x64 is the
validated SDK configuration. Live lyrics and Last.fm accounts require external
services and are outside the automated run.
