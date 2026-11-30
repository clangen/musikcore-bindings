cmake_minimum_required(VERSION 3.20)
project(musikcube_wtl LANGUAGES CXX RC)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(MUSIKCORE_SDK "" CACHE PATH "Installed musikcore SDK")
set(WTL_ROOT "" CACHE PATH "WTL checkout")
if(NOT EXISTS "${MUSIKCORE_SDK}/include/musikcore/musikcore.hpp" OR NOT EXISTS "${MUSIKCORE_SDK}/lib/musikcore.lib" OR NOT EXISTS "${MUSIKCORE_SDK}/bin/musikcore.dll" OR NOT IS_DIRECTORY "${MUSIKCORE_SDK}/bin/plugins")
    message(FATAL_ERROR "Set MUSIKCORE_SDK to an installed Windows musikcore SDK")
endif()
if(NOT EXISTS "${WTL_ROOT}/Include/atlapp.h")
    message(FATAL_ERROR "Set WTL_ROOT to a WTL checkout")
endif()
if(MSVC)
    # C++/WinRT selects the experimental coroutine header in C++17 mode.
    set_source_files_properties(theme.cpp PROPERTIES
        COMPILE_DEFINITIONS _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS)
endif()
add_executable(musikcube-wtl WIN32 main.cpp dock-tree.cpp frame-layout.cpp source-pane.cpp playback-panel.cpp category-browser.cpp activity-log.cpp window.cpp result-summary.cpp summary-bar.cpp track-sort.cpp track-list.cpp spectrum.cpp transport-bar.cpp sidebar.cpp localization.cpp theme.cpp theme-menu.cpp app-icons.cpp button-icons.cpp dialogs.cpp equalizer.cpp server.cpp server-store.cpp artwork.cpp configuration.cpp folders.cpp uri.cpp text.cpp app.rc)
target_compile_features(musikcube-wtl PRIVATE cxx_std_17)
target_compile_definitions(musikcube-wtl PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(musikcube-wtl PRIVATE "${WTL_ROOT}/Include" "${MUSIKCORE_SDK}/include")
target_link_libraries(musikcube-wtl PRIVATE "${MUSIKCORE_SDK}/lib/musikcore.lib" dwmapi comctl32 shlwapi gdiplus uxtheme crypt32 windowscodecs runtimeobject)
target_link_options(musikcube-wtl PRIVATE /MANIFEST:NO)
option(MUSIKCUBE_WTL_TESTS "Build WTL layout tests" OFF)
if(MUSIKCUBE_WTL_TESTS)
    enable_testing()
    add_executable(musikcube-wtl-dock-test tests/dock-tree.cpp dock-tree.cpp)
    target_compile_features(musikcube-wtl-dock-test PRIVATE cxx_std_17)
    target_compile_definitions(musikcube-wtl-dock-test PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    add_test(NAME wtl-dock-tree COMMAND musikcube-wtl-dock-test)
    add_executable(musikcube-wtl-paint-test tests/buffered-paint.cpp)
    target_compile_features(musikcube-wtl-paint-test PRIVATE cxx_std_17)
    target_compile_definitions(musikcube-wtl-paint-test PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    add_test(NAME wtl-buffered-paint COMMAND musikcube-wtl-paint-test)
    add_executable(musikcube-wtl-theme-test tests/theme.cpp theme.cpp app-icons.cpp)
    target_compile_features(musikcube-wtl-theme-test PRIVATE cxx_std_17)
    target_compile_definitions(musikcube-wtl-theme-test PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_include_directories(musikcube-wtl-theme-test PRIVATE "${MUSIKCORE_SDK}/include")
    target_link_libraries(musikcube-wtl-theme-test PRIVATE "${MUSIKCORE_SDK}/lib/musikcore.lib" dwmapi uxtheme comctl32 gdiplus runtimeobject)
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



