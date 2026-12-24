# WTL library player

The Windows example uses the public musikcore C++ SDK, WTL, and native Windows controls. Switch between Local and connected servers using the tabs above the library. Click an artist or album to narrow the track list, or use Ctrl+F to search. Double-click a track to play it.

Right-click the **Playlists** heading to create a playlist. Drag tracks onto a manual playlist to append them. Right-click a playlist for actions such as rename or delete.

Drag selected tracks, an artist, an album, a genre or a playlist onto **Now Playing** to add it to the end of the queue. Select rows with Ctrl or Shift and press Delete to remove them. Right-click **Now Playing** in the sidebar and choose **Clear queue** to remove everything.

Drag between rows to reorder a manual playlist or the queue. If you sorted the list by a column, click that heading until the sort arrow disappears to return to the original order.

The gear opens settings, the sliders open the equalizer, and the spectrum icon opens visualizers. Drag the divider beside the sidebar or below the category panes to resize them.

Open **Settings → Activity log** to see playback errors. Press Ctrl+C to copy selected messages. The log follows new messages until you scroll up.

Open **Settings → Advanced settings** to change queue restore, automatic playback, crossfade duration, track lookup timeout, local scans, or the AudD lyrics token. Select **Apply** to save changes to this computer's musikcore profile. The token is masked in the editor and stored as plain text in the profile.

### Smart playlists

Click **+** beside **Playlists** or right-click the sidebar and choose **New smart playlist...**. Name it and choose **All sources** or a single source. You can change the name and source later under **Edit rules...**. Saving updates the same playlist. A global playlist can match tracks outside the current browsing scope.

Edit each rule in place. Use **+ Rule** or **+ Group** on the group where you want to add a condition. Each group can match all or any of its rules. **Not** reverses the rule or group on that row. Dates use local time. The top group stays visible as you scroll.

The match count updates as you edit and includes the track limit. Remove the last rule to include all tracks from the chosen source. For example, choose **Recently added** under **Order by** and set the limit to 25 for a playlist of your newest additions. Use **Refresh** after a scan to update the available tags and count while keeping your edits.

A lightbulb marks smart playlists in the sidebar. Each section lists smart playlists first, then manual playlists, with both groups sorted alphabetically. Open one to evaluate it again, then play tracks as usual. Right-click it to **Edit rules...**, rename or delete it. **Save as regular playlist...** on an open smart playlist creates an ordinary editable playlist from that result. Changes to the rules leave the current playback queue alone. Rule editing appears on libraries that support smart playlists and writes.

### Remote connections

Open **Connections** with the **+** after the last visible tab, the settings menu, or Ctrl+Shift+K. When the tabs fill the row, use the arrows beside **+** to see more tabs without changing the selected library. Choose **New** for each server. A blank name uses the host. Give servers sharing a host distinct names. Check the profiles you want to connect and choose **Apply**. Cancel discards changes to the whole list.

Each checked server has a tab. Radio waves mean the server streams to this computer. A server rack means you control playback on the server. A connection started from the manager opens in the background until it succeeds. A failed connection keeps its tab, marked with a red slash. Select that tab to retry. Streaming tabs keep the local playback controls available while connecting or offline.

Right-click a server tab to switch between **Stream to this computer** and **Control playback on the server**. Each server remembers its mode. Changing a background tab leaves the current player alone.

The same menu lets you **Disconnect**, **Reconnect** or **Edit connection…** without switching tabs. Disconnecting leaves the tab open and takes its queued tracks offline. Each open tab remembers its scroll positions, filters and sort order. To disconnect and hide the tab, click **×**, middle-click the tab or press Ctrl+W, then confirm **Close Tab**. The server stays saved in **Connections**.

A local playback queue can include tracks from several libraries. The **Library** column in Now Playing shows where each track comes from. Rounded bars stand in for metadata while it loads. Tinted rows are unavailable. Playback skips them until the library reconnects. To add tracks to a playlist, open the queue in the playlist's library tab and select only tracks from that library.

