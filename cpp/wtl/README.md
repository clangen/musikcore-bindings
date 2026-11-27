# WTL catalog player

The Windows example uses the public musikcore C++ SDK, WTL, and native Windows controls. Select a local or remote library in the sidebar. Click an artist or album to narrow the track list, or use Ctrl+F to search. Double-click a track to play it.

Use **New playlist...** at the bottom of the sidebar, or right-click the sidebar. Drag a track onto a playlist to append it. In a playlist or Now Playing, drag between rows to reorder or right-click a row for playback and editing commands. At the bottom of the sidebar, the gear opens settings, the sliders open the equalizer, and the spectrum icon opens visualizers. Drag the divider beside the sidebar or below the category panes to resize them.

Drag the sidebar’s **Library** heading to the left or right edge to dock Sources. Drag the current song title (or **Nothing playing**) to the top or bottom edge to dock playback. A guide marks the drop location. Escape cancels the drag. The gear menu offers both docking choices, and the app restores them on restart.

Drag a genre, artist, or album heading onto another category pane to exchange their positions. Drag either splitter to resize the panes in real time. Global playlists remain available when a source is selected.

In an x64 Visual Studio Developer PowerShell with ATL installed:

```powershell
git clone https://github.com/Win32-WTL/WTL.git build-deps/wtl
cmake -S . -B build -A x64 -DWTL_ROOT="$PWD/build-deps/wtl" -DMUSIKCORE_SDK="C:/path/to/sdk"
cmake --build build --config Release
.\build\Release\musikcube-wtl.exe
```

The build copies the SDK runtime DLLs and plugins beside the executable, so it
can be launched directly. Rebuild after updating the SDK. The embedded
manifest opts into Common Controls v6 and per-monitor DPI awareness. Add a
music folder and scan it, then double-click a track to play it.
