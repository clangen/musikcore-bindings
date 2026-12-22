#include "settings-form.h"
#include "app/settings/localization.h"

namespace api = musik::core::api;

std::vector<settings::Field> settings::AdvancedFields() {
    api::Settings store { MC_SETTINGS_APPLICATION };
    auto toggle = [&](const char* key, const wchar_t* label, bool fallback, const char* enabledBy = "") {
        return Field { { key, store.GetBool(key, fallback) }, Localize(label), enabledBy };
    };
    auto integer = [&](const char* key, const wchar_t* label, int32_t fallback, double minimum, double maximum) {
        return Field { { key, store.GetInt(key, fallback), minimum, maximum }, Localize(label) };
    };
    auto secret = [&](const char* key, const wchar_t* label) {
        Field field { { key, store.GetString(key) }, Localize(label) };
        field.allowEmpty = true;
        field.masked = true;
        return field;
    };

#ifdef __arm__
    constexpr int threads = 2;
#else
    constexpr int threads = 4;
#endif
    return {
        toggle("SaveSessionOnExit", L"save_session", true),
        toggle("ResumePlaybackOnStartup", L"resume_playback", false, "SaveSessionOnExit"),
        integer("CrossfadeDurationMs", L"crossfade_ms", 1500, 1, 65535),
        integer("PlaybackTrackQueryTimeoutMs", L"track_timeout_ms", 30000, 1, INT32_MAX),
        integer("IndexerThreadCount", L"indexer_threads", threads, 1, 32),
        integer("IndexerTransactionInterval", L"indexer_interval", 300, 1, 1024),
        toggle("RemoveMissingFiles", L"remove_missing", true),
        toggle("IndexerLogEnabled", L"indexer_log", false),
        secret("AuddioApiToken", L"audd_token"),
    };
}

void settings::SaveAdvanced(const std::vector<Field>& fields, const std::vector<api::SettingValue>& draft) {
    std::vector<mc_setting_entry> changes, previous;
    for (size_t i = 0; i < fields.size(); ++i) {
        const auto& field = fields[i];
        if (draft.at(i) == field.value) {
            continue;
        }

        // Entries borrow their UTF-8 data from the form until Write returns.
        auto entry = [&](const auto& value) {
            return api::Setting(field.key.c_str(), value);
        };
        changes.push_back(std::visit(entry, draft[i]));
        previous.push_back(std::visit(entry, field.value));
    }

    if (!changes.empty()) {
        api::Settings store { MC_SETTINGS_APPLICATION };
        store.Write(changes);
        if (auto status = store.Save(); status != MC_OK) {
            store.Write(previous);
            throw api::Error(status);
        }
    }
}
