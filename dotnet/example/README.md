# musikcube for Windows

A WinUI 3 app for browsing and playing local and remote musikcube libraries. It uses the shared .NET bindings for its musikcore calls. UI state, layout, and Windows credential storage live in the app.

## Build

From `dotnet/example`, build with the SDK staged in `../sdk/bin` as described in the [.NET guide](../README.md).

```powershell
dotnet build ../musikcore.slnx -c Release -p:Platform=x64
```

To stage the pinned SDK for this app, run `.\Build-Core.ps1 -CoreSource C:\src\musikcube -VendorDirectory C:\src\musikcube\vendor`. The script stages the runtime in `.work/native`, which takes precedence when present. Omit `-VendorDirectory` to build the pinned checkout’s Windows dependencies. To override both locations, set `-p:MusikcoreRuntimeDir=C:\path\to\sdk\bin` on the build or publish command.

Run `bin\Release\net10.0-windows10.0.19041.0\win-x64\musikcube-winui.exe`. For a relocatable folder use `dotnet publish -c Release -p:Platform=x64 -o .work\publish`. The project stages the Windows App SDK and .NET runtime beside the app, with musikcore, its dependencies, and plugins under `musikcore/`.

If a sibling `milkdrop2-musikcube` checkout is present, the native build includes MilkDrop, its presets, and its DirectX runtime DLLs. Use `-MilkdropSource` to point to a checkout elsewhere. The build applies the resource relocation patch in a staging checkout.

## Demo

- Open **Settings → Music folders** in the local library to add or remove folders and see scan progress. The folder editor opens automatically on startup if no folders are configured.
- **Local** and **Remote** switch libraries. **Remote** asks for a server on first use, and **Server settings** changes the connection. Enter the metadata WebSocket and HTTP audio ports and password. The default ports are 7905 and 7906. The last successful connection is saved using Windows user encryption. Remote reconnects to that server after a restart.
- Right-click **Remote** to switch between **Stream to this computer** and **Control playback on the server**. The radio waves mean streaming and the server rack means remote playback. Changing this setting while **Local** is selected keeps the local player active.
- Pick a genre, then optionally an artist and album. Search combines with the selected categories. Double-click a track or press Enter to play it. Scroll the full result, click a header to sort the library, or drag a header to move its column. Right-click for playback and playlist actions.
- Drag a track onto **Play queue** or choose **Add to play queue**. Local playback can mix local and remote tracks. The **Library** column shows where each track comes from. Switching libraries keeps the queue open.
- Select queue entries with Ctrl or Shift and press Delete to remove them. When controlling a server queue, remove one entry at a time. Right-click **Play queue** to clear it.
- Use **+** beside Playlists to create a manual playlist. Drag tracks onto it or choose **Add to playlist**. Drag rows to reorder manual playlists and the play queue. Right-click a playlist to rename or delete it.
- Use the **lightbulb** beside Playlists to create a smart playlist. Choose a source, edit rules inline, and use **+ Group** for nested conditions. **Not** inverts one rule or a whole group. Dates use local time. Remove every rule to match all tracks in that source.
- The count reflects the chosen order and track limit. Smart playlists appear first, with each group sorted alphabetically. Right-click a smart playlist and choose **Edit smart playlist** to change its name, source, or rules. Open it and choose **Save as regular playlist** from its context menu to turn the displayed tracks into a new manual playlist.
- **Settings** selects the driver, device, and transport, and renders controls from a plugin’s public settings schema. Select **Equalizer** for an 18-band editor.
- The inline spectrum shows playback FFT data. **Visualizers** opens or hides a bundled visualizer plugin.
- Available covers are fetched from the selected library, cached under `%LOCALAPPDATA%\musikcube-winui\artwork`, and displayed beside playback.

The local library and settings default to musikcore’s normal Windows profile. Set `APPDATA` to a temporary root before launching to isolate demo library and plugin changes.

## C API observations

- The SDK category query returns contextual genre, artist, and album values together with the total count. The WinUI browser loads category pages as the user scrolls.
- Remote track pages expose artist and album but reject the genre and thumbnail ID projections. The prototype narrows forward from a selected genre and uses the public album listing for artwork lookup. Supporting both fields remotely would allow reverse filtering and exact artwork lookup across compilation albums.
- The output configuration exposes devices for the effective driver. Selecting another driver takes effect immediately so its devices can be enumerated. A read-only device query for an arbitrary driver would allow previewing settings before applying them.
- Playback position events are raised for seeks. During playback the frontend samples the snapshot to advance its scrubber. Documenting the position event as a seek notification would make the polling requirement clear for C API consumers.
