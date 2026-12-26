#pragma once

static inline mc_player_snapshot mc_swift_player_snapshot(void) {
    mc_player_snapshot snapshot = MC_PLAYER_SNAPSHOT_DEFAULT;
    return snapshot;
}

static inline mc_equalizer_state mc_swift_equalizer_state(void) {
    mc_equalizer_state state = MC_EQUALIZER_STATE_DEFAULT;
    return state;
}

/* Swift imports a fixed array of bands as a tuple. */
static inline mc_equalizer_band mc_swift_equalizer_band(const mc_equalizer_state* state, size_t index) {
    return state->bands[index];
}
