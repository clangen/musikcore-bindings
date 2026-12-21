#pragma once
#include "track-list.h"
#include <musikcore/musikcore.hpp>

struct PlaylistSelection {
    std::vector<int64_t> ids;
    std::string commonSource;

    static PlaylistSelection Collect(const TrackList& trackList, int anchor, std::optional<int32_t> source);

    bool Accepts(const musik::core::api::PlaylistEntry& target) const {
        return target.kind == MC_PLAYLIST_MANUAL && !ids.empty() &&
            (!target.sourceId || commonSource == std::to_string(*target.sourceId));
    }
};
