# musikcube for Windows

A WinUI 3 app for browsing and playing local and remote musikcube libraries. It uses the shared .NET bindings for its musikcore calls. UI state, layout, and Windows credential storage live in the app.

## Build

From `dotnet/example`, build with the SDK staged in `../sdk/bin` as described in the [.NET guide](../README.md).

```powershell
dotnet build ../Musikcore.slnx -c Release -p:Platform=x64
```

To stage the pinned SDK for this app, run `.\Build-Core.ps1 -CoreSource C:\src\musikcube -VendorDirectory C:\src\musikcube\vendor`. The script stages the runtime in `.work/native`, which takes precedence when present. Omit `-VendorDirectory` to build the pinned checkout’s Windows dependencies. To override both locations, set `-p:MusikcoreRuntimeDir=C:\path\to\sdk\bin` on the build or publish command.

Run `bin\Release\net10.0-windows10.0.19041.0\win-x64\Musikcube.WinUI.exe`. For a relocatable folder use `dotnet publish -c Release -p:Platform=x64 -o .work\publish`. The project stages the Windows App SDK and .NET runtime beside the app, with musikcore, its dependencies, and plugins under `musikcore/`.

If a sibling `milkdrop2-musikcube` checkout is present, the native build includes MilkDrop, its presets, and its DirectX runtime DLLs. Use `-MilkdropSource` to point to a checkout elsewhere. The build applies the resource relocation patch in a staging checkout.

## Demo

- **Music folders** lists the indexed local paths, adds or removes folders, and shows scan progress. Start with a seeded or existing catalog for a populated browser.
- **Local** and **Remote** switch libraries. **Remote** asks for a server on first use, and **Server settings** changes the connection. Enter the metadata WebSocket and HTTP audio ports and password. The default ports are 7905 and 7906. The last successful connection is saved using Windows user encryption. Remote reconnects to that server after a restart.
- Pick a genre, then optionally an artist and album. Search combines with the selected categories. Double-click a track or press Enter to play it. Scroll the full result, click a header to sort the library, or drag a header to move its column. Right-click for playback and playlist actions.
- Create a playlist in the sidebar, then drag a track onto its name. **Add to playlist** also works with a selected track. Drag rows to reorder a playlist or the play queue. Use **Edit playlist** to rename a playlist. Right-click a playlist to delete it after confirmation.
- **Settings** selects the driver, device, and transport, and renders controls from a plugin’s public settings schema. Select **Equalizer** for an 18-band editor.
- The inline spectrum shows playback FFT data. **Visualizers** opens or hides a bundled visualizer plugin.
- Available covers are fetched from the selected catalog, cached under `%LOCALAPPDATA%\musikcube-winui\artwork`, and displayed beside playback.

The local catalog and settings default to musikcore’s normal Windows profile. Set `APPDATA` to a temporary root before launching to isolate demo library and plugin changes.

## C API observations

- The SDK now has a typed facet query that returns contextual genre, artist, and album values for a search and the other selected categories. The prototype falls back to client-side composition for older remote servers.
- Remote track pages expose artist and album but reject the genre and thumbnail ID projections. The prototype narrows forward from a selected genre and uses the public album listing for artwork lookup. Supporting both fields remotely would allow reverse filtering and exact artwork lookup across compilation albums.
- The output configuration exposes devices for the effective driver. Selecting another driver takes effect immediately so its devices can be enumerated. A read-only device query for an arbitrary driver would allow previewing settings before applying them.
- Playback position events are raised for seeks. During playback the frontend samples the snapshot to advance its scrubber. Documenting the position event as a seek notification would make the polling requirement clear for C API consumers.
