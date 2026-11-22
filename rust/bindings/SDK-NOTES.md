# SDK observations from the Rust frontend

## Addressed

- **Connection and async error context.** Version rejection returns
  `MC_ERROR_UNSUPPORTED` and `MC_REMOTE_INCOMPATIBLE_VERSION`, with a message
  naming the server and required major/minor version. Patch differences remain
  compatible. Completion details survive session release and are not replaced by
  a later socket-close reason. Other async failures name their action and
  available reason; the frontend displays that message without a duplicate label.

- **Explicit remote lifecycle.** `mc_remote_session_set_callback` observes a
  session even while the local library is selected. Notifications wake the host
  and run on context dispatch; removal, replacement, session destruction, and
  context shutdown retire queued callbacks. The Rust adapter uses this surface.
- **Local-only startup.** `MC_CONTEXT_START_LOCAL` now defers the managed default
  remote connection until selection or explicit reconnect, preserving saved
  preferences. No client suppression of the default endpoint is required.
- **Reusable scan cancellation.** `mc_indexer_cancel` stops an active scan
  cooperatively, discards already queued scans, and permits later scheduling.
  `MC_INDEXER_CANCELLED` is distinct from successful completion. Processed changes
  remain, and incomplete scans skip missing-track cleanup. Music folders exposes
  Stop scan while indexing. Provider lifecycle calls may delay cancellation;
  an in-progress filesystem/tag-reader call is not forcibly interrupted.

- **Output reload during startup.** The frontend's integration tests exposed
  a pending stream reporting Stopped while buffering. A delayed output reload
  destroyed it without restarting. The core fix preserves private startup
  intent, including Prepare/Wait, and samples startup state in a safe order.
  Deterministic native regressions cover stable and transitioning startup and
  explicit Stop. Cancelled scans also invalidate cached queue metadata, including
  after library switches. The plugin SDK ABI is unchanged.
- **Contextual facets on existing servers.** The remote core backend keeps
  `mc_library_list_facets_async` on one native query when the authenticated server
  advertises the optional `contextual_facets` capability. Unadvertised servers
  use established typed category and track queries. Text filtering reads metadata
  in batches of at most 500 IDs and uses visual category IDs, preserving distinct
  categories with identical names. Empty text needs one category query; composed
  filtered results need that query, one matching-track query, and the metadata
  batches. One command remains in flight per composed request, with cancellation
  and connection-generation checks at each handoff. Capabilities reset on
  reconnect, and query failures never trigger a retry through another path.
  The frontend uses the same public facet call for every backend, with no
  capability flag or fallback. The public ABI is unchanged; older clients ignore
  the optional authenticated environment field. Compatibility composition is
  temporary until the maintainer's Pi server upgrade is ready.
- **Playback from an explicit remote catalog.** The demo passes its remote
  library to `mc_context_set_library`. The managed playback service follows
  the selected library and rejects handles from retired connection generations.
  The selected library reports disconnect through the managed context.

## Rust SDK design observations

- C initializer macros with braced aggregates are not Rust constructors.
  Put sized-struct initialization and service defaults in the Rust wrapper.
- Async completions transfer results but borrow error and list data. A safe
  wrapper can own each completion's closure, copy borrowed values before
  returning, and reclaim the closure on rejected submission or completion.
- A track-result window is a useful Rust type. The demo shares one bounded
  viewport cache across search, categories and playlists, with generation and
  per-page tickets to reject stale callbacks.
- The Linux installed package lives under `share/musikcube`. A Cargo project
  currently supplies its own discovery and runtime-loader setup. A Rust crate
  could provide that setup, with an explicit SDK prefix override.
