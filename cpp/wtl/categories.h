#pragma once
#include <musikcore/library.hpp>

inline void ListScopedCategories(musik::core::api::Context& context, const musik::core::api::Library& catalog,
    mc_facet_field field, std::string_view filter, const std::vector<mc_facet_selection>& earlier,
    musik::core::api::CategoryListCompletion done) {
    namespace api = musik::core::api;
    auto callback = std::make_unique<api::CategoryListCompletion>(std::move(done));
    mc_request_id request = 0;
    auto result = mc_library_list_facets_async(context.Get(), catalog.Get(), field,
        {filter.data(), filter.size()}, earlier.data(), earlier.size(),
        [](mc_result status, const mc_category_entry* rows, size_t count, const mc_error* error, void* user) {
            std::unique_ptr<api::CategoryListCompletion> finish(static_cast<api::CategoryListCompletion*>(user));
            std::vector<api::CategoryEntry> values;
            values.reserve(count);
            for (size_t i = 0; i < count; ++i) {
                values.push_back({rows[i].id, std::string(api::AsStringView(rows[i].value))});
            }
            (*finish)(status, std::move(values), api::AsStringView(mc_error_get_message(error)));
        }, callback.get(), &request);
    if (result != MC_OK) throw api::Error(result);
    callback.release();
}
