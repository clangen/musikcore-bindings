# Swift binding guidance

- Apply the repository guidance to SwiftPM products, examples and tests. Keep UI and app lifecycle policy with consumers.
- Use Swift value types for copied data. Keep native handles private and release them on their owning dispatcher. Use the main actor for the current dispatcher integration. Measure startup and teardown before changing its executor.
- Scope track, category and playlist IDs to their library. Queue rows represent occurrences in a particular snapshot. Validate ownership before sending native commands.
- Use `Duration` for public playback times and explicit option names for connections. Preserve error reasons and diagnostics through both Swift error handling and Foundation.
- Bridge accepted requests with one completion that remains alive until native delivery. Cancellation must reach the native request. For writes, preserve the terminal result when cancellation loses the race with submission.
- Give each observer an independent stream and initial snapshot. Keep callback data alive through unregistration and copy borrowed data before returning. Explain buffering, actor isolation and lifetime requirements.
- Exercise the public API with isolated fixtures. Check cancellation, teardown, mixed libraries and multiple observers. Run Swift formatting and use the platform build profiles for macOS, iPhone and Simulator.
