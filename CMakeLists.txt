cmake_minimum_required(VERSION 3.22)
project(uDAW VERSION 0.7.50 LANGUAGES C CXX)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.12
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

FetchContent_Declare(Minihost
    GIT_REPOSITORY https://github.com/shakfu/minihost.git
    GIT_TAG 5fd9e07463343d38f16f8070281c390f28e628f1
    SOURCE_SUBDIR adapter-only)
FetchContent_MakeAvailable(Minihost)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/minihost-headers/minihost_version.h"
    CONTENT "#pragma once\n#define MINIHOST_VERSION \"0.14.0\"\n")

FetchContent_Declare(Ogg
    GIT_REPOSITORY https://github.com/xiph/ogg.git
    GIT_TAG v1.3.6
    GIT_SHALLOW TRUE)
FetchContent_Declare(Opus
    GIT_REPOSITORY https://github.com/xiph/opus.git
    GIT_TAG v1.6.1
    GIT_SHALLOW TRUE)
FetchContent_Declare(OpusFile
    GIT_REPOSITORY https://github.com/xiph/opusfile.git
    GIT_TAG v0.12
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(Ogg Opus OpusFile)

FetchContent_Declare(Miniz
    GIT_REPOSITORY https://github.com/richgel999/miniz.git
    GIT_TAG 3.1.2
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR sources-only)
FetchContent_MakeAvailable(Miniz)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/miniz-headers/miniz_export.h" CONTENT "#pragma once\n#define MINIZ_EXPORT\n")
add_library(uDAWMiniz STATIC "${miniz_SOURCE_DIR}/miniz.c" "${miniz_SOURCE_DIR}/miniz_zip.c"
    "${miniz_SOURCE_DIR}/miniz_tdef.c" "${miniz_SOURCE_DIR}/miniz_tinfl.c")
target_include_directories(uDAWMiniz SYSTEM PRIVATE "${miniz_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/miniz-headers")
target_compile_definitions(uDAWMiniz PRIVATE MINIZ_NO_STDIO MINIZ_NO_ZLIB_APIS MINIZ_NO_ZLIB_COMPATIBLE_NAMES)

# Only use the header-only DSP libraries. Their build projects require newer CMake.
FetchContent_Declare(SignalsmithStretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG 1.4.0
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR headers-only)
FetchContent_Declare(SignalsmithLinear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG 0.6.4
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR headers-only)
FetchContent_MakeAvailable(SignalsmithStretch SignalsmithLinear)

include(Source/Inserts/NamLoader/NamDependencies.cmake)

# OpusFile 0.12 ships an Autotools build. Use its local-file decoder sources.
add_library(uDAWOpusFile STATIC
    "${opusfile_SOURCE_DIR}/src/info.c"
    "${opusfile_SOURCE_DIR}/src/internal.c"
    "${opusfile_SOURCE_DIR}/src/opusfile.c"
    "${opusfile_SOURCE_DIR}/src/stream.c")
target_include_directories(uDAWOpusFile SYSTEM PUBLIC "${opusfile_SOURCE_DIR}/include")
target_link_libraries(uDAWOpusFile PUBLIC Ogg::ogg Opus::opus)

function(udaw_track_windows_resources target)
    if(WIN32)
        # JUCE's resource generator reads the target info but does not track it as an input.
        get_target_property(generated_code ${target} JUCE_GENERATED_SOURCES_DIRECTORY)
        get_target_property(target_info ${target} JUCE_INFO_FILE)
        add_custom_command(OUTPUT "${generated_code}/${target}_resources.rc" APPEND DEPENDS "${target_info}")
    endif()
endfunction()

juce_add_gui_app(MyDaw PRODUCT_NAME "uDAW" ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/uDAW.png")
udaw_track_windows_resources(MyDaw)
juce_add_gui_app(uDAWTests PRODUCT_NAME "uDAWTests")
# The test runner uses the same build-tree resources as the app.
get_target_property(dawRuntimeDirectory MyDaw RUNTIME_OUTPUT_DIRECTORY)
set_target_properties(uDAWTests PROPERTIES EXCLUDE_FROM_ALL TRUE RUNTIME_OUTPUT_DIRECTORY "${dawRuntimeDirectory}")
target_compile_definitions(uDAWTests PRIVATE UDAW_ENABLE_TESTS=1)
if(MSVC)
    # The workflow tests can nest multiple project snapshots on the main thread.
    target_link_options(uDAWTests PRIVATE /STACK:4194304)
endif()
option(UDAW_FAST_UI "Build a Windows host UI test runner without the release bundle" OFF)
if(NOT UDAW_FAST_UI)
    add_dependencies(uDAWTests MyDaw)
endif()
juce_add_binary_data(MyDawAssets SOURCES Assets/uDAW.png Assets/ReverbLabEnamel.png)
set(pluginCapabilitiesFile "${CMAKE_CURRENT_SOURCE_DIR}/Source/Inserts/PluginCapabilities.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${pluginCapabilitiesFile}")
file(READ "${pluginCapabilitiesFile}" pluginCapabilities)
juce_add_binary_data(uDAWPluginCapabilities HEADER_NAME PluginCapabilityData.h NAMESPACE PluginCapabilityData
    SOURCES "${pluginCapabilitiesFile}")
juce_add_binary_data(uDAWStartupAssets HEADER_NAME StartupData.h NAMESPACE StartupData SOURCES Assets/Tryzub.svg)
juce_add_binary_data(uDAWAcousticSpaceAssets HEADER_NAME AcousticSpaceData.h NAMESPACE AcousticSpaceData
    SOURCES Assets/AcousticSpaceDiagrams.png Assets/AcousticSpaceThumbnails.png)
if(MSVC)
    # Let the Release linker discard each unreferenced asset in the common UI archive.
    target_compile_options(MyDawAssets PRIVATE "$<$<CONFIG:Release>:/Gw>")
endif()
juce_add_binary_data(uDAWTokyoRailAudio HEADER_NAME TokyoRailAudioData.h NAMESPACE TokyoRailAudioData
    SOURCES Assets/TokyoRailJoints.pcm Assets/TokyoRailLocal.pcm Assets/TokyoRailExpress.pcm Assets/TokyoStreetTraffic.pcm Assets/TokyoRailCredits.txt Assets/TokyoCrosswalkCrowd.pcm
        Assets/TokyoCrosswalkPiyo.pcm Assets/TokyoCrosswalkCuckoo.pcm)
juce_add_binary_data(uDAWKyotoAudio HEADER_NAME KyotoAudioData.h NAMESPACE KyotoAudioData
    SOURCES Assets/KyotoRecordingCredits.txt Assets/KyotoBamboo.pcm Assets/KyotoWater.pcm Assets/KyotoTempleFloor.pcm Assets/KyotoWind.pcm Assets/KyotoBowl.pcm Assets/KyotoChatter.pcm)
juce_add_binary_data(uDAWReinisfjaraAudio HEADER_NAME ReinisfjaraAudioData.h NAMESPACE ReinisfjaraAudioData
    SOURCES Assets/ReynisfjaraVikSurf.pcm Assets/ReynisfjaraBeachGust.pcm Assets/ReynisfjaraRecordingCredits.txt)
file(GLOB soundscapeFieldClips CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/FieldScenes/*/*.adpcm")
juce_add_binary_data(uDAWSoundscapeFieldAudio HEADER_NAME SoundscapeFieldAudioData.h NAMESPACE SoundscapeFieldAudioData
    SOURCES ${soundscapeFieldClips})
if(MSVC)
    target_compile_options(uDAWSoundscapeFieldAudio PRIVATE "$<$<CONFIG:Release>:/Gw>")
endif()
set_target_properties(MyDaw PROPERTIES OUTPUT_NAME "uDAW")
add_custom_target(MyDawLocalizationFiles
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/languages" "$<TARGET_FILE_DIR:MyDaw>/languages"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/project-exchange.py" "$<TARGET_FILE_DIR:MyDaw>/project-exchange.py"
    VERBATIM)
add_dependencies(MyDaw MyDawLocalizationFiles)
add_dependencies(uDAWTests MyDawLocalizationFiles)
include(Source/Daw/Sources.cmake)
set(minihostClap "${minihost_SOURCE_DIR}/projects/libminihost")
set_property(SOURCE "${minihostClap}/minihost_clap.cpp" APPEND PROPERTY INCLUDE_DIRECTORIES
    "${minihost_SOURCE_DIR}/projects/clap/include" "${CMAKE_CURRENT_BINARY_DIR}/minihost-headers")
set_property(SOURCE Source/Daw/Application/App.cpp Source/Daw/DawProject.cpp APPEND PROPERTY COMPILE_DEFINITIONS UDAW_VERSION="${PROJECT_VERSION}")
set_property(SOURCE Source/Daw/Project/ProjectArchive.cpp Source/Daw/DawProject.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
    "${miniz_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/miniz-headers")
set_property(SOURCE Source/Daw/Project/ProjectArchive.cpp Source/Daw/DawProject.cpp APPEND PROPERTY COMPILE_DEFINITIONS MINIZ_NO_STDIO MINIZ_NO_ZLIB_APIS MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
if(APPLE)
    enable_language(OBJCXX)
endif()
foreach(app IN ITEMS MyDaw uDAWTests)
    target_sources(${app} PRIVATE "${minihostClap}/minihost_clap.cpp")
    if(APPLE)
        target_sources(${app} PRIVATE "${minihostClap}/minihost_clap_bundle_mac.cpp" "${minihostClap}/minihost_clap_gui_mac.mm")
    endif()
    target_include_directories(${app} SYSTEM PRIVATE "${signalsmithstretch_SOURCE_DIR}/include" "${signalsmithlinear_SOURCE_DIR}/include")
    target_compile_features(${app} PRIVATE cxx_std_20)
    target_compile_definitions(${app} PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_WASAPI=1 JUCE_ASIO=$<BOOL:${WIN32}> JUCE_PLUGINHOST_VST3=1)
    target_link_libraries(${app} PRIVATE
        MyDawAssets uDAWStartupAssets uDAWAcousticSpaceAssets uDAWPluginCapabilities uDAWOpusFile uDAWMiniz
        juce::juce_gui_basics juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_processors
        juce::juce_audio_utils juce::juce_osc juce::juce_dsp juce::juce_cryptography
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    if(WIN32)
        target_link_libraries(${app} PRIVATE advapi32 comctl32 dwmapi ole32 mmdevapi uuid psapi mfplat mfreadwrite mfuuid uxtheme)
    endif()
endforeach()

enable_testing()
add_test(NAME MyDawLocalizationSourceKeys
    COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-translation-coverage.cmake")

if(UDAW_FAST_UI)
    include(Source/Daw/FastUi.cmake)
    return()
endif()

add_custom_command(TARGET MyDaw POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:MyDaw>/licenses"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${minihost_SOURCE_DIR}/LICENSE" "$<TARGET_FILE_DIR:MyDaw>/licenses/Minihost-GPL.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${minihost_SOURCE_DIR}/projects/clap/LICENSE" "$<TARGET_FILE_DIR:MyDaw>/licenses/CLAP-MIT.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Assets/TokyoRailCredits.txt" "$<TARGET_FILE_DIR:MyDaw>/licenses/TokyoRailCredits.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Assets/KyotoRecordingCredits.txt" "$<TARGET_FILE_DIR:MyDaw>/licenses/KyotoRecordingCredits.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Assets/ReynisfjaraRecordingCredits.txt" "$<TARGET_FILE_DIR:MyDaw>/licenses/ReynisfjaraRecordingCredits.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${ogg_SOURCE_DIR}/COPYING" "$<TARGET_FILE_DIR:MyDaw>/licenses/Ogg.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${opus_SOURCE_DIR}/COPYING" "$<TARGET_FILE_DIR:MyDaw>/licenses/Opus.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${opusfile_SOURCE_DIR}/COPYING" "$<TARGET_FILE_DIR:MyDaw>/licenses/OpusFile.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${miniz_SOURCE_DIR}/LICENSE" "$<TARGET_FILE_DIR:MyDaw>/licenses/Miniz.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${signalsmithstretch_SOURCE_DIR}/LICENSE.txt" "$<TARGET_FILE_DIR:MyDaw>/licenses/SignalsmithStretch.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${signalsmithlinear_SOURCE_DIR}/LICENSE.txt" "$<TARGET_FILE_DIR:MyDaw>/licenses/SignalsmithLinear.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${namcore_SOURCE_DIR}/LICENSE" "$<TARGET_FILE_DIR:MyDaw>/licenses/NeuralAmpModelerCore.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${namaudiodsp_SOURCE_DIR}/LICENSE" "$<TARGET_FILE_DIR:MyDaw>/licenses/AudioDSPTools.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${namaudiodsp_SOURCE_DIR}/dsp/ResamplingContainer/ResamplingContainer.h" "$<TARGET_FILE_DIR:MyDaw>/licenses/AudioDSPTools-ResamplingContainer-notices.h"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${namaudiodsp_SOURCE_DIR}/dsp/ResamplingContainer/Dependencies/LanczosResampler.h" "$<TARGET_FILE_DIR:MyDaw>/licenses/AudioDSPTools-LanczosResampler-notices.h"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${namaudiodsp_SOURCE_DIR}/dsp/ResamplingContainer/Dependencies/WDL/heapbuf.h" "$<TARGET_FILE_DIR:MyDaw>/licenses/WDL-heapbuf-notices.h"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${namaudiodsp_SOURCE_DIR}/dsp/ResamplingContainer/Dependencies/WDL/ptrlist.h" "$<TARGET_FILE_DIR:MyDaw>/licenses/WDL-ptrlist-notices.h"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${nameigen_SOURCE_DIR}/COPYING.MPL2" "$<TARGET_FILE_DIR:MyDaw>/licenses/Eigen.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${namjson_SOURCE_DIR}/LICENSE.MIT" "$<TARGET_FILE_DIR:MyDaw>/licenses/NlohmannJson.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/LICENSE.md" "$<TARGET_FILE_DIR:MyDaw>/licenses/JUCE.md"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_audio_devices/native/asio/LICENSE.txt" "$<TARGET_FILE_DIR:MyDaw>/licenses/ASIO.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt" "$<TARGET_FILE_DIR:MyDaw>/licenses/VST3.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/LV2_SDK/lv2/COPYING" "$<TARGET_FILE_DIR:MyDaw>/licenses/LV2.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_audio_formats/codecs/flac/Flac Licence.txt" "$<TARGET_FILE_DIR:MyDaw>/licenses/FLAC.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt" "$<TARGET_FILE_DIR:MyDaw>/licenses/Vorbis.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_graphics/fonts/harfbuzz/COPYING" "$<TARGET_FILE_DIR:MyDaw>/licenses/HarfBuzz.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_graphics/unicode/sheenbidi/LICENSE" "$<TARGET_FILE_DIR:MyDaw>/licenses/SheenBidi.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_core/zip/zlib/README" "$<TARGET_FILE_DIR:MyDaw>/licenses/zlib.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_graphics/image_formats/jpglib/README" "$<TARGET_FILE_DIR:MyDaw>/licenses/JPEG.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${JUCE_SOURCE_DIR}/modules/juce_graphics/image_formats/pnglib/LICENSE" "$<TARGET_FILE_DIR:MyDaw>/licenses/libpng.txt"
    VERBATIM)

if(APPLE)
    # Each app bundle has its own executable directory.
    add_custom_command(TARGET uDAWTests POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "$<TARGET_FILE_DIR:MyDaw>/Plugins" "$<TARGET_FILE_DIR:uDAWTests>/Plugins"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "$<TARGET_FILE_DIR:MyDaw>/languages" "$<TARGET_FILE_DIR:uDAWTests>/languages"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE_DIR:MyDaw>/project-exchange.py" "$<TARGET_FILE_DIR:uDAWTests>/project-exchange.py"
        VERBATIM)
endif()
install(FILES scripts/project-exchange.py DESTINATION . COMPONENT uDAWPortable)
install(TARGETS MyDaw RUNTIME DESTINATION . COMPONENT uDAWPortable)
if(WIN32)
    include(Source/Updater/Updater.cmake)
endif()

function(udaw_bundle_vst3 target)
    target_sources(${target} PRIVATE Source/Shared/Ui/PluginValueButton.cpp)
    target_link_libraries(${target} PRIVATE MyDawAssets)
    udaw_track_windows_resources(${target})
    add_dependencies(MyDaw ${target}_VST3)
    get_target_property(bundle ${target}_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
    get_filename_component(bundle_name "${bundle}" NAME)
    get_target_property(product ${target} JUCE_PRODUCT_NAME)
    string(JSON capability GET "${pluginCapabilities}" "${product}")
    string(JSON capability SET "${capability}" name "\"${product}\"")
    set(capabilityFile "${CMAKE_CURRENT_BINARY_DIR}/capabilities/${target}.json")
    file(CONFIGURE OUTPUT "${capabilityFile}" CONTENT "${capability}\n" @ONLY)
    set(metadataInputs "${capabilityFile}")
    add_custom_command(TARGET ${target}_VST3 POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${bundle}/Contents/Resources"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${capabilityFile}" "${bundle}/Contents/Resources/udaw-capabilities.json"
        VERBATIM)
    get_target_property(pluginSources ${target} SOURCES)
    foreach(pluginSource IN LISTS pluginSources)
        get_filename_component(pluginSourcePath "${pluginSource}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(pluginSourcePath MATCHES "/Source/Inserts/.+/[^/]+\\.cpp$" AND EXISTS "${pluginSourcePath}")
            get_filename_component(pluginSourceDirectory "${pluginSourcePath}" DIRECTORY)
            set(agentFile "${pluginSourceDirectory}/${target}.agent.json")
            if(EXISTS "${agentFile}")
                list(APPEND metadataInputs "${agentFile}")
                add_custom_command(TARGET ${target}_VST3 POST_BUILD
                    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${agentFile}" "${bundle}/Contents/Resources/udaw-agent.json"
                    VERBATIM)
                break()
            endif()
        endif()
    endforeach()
    if(NOT CMAKE_GENERATOR MATCHES "Visual Studio")
        set_property(TARGET ${target}_VST3 APPEND PROPERTY LINK_DEPENDS ${metadataInputs})
    endif()
    add_custom_command(TARGET ${target}_VST3 POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${bundle}" "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/${bundle_name}"
        VERBATIM)
    if(WIN32)
        set(staged "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/${bundle_name}/Contents/Resources")
        set(metadataCopies)
        foreach(input IN LISTS metadataInputs)
            if(input STREQUAL capabilityFile)
                set(name udaw-capabilities.json)
            else()
                set(name udaw-agent.json)
            endif()
            set(canonical "${bundle}/Contents/Resources/${name}")
            list(APPEND metadataCopies
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${input}" "${canonical}"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${input}" "${staged}/${name}")
            set_property(GLOBAL APPEND PROPERTY UDAW_METADATA_TEST_FILES "${input}" "${canonical}" "${staged}/${name}")
        endforeach()
        if(CMAKE_GENERATOR MATCHES "Visual Studio")
            # LINK_DEPENDS is ignored by Visual Studio. Update the two copies
            # when their inputs change even when the VST3 binary is current.
            set(stamp "${CMAKE_CURRENT_BINARY_DIR}/capabilities/${target}-$<CONFIG>.stamp")
            add_custom_command(OUTPUT "${stamp}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${bundle}/Contents/Resources" "${staged}"
                ${metadataCopies}
                COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
                DEPENDS ${metadataInputs} VERBATIM)
            target_sources(${target}_VST3 PRIVATE "${stamp}")
        endif()
    endif()
    if(NOT target STREQUAL "uDAWPedalboard" AND NOT target STREQUAL "uDAWAmpStudio")
        install(DIRECTORY "${bundle}" DESTINATION Plugins/Inserts COMPONENT uDAWPortable)
    endif()
endfunction()

include(Source/Inserts/Targets.cmake)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/languages" "$<TARGET_FILE_DIR:MyDaw>/licenses"
    DESTINATION . COMPONENT uDAWPortable)
install(FILES
    docs/getting-started.md
    docs/troubleshooting.md
    docs/components.md
    docs/control-surface-and-scaling.md
    docs/menu-map.md
    docs/projects-and-export.md
    docs/cubase-migration.md
    docs/recording-and-editing.md
    docs/midi-and-arrangement.md
    docs/mixing-and-effects.md
    docs/performance-and-settings.md
    docs/compatibility.md
    docs/classic-guitar-pedals.md
    docs/pedal-settings.md
    docs/production-effects.md
    DESTINATION docs COMPONENT uDAWPortable)
include(docs/guide-images.cmake)
install(FILES ${udawGuideImages} DESTINATION docs/images COMPONENT uDAWPortable)
install(FILES Portable.md DESTINATION . RENAME README.md COMPONENT uDAWPortable)
install(FILES RHYTHM_STYLES.md CHANGELOG.md LICENSE DESTINATION . COMPONENT uDAWPortable)

juce_add_console_app(uDAWSoundscapeDspTest PRODUCT_NAME "uDAW Soundscape DSP Test")
set_target_properties(uDAWSoundscapeDspTest PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(uDAWSoundscapeDspTest PRIVATE
    Source/Daw/SoundscapeDspTest.cpp
    Source/Inserts/CitySoundscapes/KyotoRecording.cpp
    Source/Inserts/CitySoundscapes/TokyoRailRecording.cpp
    Source/Shared/Ui/PluginPresetPanel.cpp
    Source/Shared/Ui/PluginValueButton.cpp
    Source/Shared/Ui/UiLanguage.cpp)
target_compile_features(uDAWSoundscapeDspTest PRIVATE cxx_std_20)
target_compile_definitions(uDAWSoundscapeDspTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(uDAWSoundscapeDspTest PRIVATE
    MyDawAssets uDAWTokyoRailAudio uDAWKyotoAudio uDAWReinisfjaraAudio uDAWSoundscapeFieldAudio
    juce::juce_audio_formats juce::juce_audio_processors juce::juce_gui_basics juce::juce_dsp
    juce::juce_recommended_config_flags)
add_test(NAME uDAWSoundscapeDsp COMMAND uDAWSoundscapeDspTest)
if(WIN32)
    get_property(metadataFiles GLOBAL PROPERTY UDAW_METADATA_TEST_FILES)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/metadata-files-$<CONFIG>.txt"
        CONTENT "$<JOIN:${metadataFiles},\n>\n")
    add_test(NAME MyDawBundledMetadata COMMAND "${CMAKE_COMMAND}"
        "-Dfiles=${CMAKE_CURRENT_BINARY_DIR}/metadata-files-$<CONFIG>.txt"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-bundled-metadata.cmake")
endif()
if(WIN32)
    add_executable(uDAWProcessLoopbackTest EXCLUDE_FROM_ALL
        Source/Daw/Tests/WindowsProcessLoopbackTest.cpp Source/Daw/WindowsProcessLoopback.cpp)
    target_compile_features(uDAWProcessLoopbackTest PRIVATE cxx_std_20)
    target_link_libraries(uDAWProcessLoopbackTest PRIVATE mmdevapi ole32 user32 uuid)
    add_dependencies(uDAWTests uDAWProcessLoopbackTest)
    # Only identity and recursion policy runs unattended. The audio check uses
    # --isolation and starts two synthetic sources explicitly.
    add_test(NAME MyDawProcessLoopbackPolicy COMMAND uDAWProcessLoopbackTest --policy)
endif()
add_test(NAME MyDawSmoke COMMAND uDAWTests --self-test)
add_test(NAME MyDawProjectRoundTrip COMMAND uDAWTests --project-test)
add_test(NAME MyDawProjectExchange COMMAND uDAWTests --dawproject-test)
add_test(NAME MyDawAAFProjectExchange COMMAND uDAWTests --timeline-exchange-test .aaf)
add_test(NAME MyDawOpenTimelineIOProjectExchange COMMAND uDAWTests --timeline-exchange-test .otio)
add_test(NAME MyDawArdourProjectExchange COMMAND uDAWTests --timeline-exchange-test .ardour)
set_tests_properties(MyDawAAFProjectExchange MyDawOpenTimelineIOProjectExchange MyDawArdourProjectExchange
    PROPERTIES TIMEOUT 60 LABELS ProjectExchange)
add_test(NAME MyDawStudio COMMAND uDAWTests --studio-test)
add_test(NAME MyDawGuitarRigRecordingAndExport COMMAND uDAWTests --guitar-rig-recording-test)
add_test(NAME MyDawGuitarRigLevelMatchedAB COMMAND uDAWTests --guitar-rig-level-matched-test)
set_tests_properties(MyDawGuitarRigRecordingAndExport MyDawGuitarRigLevelMatchedAB PROPERTIES TIMEOUT 60)
add_test(NAME MyDawTransport COMMAND uDAWTests --transport-test)
add_test(NAME MyDawWorkflows COMMAND uDAWTests --workflow-test)
foreach(kind fx synth)
    set(fixture "uDAWClapTest_${kind}")
    add_library(${fixture} MODULE EXCLUDE_FROM_ALL "${minihost_SOURCE_DIR}/projects/test_plugin/clap/minihost_test_clap.c")
    target_include_directories(${fixture} PRIVATE "${minihost_SOURCE_DIR}/projects/clap/include")
    set_target_properties(${fixture} PROPERTIES PREFIX "" SUFFIX ".clap" C_STANDARD 11 C_STANDARD_REQUIRED TRUE
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/clap-fixtures")
    if(kind STREQUAL "synth")
        target_compile_definitions(${fixture} PRIVATE MINIHOST_TEST_SYNTH=1)
    endif()
    add_dependencies(uDAWTests ${fixture})
endforeach()
add_test(NAME MyDawCLAP COMMAND uDAWTests --clap-host-test "$<TARGET_FILE_DIR:uDAWClapTest_fx>")
set_tests_properties(MyDawCLAP PROPERTIES
    ENVIRONMENT "CLAP_PATH=$<TARGET_FILE_DIR:uDAWClapTest_fx>")
add_test(NAME MyDawPluginProject COMMAND uDAWTests --plugin-project-test)
set_tests_properties(MyDawPluginProject PROPERTIES ENVIRONMENT "UDAW_TEST_NAM_EXAMPLES=${namcore_SOURCE_DIR}/example_models")
add_test(NAME MyDawGlassCurrent COMMAND uDAWTests --plugin-test "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/uDAW Glass Current.vst3")
add_test(NAME MyDawSoundMeadowAmpStudio COMMAND uDAWTests --plugin-test
    "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/uDAW Sound Meadow Amp Studio.vst3")
add_test(NAME MyDawSoundMeadowPedalboard COMMAND uDAWTests --plugin-test
    "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/uDAW Sound Meadow Pedalboard.vst3")
function(udaw_test_effect_recall target product variable)
    add_test(NAME MyDaw${target} COMMAND uDAWTests --plugin-test
        "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/uDAW ${product}.vst3")
    set(state "${variable}=${CMAKE_CURRENT_BINARY_DIR}/previews/${target}-test-state.bin")
    set_tests_properties(uDAW${target}Tests PROPERTIES FIXTURES_SETUP ${target}CustomState ENVIRONMENT "${state}")
    set_tests_properties(MyDaw${target} PROPERTIES FIXTURES_REQUIRED ${target}CustomState ENVIRONMENT "${state}")
endfunction()
udaw_test_effect_recall(GraphicEQ32 "Graphic EQ 32" UDAW_GRAPHIC_EQ_32_TEST_STATE)
udaw_test_effect_recall(MemoryMosaic "Memory Mosaic" UDAW_CREATIVE_TEST_STATE)
udaw_test_effect_recall(PrismChoir "Prism Choir" UDAW_CREATIVE_TEST_STATE)
udaw_test_effect_recall(OrbitTheatre "Orbit Theatre" UDAW_CREATIVE_TEST_STATE)
udaw_test_effect_recall(GlassComet "Glass Comet" UDAW_CREATIVE_TEST_STATE)
udaw_test_effect_recall(OrbitLoom "Orbit Loom" UDAW_CREATIVE_TEST_STATE)
udaw_test_effect_recall(RadioWave "Radio Wave" UDAW_RADIO_WAVE_TEST_STATE)
udaw_test_effect_recall(SmoozyBoard "Smoozy Board" UDAW_SMOOZY_BOARD_TEST_STATE)
add_test(NAME MyDawVocalSlicer COMMAND uDAWTests --plugin-test
    "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/uDAW Vocal Slicer.vst3")
set_tests_properties(uDAWVocalSlicerTests PROPERTIES
    FIXTURES_SETUP VocalSlicerCustomState
    ENVIRONMENT "UDAW_VOCAL_SLICER_TEST_STATE=${CMAKE_CURRENT_BINARY_DIR}/previews/VocalSlicer-test-state.bin")
set_tests_properties(MyDawVocalSlicer PROPERTIES
    FIXTURES_REQUIRED VocalSlicerCustomState
    ENVIRONMENT "UDAW_VOCAL_SLICER_TEST_STATE=${CMAKE_CURRENT_BINARY_DIR}/previews/VocalSlicer-test-state.bin")
add_test(NAME MyDawPreferences COMMAND uDAWTests --preferences-test)
add_test(NAME MyDawRecordingInputs COMMAND uDAWTests --input-test)
add_test(NAME MyDawAICommands COMMAND uDAWTests --ai-test)
add_test(NAME MyDawLocalization COMMAND uDAWTests --localization-test)
add_test(NAME MyDawMenuLayout COMMAND uDAWTests --menu-layout-test)
add_test(NAME MyDawShortcuts COMMAND uDAWTests --shortcut-test)
if(WIN32)
    add_test(NAME MyDawConsoleStress COMMAND uDAWTests --console-stress-test)
    set_tests_properties(MyDawConsoleStress PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE LABELS performance)
    add_test(NAME MyDawProjectSwitchWithOpenPluginEditors COMMAND uDAWTests --project-switch-workflow-test)
    set_tests_properties(MyDawProjectSwitchWithOpenPluginEditors PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
    add_test(NAME MyDawMainSpacing COMMAND uDAWTests --main-spacing-test)
    set_tests_properties(MyDawMainSpacing PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME MyDawWindow COMMAND uDAWTests --window-test)
    set_tests_properties(MyDawWindow PROPERTIES TIMEOUT 180)
    foreach(group RANGE 1 4)
        add_test(NAME MyDawPluginWindows${group} COMMAND uDAWTests --plugin-editor-test "--group=${group}")
        set_tests_properties(MyDawPluginWindows${group} PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    endforeach()
endif()
