# WTL library player

The Windows example uses the public musikcore C++ SDK, WTL, and native Windows controls. Switch between Local and connected servers using the tabs above the library. Click an artist or album to narrow the track list, or use Ctrl+F to search. Double-click a track to play it.

Use **New playlist...** at the bottom of the sidebar, or right-click the sidebar. Drag a track onto a playlist to append it. In a playlist or Now Playing, drag between rows to reorder or right-click a row for playback and editing commands. The gear opens settings, the sliders open the equalizer, and the spectrum icon opens visualizers. Drag the divider beside the sidebar or below the category panes to resize them.

### Remote connections

Open **Connections** with the **+** after the last visible tab, the settings menu, or Ctrl+Shift+K. When the tabs fill the row, use the arrows beside **+** to see more tabs without changing the selected library. Choose **New** for each server. A blank name uses the host. Give servers sharing a host distinct names. Check the profiles you want to connect and choose **Apply**. Cancel discards changes to the whole list.

Each checked server has a tab. A connection started from the manager opens in the background until it succeeds. A failed connection keeps its tab, marked with a red slash. Select that tab to retry immediately. While it is selected, the server name and error replace the library panes, with **Reconnect** below the error. Playback and transport controls remain available while the selected library is connecting or offline. Right-click any server tab to edit its profile.

Each open tab remembers its category and track list scroll positions, filters and sort order while the app is running. Closing a tab clears its saved view.

Drag any tab, including Local, to reorder it. The player restores tab order, checked connections and the selected library on startup. Use × or Ctrl+W to close a tab and uncheck its server. **Remove** in Connections deletes the saved profile when you apply the changes.

Select **Control playback on server** to use that server's transport. Browsing Local keeps the current playback destination until you start local playback. Older daemon profiles appear as disconnected `localhost` entries. Enter the server ports and password before reconnecting.

### Layout

The main window and each floating pane follow the display scale of their own monitor. Use Ctrl++ and Ctrl+- to zoom in or out in 10% steps, and Ctrl+0 to reset to 100%. The main window resizes with the content up to the limits of the monitor’s work area. Maximized windows stay maximized.

Drag the sidebar’s **Library** heading to the left or right edge to dock Sources. Drag the current song title (or **Nothing playing**) to the top or bottom edge to dock playback. The transport keeps a fixed height at either edge. Drag it outside the window to float it. Narrowing the floating window automatically stacks the controls. A guide marks the drop location. Escape cancels the drag. The gear menu offers both docking choices, and the app restores them on restart.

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
