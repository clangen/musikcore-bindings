cmake_minimum_required(VERSION 3.21)
project(musikcube-carbon LANGUAGES CXX OBJCXX)
set(MUSIKCORE_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../build/sdk" CACHE PATH "Installed macOS SDK")
set(runtime "${MUSIKCORE_SDK}/share/musikcube")
if(NOT EXISTS "${runtime}/libmusikcore.dylib" OR NOT IS_DIRECTORY "${runtime}/plugins")
    message(FATAL_ERROR "Stage the macOS SDK first or set MUSIKCORE_SDK.")
endif()

add_executable(carbon-icon-render tools/RenderIcon.mm)
set_target_properties(carbon-icon-render PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
target_compile_options(carbon-icon-render PRIVATE -fobjc-arc)
target_link_libraries(carbon-icon-render PRIVATE "-framework AppKit" "-framework CoreGraphics")
set(icon_base "${CMAKE_CURRENT_SOURCE_DIR}/resources/musikcube-crt")
set(icon_sources "${icon_base}.svg" "${icon_base}-16.svg" "${icon_base}-32.svg"
    "${icon_base}-64.svg" "${icon_base}-128.svg")
set(iconset "${CMAKE_CURRENT_BINARY_DIR}/musikcube.iconset")
set(app_icon "${CMAKE_CURRENT_BINARY_DIR}/resources/musikcube.icns")
add_custom_command(OUTPUT "${app_icon}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/resources" "${iconset}"
    COMMAND carbon-icon-render "${icon_base}" "${iconset}"
    COMMAND iconutil -c icns "${iconset}" -o "${app_icon}"
    DEPENDS carbon-icon-render ${icon_sources} "${CMAKE_CURRENT_LIST_FILE}" VERBATIM)
add_custom_target(carbon-icon DEPENDS "${app_icon}")

include(CTest)
add_subdirectory(../shared/smart-playlists smart-playlists)
set(carbon_sources
    main.mm Sidebar.mm Browser.mm Connections.mm LibraryBar.mm Player.mm PlaylistEditor.mm SmartRuleTable.mm SmartPlaylistEditor.mm
    Docking.mm Drag.mm TrackResults.mm Extras.mm Theme.mm ControlStyle.mm Equalizer.mm Settings.mm Preferences.mm PluginSettings.mm)
add_executable(musikcube-carbon ${carbon_sources})
add_dependencies(musikcube-carbon carbon-icon)
set_target_properties(musikcube-carbon PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES
    BUILD_WITH_INSTALL_RPATH YES
    INSTALL_RPATH "@executable_path/musikcore;@executable_path/musikcore/lib;@executable_path/../Resources/musikcore;@executable_path/../Resources/musikcore/lib")
target_compile_options(musikcube-carbon PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
target_include_directories(musikcube-carbon PRIVATE "${MUSIKCORE_SDK}/include")
target_link_libraries(musikcube-carbon PRIVATE smart-rules "${runtime}/libmusikcore.dylib" "-framework AppKit" "-framework QuartzCore")
if(BUILD_TESTING)
    file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/../wtl/themes" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/resources/wtl")
    add_executable(carbon-check EXCLUDE_FROM_ALL ${carbon_sources} tests/check.mm)
    add_dependencies(carbon-check carbon-icon smart-rules-test)
    set_target_properties(carbon-check PROPERTIES OBJCXX_STANDARD 17 BUILD_RPATH "${runtime};${runtime}/lib")
    target_compile_options(carbon-check PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_compile_definitions(carbon-check PRIVATE CARBON_TEST)
    target_include_directories(carbon-check PRIVATE "${MUSIKCORE_SDK}/include" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(carbon-check PRIVATE smart-rules "${runtime}/libmusikcore.dylib" "-framework AppKit" "-framework QuartzCore")
    add_custom_command(TARGET carbon-check POST_BUILD COMMAND "${CMAKE_COMMAND}" -E create_symlink
        "${runtime}" "$<TARGET_FILE_DIR:carbon-check>/musikcore")
    add_test(NAME carbon.library COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.py" "$<TARGET_FILE:carbon-check>")
    set_tests_properties(carbon.library PROPERTIES TIMEOUT 60)
endif()
