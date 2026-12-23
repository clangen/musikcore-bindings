cmake_minimum_required(VERSION 3.20)
project(musikcube_wtl LANGUAGES CXX RC)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(MUSIKCORE_SDK "" CACHE PATH "Installed musikcore SDK")
set(WTL_ROOT "" CACHE PATH "WTL checkout")
option(MUSIKCUBE_WTL_TESTS "Build WTL tests" OFF)
option(MUSIKCUBE_WTL_SHARED_ONLY "Build the reusable WTL components without musikcore" OFF)

if(NOT EXISTS "${WTL_ROOT}/Include/atlapp.h")
    message(FATAL_ERROR "Set WTL_ROOT to a WTL checkout")
endif()
add_subdirectory(shared)

if(MUSIKCUBE_WTL_TESTS)
    enable_testing()

    add_executable(wtl-display-scale-test tests/shared/display-scale.cpp)
    target_link_libraries(wtl-display-scale-test PRIVATE wtl-shared)
    add_test(NAME wtl-display-scale COMMAND wtl-display-scale-test)

    add_executable(wtl-tab-strip-test tests/shared/tab-strip.cpp)
    target_link_libraries(wtl-tab-strip-test PRIVATE wtl-shared)
    add_test(NAME wtl-tab-strip COMMAND wtl-tab-strip-test)

    add_executable(wtl-list-position-test tests/shared/list-position.cpp)
    target_link_libraries(wtl-list-position-test PRIVATE wtl-shared)
    add_test(NAME wtl-list-position COMMAND wtl-list-position-test)

    add_executable(wtl-activity-log-test tests/shared/activity-log.cpp)
    target_link_libraries(wtl-activity-log-test PRIVATE wtl-shared)
    add_test(NAME wtl-activity-log COMMAND wtl-activity-log-test)

    add_executable(wtl-child-layout-test tests/shared/child-layout.cpp)
    target_link_libraries(wtl-child-layout-test PRIVATE wtl-shared)
    add_test(NAME wtl-child-layout COMMAND wtl-child-layout-test)

    find_program(CLANG_FORMAT NAMES clang-format)
    if(CLANG_FORMAT)
        file(GLOB_RECURSE format_sources CONFIGURE_DEPENDS shared/*.cpp shared/*.h tests/shared/*.cpp)
        if(NOT MUSIKCUBE_WTL_SHARED_ONLY)
            file(GLOB_RECURSE app_sources CONFIGURE_DEPENDS app/*.cpp app/*.h tests/app/*.cpp)
            list(APPEND format_sources ${app_sources})
        endif()
        add_test(NAME wtl-format COMMAND "${CLANG_FORMAT}" --dry-run --Werror ${format_sources})
    endif()

    add_executable(wtl-shared-dock-test tests/shared/dock-tree.cpp)
    target_link_libraries(wtl-shared-dock-test PRIVATE wtl-shared)
    add_test(NAME wtl-shared-dock-tree COMMAND wtl-shared-dock-test)

    add_executable(musikcube-wtl-paint-test tests/shared/buffered-paint.cpp)
    target_link_libraries(musikcube-wtl-paint-test PRIVATE wtl-shared)
    add_test(NAME wtl-buffered-paint COMMAND musikcube-wtl-paint-test)
endif()

if(MUSIKCUBE_WTL_SHARED_ONLY)
    return()
endif()

if(NOT EXISTS "${MUSIKCORE_SDK}/include/musikcore/musikcore.hpp"
    OR NOT EXISTS "${MUSIKCORE_SDK}/lib/musikcore.lib"
    OR NOT EXISTS "${MUSIKCORE_SDK}/bin/musikcore.dll"
    OR NOT IS_DIRECTORY "${MUSIKCORE_SDK}/bin/plugins")
    message(FATAL_ERROR "Set MUSIKCORE_SDK to an installed Windows musikcore SDK")
endif()

add_subdirectory(../shared/smart-playlists smart-playlists)
add_executable(musikcube-wtl WIN32
    app/acrylic.cpp
    app/appearance.cpp
    app/button-icons.cpp
    app/commands.cpp
    app/dialogs/configuration.cpp
    app/dialogs/dialogs.cpp
    app/dialogs/folders.cpp
    app/dialogs/server-settings.cpp
    app/dialogs/smart-playlist.cpp
    app/dialogs/smart-rule-rows.cpp
    app/dialogs/smart-rule-input.cpp
    app/dialogs/smart-rule-paint.cpp
    app/layout/dock-controller.cpp
    app/layout/dock-tree.cpp
    app/layout/docking.cpp
    app/layout/frame-layout.cpp
    app/layout/gestures.cpp
    app/layout/panes.cpp
    app/layout/resize.cpp
    app/library/category-browser.cpp
    app/library/category-events.cpp
    app/library/collection.cpp
    app/library/connections.cpp
    app/library/library-tabs.cpp
    app/library/drag-drop.cpp
    app/library/list-events.cpp
    app/library/result-summary.cpp
    app/library/results.cpp
    app/library/summary-bar.cpp
    app/library/track-list.cpp
    app/library/track-selection.cpp
    app/library/track-sort.cpp
    app/main-window.cpp
    app/main.cpp
    app/navigation/navigation.cpp
    app/navigation/playlist-editing.cpp
    app/navigation/sidebar.cpp
    app/playback/artwork.cpp
    app/playback/commands.cpp
    app/playback/equalizer.cpp
    app/playback/playback-panel.cpp
    app/playback/spectrum.cpp
    app/session.cpp
    app/settings/localization.cpp
    app/settings/server-store.cpp
    app/settings/server.cpp
    app/settings/theme-settings.cpp
    app/uri.cpp
    resources/app.rc
)
target_include_directories(musikcube-wtl PRIVATE . resources "${MUSIKCORE_SDK}/include")
target_link_libraries(musikcube-wtl PRIVATE smart-rules wtl-shared "${MUSIKCORE_SDK}/lib/musikcore.lib"
    shlwapi crypt32 windowscodecs)
target_link_options(musikcube-wtl PRIVATE /MANIFEST:NO)

if(MUSIKCUBE_WTL_TESTS)
    add_executable(musikcube-wtl-dock-test tests/app/dock-tree.cpp app/layout/dock-tree.cpp)
    target_include_directories(musikcube-wtl-dock-test PRIVATE .)
    target_link_libraries(musikcube-wtl-dock-test PRIVATE wtl-shared)
    add_test(NAME wtl-dock-tree COMMAND musikcube-wtl-dock-test)

    # Use the app's Windows compatibility manifest for layered child windows.
    add_executable(musikcube-wtl-acrylic-test tests/app/acrylic.cpp app/acrylic.cpp resources/app.rc)
    target_include_directories(musikcube-wtl-acrylic-test PRIVATE . resources)
    target_link_options(musikcube-wtl-acrylic-test PRIVATE /MANIFEST:NO)
    target_link_libraries(musikcube-wtl-acrylic-test PRIVATE wtl-shared)
    add_test(NAME wtl-acrylic COMMAND musikcube-wtl-acrylic-test)

    add_executable(musikcube-wtl-placeholders-test tests/app/track-placeholders.cpp)
    target_include_directories(musikcube-wtl-placeholders-test PRIVATE . "${MUSIKCORE_SDK}/include")
    target_link_libraries(musikcube-wtl-placeholders-test PRIVATE wtl-shared)
    add_test(NAME wtl-track-placeholders COMMAND musikcube-wtl-placeholders-test)

    add_executable(musikcube-wtl-connections-test tests/app/connections.cpp
        app/library/connections.cpp app/settings/server-store.cpp)
    target_include_directories(musikcube-wtl-connections-test PRIVATE . "${MUSIKCORE_SDK}/include")
    target_link_libraries(musikcube-wtl-connections-test PRIVATE wtl-shared "${MUSIKCORE_SDK}/lib/musikcore.lib" crypt32)
    add_test(NAME wtl-connections COMMAND node "${CMAKE_CURRENT_SOURCE_DIR}/tests/app/connections.js"
        "$<TARGET_FILE:musikcube-wtl-connections-test>" "$<TARGET_FILE_DIR:musikcube-wtl>/plugins")
    set_tests_properties(wtl-connections PROPERTIES TIMEOUT 60)

    add_executable(musikcube-wtl-smart-rules-test tests/app/smart-rules.cpp
        app/dialogs/smart-rule-rows.cpp app/dialogs/smart-rule-input.cpp app/dialogs/smart-rule-paint.cpp
        app/navigation/navigation.cpp app/settings/localization.cpp resources/app.rc)
    target_include_directories(musikcube-wtl-smart-rules-test PRIVATE . resources "${MUSIKCORE_SDK}/include")
    target_link_libraries(musikcube-wtl-smart-rules-test PRIVATE smart-rules wtl-shared "${MUSIKCORE_SDK}/lib/musikcore.lib" shlwapi)
    target_link_options(musikcube-wtl-smart-rules-test PRIVATE /MANIFEST:NO)
    add_test(NAME wtl-smart-rules COMMAND musikcube-wtl-smart-rules-test)

    add_executable(musikcube-wtl-theme-test tests/app/theme.cpp app/settings/theme-settings.cpp)
    target_include_directories(musikcube-wtl-theme-test PRIVATE . "${MUSIKCORE_SDK}/include")
    target_link_libraries(musikcube-wtl-theme-test PRIVATE wtl-shared "${MUSIKCORE_SDK}/lib/musikcore.lib")
    add_test(NAME wtl-theme COMMAND musikcube-wtl-theme-test)
endif()

add_custom_target(stage-musikcore ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${MUSIKCORE_SDK}/bin" "$<TARGET_FILE_DIR:musikcube-wtl>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/themes" "$<TARGET_FILE_DIR:musikcube-wtl>/resources/wtl/themes"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/locales" "$<TARGET_FILE_DIR:musikcube-wtl>/resources/wtl/locales"
    DEPENDS musikcube-wtl
    COMMENT "Staging musikcore runtime and plugins")
