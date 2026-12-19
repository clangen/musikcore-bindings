# WTL library player

The Windows example uses the public musikcore C++ SDK, WTL, and native Windows controls. Select a local or remote library in the sidebar. Click an artist or album to narrow the track list, or use Ctrl+F to search. Double-click a track to play it.

Use **New playlist...** at the bottom of the sidebar, or right-click the sidebar. Drag a track onto a playlist to append it. In a playlist or Now Playing, drag between rows to reorder or right-click a row for playback and editing commands. At the bottom of the sidebar, the gear opens settings, the sliders open the equalizer, and the spectrum icon opens visualizers. Drag the divider beside the sidebar or below the category panes to resize them.

Drag the sidebar’s **Library** heading to the left or right edge to dock Sources. Drag the current song title (or **Nothing playing**) to the top or bottom edge to dock playback. A guide marks the drop location. Escape cancels the drag. The gear menu offers both docking choices, and the app restores them on restart.

Drag a genre, artist, or album heading onto another category pane to exchange their positions. Drag either splitter to resize the panes in real time. Global playlists remain available when a source is selected.

In an x64 Visual Studio Developer PowerShell with ATL installed:

```powershell
git submodule update --init -- build-deps/wtl
cmake -S . -B build -A x64 -DWTL_ROOT="$PWD/build-deps/wtl" -DMUSIKCORE_SDK="C:/path/to/sdk"
cmake --build build --config Release
.\build\Release\musikcube-wtl.exe
```

The build copies the SDK runtime DLLs and plugins beside the executable, so it
can be launched directly. Rebuild after updating the SDK. The embedded
manifest opts into Common Controls v6 and per-monitor DPI awareness. Add a
music folder and scan it, then double-click a track to play it.

## Source layout

- `shared/` builds as `wtl-shared`. Its controls, drawing, layout, text and theme code depend only on Windows, ATL and WTL. Keep player settings, translations and musikcore types in the app.
- `app/main-window.*` owns the frame and routes messages. Handlers live with the corresponding features in `app/layout/`, `app/library/`, `app/navigation/` and `app/playback/`. The shared dock tree owns split geometry and persistence syntax. The player supplies its pane IDs, default arrangement and visibility rules in `app/layout/dock-tree.*`.
- `resources/` contains native dialog templates, IDs and the manifest. Keep IDs shared by dialog templates and C++ in `resources/resources.h`.
- `tests/shared/` exercises the toolkit without a musikcore SDK. The full test suite also covers the player in `tests/app/`. When CMake finds `clang-format`, CTest checks C++ formatting against `cpp/.clang-format`.

To build and test just the shared components from this directory, run the following in a Visual Studio PowerShell environment.

```powershell
cmake -S . -B build/shared -A x64 -DWTL_ROOT="$PWD/build-deps/wtl" -DMUSIKCUBE_WTL_SHARED_ONLY=ON -DMUSIKCUBE_WTL_TESTS=ON
cmake --build build/shared --config Release
ctest --test-dir build/shared -C Release --output-on-failure
```
