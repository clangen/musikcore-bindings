#pragma once

#include <TargetConditionals.h>
#if TARGET_OS_IOS
#include <musikcore_native/musikcore.h>
#else
#include <musikcore/musikcore.h>
#endif

/* Swift cannot import the SDK's aggregate initializer macros. */
static inline mc_context_options mc_swift_context_options(void) {
    mc_context_options options = MC_CONTEXT_OPTIONS_DEFAULT;
    options.services = MC_SERVICE_NONE;
    return options;
}

static inline mc_remote_options mc_swift_remote_options(void) {
    mc_remote_options options = MC_REMOTE_OPTIONS_DEFAULT;
    return options;
}

static inline mc_track_search mc_swift_track_search(void) {
    mc_track_search search = MC_TRACK_SEARCH_DEFAULT;
    return search;
}

static inline mc_related_categories_query mc_swift_related_categories_query(void) {
    mc_related_categories_query query = MC_RELATED_CATEGORIES_QUERY_DEFAULT;
    return query;
}

static inline mc_playlist_create_options mc_swift_playlist_options(void) {
    mc_playlist_create_options options = MC_PLAYLIST_CREATE_OPTIONS_DEFAULT;
    return options;
}

static inline mc_playback_status mc_swift_playback_status(void) {
    mc_playback_status status = MC_PLAYBACK_STATUS_DEFAULT;
    return status;
}

static inline mc_playback_state mc_swift_playback_state(void) {
    mc_playback_state state = MC_PLAYBACK_STATE_DEFAULT;
    return state;
}

#include "Audio.h"
#include "Browse.h"
#include "Playlists.h"
