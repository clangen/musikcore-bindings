#pragma once
#include <musikcore/settings.hpp>
#include <vector>

namespace settings {
    // Both sources use the SDK field for type and constraints. These extra
    // attributes only affect how the desktop form presents it.
    struct Field : musik::core::api::SettingField {
        std::wstring label;
        std::string enabledBy;
        bool masked = false;
    };

    std::vector<Field> AdvancedFields();
    void SaveAdvanced(const std::vector<Field>& fields, const std::vector<musik::core::api::SettingValue>& draft);
}
