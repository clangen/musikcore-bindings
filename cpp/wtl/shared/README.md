# Using the shared WTL controls

The [motion demo](../demo/main.cpp) is a small application that uses this library without musikcore. Follow the [build instructions](../README.md#try-the-controls-without-musikcore) to try it.

## Set up a window

Link `wtl-shared` and enable Common Controls v6 and per-monitor DPI awareness in your manifest. [controls.manifest](controls.manifest) is an example. Initialize WTL, the common control classes you use, GDI+ and `wtl::Theme` on the UI thread. Keep the frame and any stateful decorators as members of your window class.

```cpp
wtl::Frame frame;
wtl::ListView rows;

// In WM_CREATE, before creating children
if (!frame.Attach(m_hWnd)) {
    return -1;
}

// After creating a report list and inserting its columns
rows.Attach(list);
rows.FillColumn(0);
wtl::Label::Attach(status);
frame.SetAcrylic(preferences.acrylic);

// After sizing the window, before the message loop
frame.Show(showCommand);
```

Use `WS_CLIPCHILDREN` for the host. A frame paints its own background. To extend it, pass a drawing callback to `Attach`, as the demo does for its tab strip. `Show` paints the frame and its child controls together. When Windows supports cloaking, it keeps the window hidden until that first paint finishes.

Acrylic is optional. `SetAcrylic` checks system support and user preferences. Call it again after a system appearance change. Read `AcrylicAvailable()` to enable the setting and `AcrylicActive()` to display its current state. For native controls that need a solid surface, call `Frame::Opaque(hwnd)` once. List views do this automatically.

## Choose a decorator

| Control | What the application supplies |
| --- | --- |
| `ListView` | Attach to an `LVS_REPORT` list. Use `FillColumn(i)` to stretch one column, or `FitColumns(width)` after layout to preserve proportions. Call `RedrawVisible(first, count)` when an async page arrives. |
| Single-column checklist | Use `ListView` with `LVS_EX_CHECKBOXES` and forward `NM_CUSTOMDRAW` to `ListView::DrawCheckList`. The selected row keeps its theme color while you edit fields outside the list. |
| `ListBox` | Attach to an owner-drawn list box. Draw complete rows in the parent's `WM_DRAWITEM` handler. |
| Sidebar | Create the list box with `LBS_OWNERDRAWFIXED` and `LBS_HASSTRINGS`. Call `AttachSidebar` and paint each row with `DrawSidebarItem`. Use `SidebarButtons` with the same `SidebarActions` for hit testing. The hover highlight and row buttons fade together while the selected row keeps its color. Acrylic also crossfades selection changes. Both effects respect the Windows animation setting. |
| `Label` | Attach to a text static and update it with `SetWindowText`. Supply a painter for an opaque custom heading. An `SS_OWNERDRAW` label keeps the parent's drawing handler. |
| `Slider` | Attach to a trackbar and forward `NM_CUSTOMDRAW` to `Slider::Draw`. |
| `IconButton` | Attach to an owner-drawn button, set its icon and forward `WM_DRAWITEM` to `IconButton::Draw`. |
| `TabStrip` | Attach to a fixed-width tab control. Provide selection and optional close, reorder and context menu callbacks. |

`IconButton`, horizontal sliders and sidebar rows use `ControlStyle::For(hwnd)` to choose the painter at draw time. They automatically switch between rounded acrylic controls and the solid style when a pane moves between windows or the backdrop changes.

Use `PaintPanel` with `FillPanel` and `DrawPanelText` for custom controls over the backdrop. Call `DrawPanelHighlight` after filling the panel to match the hover and selection colors. Use `PaintOpaque` for a solid surface. Handle `WM_PRINTCLIENT` with the same drawing code as `WM_PAINT` so live resize previews include your control.

## Resize, dock and animate

Create one `ChildLayout` per parent on each layout pass. Queue sibling positions with `Place` and call `Apply()` once. The frame handles live window resizing. For a custom splitter, call `Frame::BeginResize(hwnd)` on drag start and `Frame::EndResize(hwnd)` on release or capture loss. Defer expensive column fitting until `layout.Resizing()` is false.

When one command changes both the contents and positions of native controls, create a `Frame::ScopedUpdate` before changing the first control and keep it alive through `layout.Apply()`. For example, switching views can add a list column while hiding the panes above it. The acrylic preview keeps the previous view visible until the new layout is ready. Keep the scope within the command handler so it ends before any asynchronous work returns.

### Docking

Keep one `wtl::Docking` per frame. On a left click, choose what the user grabbed and call `Begin` with the pointer in frame client pixels. The toolkit captures the mouse, draws the drop targets and commits the highlighted layout on release. If a child has keyboard focus, forward Escape to `Cancel()` from the message loop.

- **Bars** use `Docking::Bar`. A `DockBar` takes an available rectangle and a height in pixels. Use `Bounds(top)` to place the bar and `Remaining(top)` to lay out the next bar or the content. Pass the same rectangle and edge to the tab strip's `Arrange` method, which takes a `bottom` flag.
- **Panes** use `Docking::Pane`. Choose a permanent anchor for the `DockTree`, such as the demo's animation table. Supply a callback to arrange a copy of the tree in logical units. On drop the second callback receives that exact tree. Keep the live tree alive throughout the drag.
- **Dividers** use `SplitterCursor` on `WM_SETCURSOR` and `BeginResize` on button down. Provide the same layout function you use on window resize. The toolkit manages the frame preview and calls your optional save callback on release.
- **Floating windows** are optional. Pass a callback to `Begin` to handle drops outside the frame. Use `FloatingPane::Create` to move the controls into their own window. Forward move and move-end messages to `TrackFloating` and `FinishFloating`. Call `Detach` before returning the controls to the dock.

See [the demo's drag handlers](../demo/main.cpp) for a complete example. Use `DockGuide` directly only if you need to supply your own drag loop.

### Animation

`Animation::Start(hwnd, durationMs, easing, callback)` supplies progress from zero to one. Update only the affected controls in the callback. Calling `Start` again replaces the transition. With animations disabled the callback receives the final value immediately. Destroying the window or calling `Stop()` cancels pending ticks. The tab strip uses `BitmapSlide` to reuse one drawing across frames. The player uses `BitmapFade` to blend successive images.

To expand or collapse a sidebar, call `BeginSidebarRows(list, oldFirst, oldCount, newFirst, newCount)` before changing the list box. Each pair gives the first child index and child count in its own layout. Use a count of zero for a closed branch. Set the final rows and selection, enable redraw, then call `AnimateSidebarRows(list)`. For example, switching branches can remove two children at index 4 in the old list and reveal three at index 7 in the new list. Pass `BeginSidebarRows(list, 4, 2, 7, 3)` to animate both changes together.
