# Keep this development cache separate from the full build and install targets.
if(NOT WIN32)
    message(FATAL_ERROR "UDAW_FAST_UI requires Windows")
endif()
set_target_properties(MyDaw PROPERTIES EXCLUDE_FROM_ALL TRUE)
set_target_properties(uDAWTests PROPERTIES EXCLUDE_FROM_ALL FALSE)
add_dependencies(uDAWTests MyDawLocalizationFiles)

# A warmed full Windows development cache can reuse its compiled runner
# objects unchanged. Fresh UI trees default to precompiled JUCE headers.
option(UDAW_UI_PCH "Use the UI-only MSVC precompiled headers and editor flags" ON)
if(MSVC AND UDAW_UI_PCH)
    # JUCE compiles its own modules with special include order and definitions.
    # Only precompile stable dependencies for the host editor and its UI tests.
    file(GLOB moduleSources "${JUCE_SOURCE_DIR}/modules/juce_*/*.cpp")
    set_source_files_properties(${moduleSources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    get_target_property(hostSources uDAWTests SOURCES)
    # Reuse the parsed editor declarations only in files that already start
    # with Editor.h. Unrelated sources must keep their own include order.
    foreach(source IN LISTS hostSources)
        if(source MATCHES "(^|/)Source/Daw/(Editor|Tests/Window)/[^/]+[.]cpp$" AND
           NOT source MATCHES "/Editor/Editor[.]cpp$")
            get_filename_component(sourcePath "${source}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
            file(STRINGS "${sourcePath}" firstLine LIMIT_COUNT 1)
            if(firstLine MATCHES [=[^#include "(../../Editor/)?Editor[.]h"]=])
                continue()
            endif()
        endif()
        set_source_files_properties("${source}" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    endforeach()
    set_source_files_properties(Source/Daw/Editor/Editor.cpp PROPERTIES COMPILE_OPTIONS "/Od;/Ob0")
    target_precompile_headers(uDAWTests PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_LIST_DIR}/Editor/Editor.h>")
endif()

# Refresh provenance even when git HEAD changes without a CMake reconfigure.
find_package(Git REQUIRED)
set(stamp "${CMAKE_CURRENT_BINARY_DIR}/preview-stamp/PreviewRevision.h")
add_custom_target(uDAWPreviewRevision
    COMMAND "${CMAKE_COMMAND}" "-DGIT=${GIT_EXECUTABLE}" "-DROOT=${CMAKE_SOURCE_DIR}" "-DSTAMP=${stamp}"
            -P "${CMAKE_CURRENT_LIST_DIR}/PreviewRevision.cmake"
    BYPRODUCTS "${stamp}" "${stamp}.txt"
    VERBATIM)
add_dependencies(uDAWTests uDAWPreviewRevision)
set_property(SOURCE Source/Daw/Application/AboutView.cpp APPEND PROPERTY
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/preview-stamp")
set_property(SOURCE Source/Daw/Application/AboutView.cpp APPEND PROPERTY COMPILE_DEFINITIONS UDAW_PREVIEW)

# With no test switch the runner enters the normal host startup path.
# Launch a copy so Windows leaves the linker output unlocked on the next edit.
add_custom_target(uDAWPreview
    COMMAND "${CMAKE_COMMAND}" "-DHOST=$<TARGET_FILE:uDAWTests>" "-DSTAMP=${stamp}"
            -P "${CMAKE_CURRENT_LIST_DIR}/Preview.cmake"
    DEPENDS uDAWTests
    VERBATIM)

enable_testing()
add_test(NAME MyDawMainSpacing COMMAND uDAWTests --main-spacing-test)
set_tests_properties(MyDawMainSpacing PROPERTIES
    ENVIRONMENT "UDAW_OVERVIEW_SCREENSHOT=${CMAKE_CURRENT_BINARY_DIR}/main-spacing.png")
add_test(NAME MyDawLocalization COMMAND uDAWTests --localization-test)
add_test(NAME MyDawMenuLayout COMMAND uDAWTests --menu-layout-test)
add_test(NAME MyDawShortcuts COMMAND uDAWTests --shortcut-test)
