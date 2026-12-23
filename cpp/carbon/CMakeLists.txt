cmake_minimum_required(VERSION 3.21)
project(musikcube-carbon LANGUAGES CXX OBJCXX)
set(MUSIKCORE_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../build/sdk" CACHE PATH "Installed macOS SDK")
set(runtime "${MUSIKCORE_SDK}/share/musikcube")
if(NOT EXISTS "${runtime}/libmusikcore.dylib" OR NOT IS_DIRECTORY "${runtime}/plugins")
    message(FATAL_ERROR "Stage the macOS SDK first or set MUSIKCORE_SDK.")
endif()
set(app_icon "${CMAKE_CURRENT_BINARY_DIR}/resources/musikcube.icns")
set(wtl_icon "${CMAKE_CURRENT_SOURCE_DIR}/../wtl/icons/musikCube.ico")
add_custom_command(OUTPUT "${app_icon}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/resources"
    COMMAND sips -s format icns "${wtl_icon}" --out "${app_icon}"
    DEPENDS "${wtl_icon}" VERBATIM)
add_custom_target(carbon-icon DEPENDS "${app_icon}")
include(CTest)
add_subdirectory(../shared/smart-playlists smart-playlists)
set(carbon_sources
    main.mm Browser.mm Connections.mm LibraryBar.mm Player.mm PlaylistEditor.mm SmartRuleTable.mm SmartPlaylistEditor.mm
    Docking.mm Drag.mm TrackResults.mm Extras.mm Theme.mm Equalizer.mm Settings.mm PluginSettings.mm)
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
