#import "Browser.h"

// The SDK result is in queue/playlist order. Keep the occurrence index alongside each sort key.
struct SortKey {
    size_t index;
    NSString *text;
    double number;
};
struct SortRead {
    uint64_t generation;
    std::string field;
    bool descending;
    std::vector<SortKey> keys;
};

@implementation Browser (Sorting)
- (void)sortManual {
    if (!rows) {
        return;
    }
    if (sortRequest) {
        core->Cancel(std::exchange(sortRequest, 0));
    }
    auto sort = std::make_shared<SortRead>();
    sort->generation = ++sortGeneration;
    sort->descending = manualDescending;
    NSDictionary *fields = @{
        @"#" : @MC_TRACK_FIELD_TRACK,
        @"Title" : @MC_TRACK_FIELD_TITLE,
        @"Artist" : @MC_TRACK_FIELD_ARTIST,
        @"Album" : @MC_TRACK_FIELD_ALBUM,
        @"Genre" : @MC_TRACK_FIELD_GENRE,
        @"Time" : @MC_TRACK_FIELD_DURATION,
        @"Rating" : @MC_TRACK_FIELD_RATING
    };
    sort->field = [fields[Text(manualColumn)] UTF8String];
    [self readSort:sort];
}
- (void)readSort:(std::shared_ptr<SortRead>)sort {
    size_t offset = sort->keys.size(), count = rows->Result().Size();
    if (offset < count) {
        api::TrackRange range{offset, 256, {sort->field}};
        sortRequest = api::ReadTracks(*core, rows->Result(), range,
                                      [self, sort, offset](mc_result r, api::TrackPage page, std::string_view) {
                                          if (closing || sort->generation != sortGeneration) {
                                              return;
                                          }
                                          sortRequest = 0;
                                          if (r != MC_OK || !page.Size()) {
                                              [self report:r];
                                              return;
                                          }
                                          for (size_t i = 0; i < page.Size(); ++i) {
                                              auto track = page.Track(i);
                                              auto value = Text(track.Value(sort->field));
                                              bool numeric = sort->field == MC_TRACK_FIELD_TRACK ||
                                                             sort->field == MC_TRACK_FIELD_DURATION ||
                                                             sort->field == MC_TRACK_FIELD_RATING;
                                              sort->keys.push_back(
                                                  {offset + i, numeric ? nil : value, value.doubleValue});
                                          }
                                          [self readSort:sort];
                                      });
        return;
    }
    std::stable_sort(sort->keys.begin(), sort->keys.end(), [sort](const SortKey &a, const SortKey &b) {
        if (a.text) {
            auto result = [a.text localizedStandardCompare:b.text];
            return result == (sort->descending ? NSOrderedDescending : NSOrderedAscending);
        }
        return sort->descending ? a.number > b.number : a.number < b.number;
    });
    displayOrder.clear();
    std::vector<int64_t> ids;
    for (const auto &key : sort->keys) {
        displayOrder.push_back(key.index);
        ids.push_back(rows->Result().Id(key.index));
    }
    if (count) {
        auto origin = rows->Result().Ref(0).Origin();
        auto ordered = api::MakeTrackList(origin, ids.data(), ids.size());
        std::vector<std::string> fields = {
            MC_TRACK_FIELD_TRACK, MC_TRACK_FIELD_TITLE,    MC_TRACK_FIELD_ARTIST, MC_TRACK_FIELD_ALBUM,
            MC_TRACK_FIELD_GENRE, MC_TRACK_FIELD_DURATION, MC_TRACK_FIELD_RATING, MC_TRACK_FIELD_SOURCE_ID};
        sortedWindow = std::make_unique<api::TrackListWindow>(
            *core, std::move(ordered), fields, [self](size_t pos, size_t n, mc_result r) {
                if (r == MC_OK && n && sortedWindow && sortedWindow->IntersectsViewport(pos, n)) {
                    [tracks setNeedsDisplay:YES];
                }
            });
    }
    internalDrag = NO;
    [tracks reloadData];
    [self updateViewport];
    [self restoreSelection];
}
@end
