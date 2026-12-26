#pragma once

static inline mc_track_query mc_swift_track_query(void) {
    mc_track_query query = MC_TRACK_QUERY_DEFAULT;
    return query;
}

static inline mc_category_name_query mc_swift_category_name_query(void) {
    mc_category_name_query query = MC_CATEGORY_NAME_QUERY_DEFAULT;
    return query;
}

static inline mc_library_scope mc_swift_library_scope(void) {
    mc_library_scope scope = MC_LIBRARY_SCOPE_DEFAULT;
    return scope;
}

static inline mc_replay_gain_values mc_swift_replay_gain_values(void) {
    mc_replay_gain_values values = MC_REPLAY_GAIN_VALUES_DEFAULT;
    return values;
}
