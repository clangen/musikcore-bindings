#pragma once

#include <musikcore/musikcore.h>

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

static inline mc_track_range mc_swift_track_range(size_t offset, size_t limit) {
    static const char* const fields[] = {
        MC_TRACK_FIELD_TITLE,
        MC_TRACK_FIELD_ARTIST,
        MC_TRACK_FIELD_ALBUM,
    };
    mc_track_range range = MC_TRACK_RANGE_DEFAULT;
    range.offset = offset;
    range.limit = limit;
    range.fields = fields;
    range.field_count = sizeof(fields) / sizeof(fields[0]);
    return range;
}

static inline mc_playback_status mc_swift_playback_status(void) {
    mc_playback_status status = MC_PLAYBACK_STATUS_DEFAULT;
    return status;
}

static inline mc_playback_state mc_swift_playback_state(void) {
    mc_playback_state state = MC_PLAYBACK_STATE_DEFAULT;
    return state;
}