Drag any tab, including Local, to reorder it. The player restores tab order, checked connections and the selected library on startup. In **Connections**, uncheck a server and choose **Apply** to disconnect it. Check it again and choose **Apply** to reconnect its queued tracks. **Remove** deletes the saved profile when you apply the changes.

Local and streaming tabs share the local queue. A tab with **Control playback on server** shows and controls that server's queue. Switching tabs leaves playback running on each device. If the server disconnects, reconnect to use its controls again. Older daemon profiles appear as disconnected `localhost` entries. Enter the server ports and password before reconnecting.

### Layout

On Windows 11 22H2 or later, **Settings → Appearance → Acrylic background** adds a translucent backdrop to the main window. Library lists and their headings stay opaque. Floating windows keep their solid backgrounds. The setting is available when Windows transparency effects are on and high contrast is off.

The main window and each floating pane follow the display scale of their own monitor. Use Ctrl++ and Ctrl+- to zoom in or out in 10% steps, and Ctrl+0 to reset to 100%. The main window resizes with the content up to the limits of the monitor’s work area. Maximized windows stay maximized.

Drag a pane by its heading. The shaded area shows where the pane will land. Use the arrows inside another pane to split it, or the arrows around the window to dock along an outer edge. Press Escape to cancel. Drag a splitter to resize adjacent panes.

To move the library tabs, drag the empty space beside them to the top or bottom of the window. You can also choose **Settings → Layout → Dock tabs at bottom**. Drag the current title or **nothing playing** to move the playback controls. If both bars share an edge, the tabs sit on the outside.

Drag a pane or the playback controls outside the window to float them. The playback controls stack in a narrow floating window. To dock a floating pane again, drag its heading back over the main window. **Settings → Layout → Reset layout** returns the tabs to the top and playback to the bottom.

## Build the player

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

## Try the controls without musikcore

The [motion demo](demo/main.cpp) links the same `wtl-shared` library as the player. Choose a speed and a curve, then press **Replay**. Try these while the animation runs.

- Drag **Speed** to any edge of the table. The shaded area shows where it will land. Drag the divider to resize the pane.
- Drag **Speed** outside the window to float it. Drag its heading back to dock it, or press Alt+F4 in the floating window to return it to the left.
- Drag the empty space beside the theme tabs or the text above **Replay** to move either bar to the top or bottom. Press Escape to cancel a drop.

Switch themes or toggle acrylic while resizing. Windows animation and transparency preferences apply.

From `cpp/wtl` in a Visual Studio Developer PowerShell, after checking out WTL and installing ATL, run

```powershell
cmake -S . -B build/shared -A x64 -DWTL_ROOT="$PWD/build-deps/wtl" -DMUSIKCUBE_WTL_SHARED_ONLY=ON -DMUSIKCUBE_WTL_TESTS=ON -DMUSIKCUBE_WTL_DEMO=ON
cmake --build build/shared --config Release
ctest --test-dir build/shared -C Release --output-on-failure
.\build\shared\Release\wtl-demo.exe
```

See [Using the shared controls](shared/README.md) for integration details.

## Source layout

- `shared/` builds as `wtl-shared`. Its controls, drawing, layout, text and theme code depend only on Windows, ATL and WTL. Keep player settings, translations and musikcore types in the app.
- `app/main-window.*` owns the frame and routes messages. Handlers live with the corresponding features in `app/layout/`, `app/library/`, `app/navigation/` and `app/playback/`. The shared docking components handle dragging, previews, splitters, floating windows and layout serialization. The player supplies its pane IDs, default arrangement and visibility rules in `app/layout/dock-tree.*`.
- `resources/` contains native dialog templates, IDs and the manifest. Keep IDs shared by dialog templates and C++ in `resources/resources.h`.
- `tests/shared/` exercises the toolkit without a musikcore SDK. The full test suite also covers the player in `tests/app/`. When CMake finds `clang-format`, CTest checks C++ formatting against `cpp/.clang-format`.
