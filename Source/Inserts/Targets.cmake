# Define the bundled VST3s in the root build directory so their artefact paths stay stable.

function(udaw_add_pedalboard_vst3 target version code bundle_id product source)
    juce_add_plugin(${target}
        VERSION ${version}
        COMPANY_NAME "uDAW"
        BUNDLE_ID "${bundle_id}"
        PLUGIN_MANUFACTURER_CODE Udaw
        PLUGIN_CODE ${code}
        PRODUCT_NAME "${product}"
        NEEDS_MIDI_INPUT TRUE
        FORMATS VST3
        VST3_CATEGORIES Fx Distortion
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(${target} PRIVATE "Source/Inserts/GuitarPedalboard/${source}"
        Source/Inserts/GuitarPedalboard/PedalboardFactoryPatches.cpp
        Source/Inserts/GuitarPedalboard/GuitarPedalboardEditor.cpp
        Source/Shared/PresetLibraryIo.cpp Source/Shared/Ui/UiLanguage.cpp Source/Shared/Ui/PluginPresetPanel.cpp)
    target_include_directories(${target} SYSTEM PRIVATE "${signalsmithlinear_SOURCE_DIR}/include")
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(${target} PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_dsp
        juce::juce_recommended_config_flags)
    udaw_bundle_vst3(${target})
endfunction()

udaw_add_pedalboard_vst3(uDAWPedalboard 1.11.12 GtPb "org.udaw.guitar-pedalboard" "uDAW Guitar Pedalboard" GuitarPedalboardPlugin.cpp)
udaw_add_pedalboard_vst3(uDAWSoundMeadow 1.0.14 IvCt "org.udaw.ivory-coast" "uDAW Sound Meadow Pedalboard" SoundMeadowPlugin.cpp)

juce_add_plugin(uDAWPulseGrid
    VERSION 1.0.5
    COMPANY_NAME "uDAW"
    BUNDLE_ID "org.udaw.pulse-grid"
    PLUGIN_MANUFACTURER_CODE Udaw
    PLUGIN_CODE PsGd
    PRODUCT_NAME "uDAW Pulse Grid"
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    VST3_CATEGORIES Instrument Drum
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(uDAWPulseGrid PRIVATE Source/Inserts/PulseGrid/PulseGridPlugin.cpp Source/Inserts/PulseGrid/PulseGrid.cpp Source/Shared/Ui/UiLanguage.cpp)
target_compile_features(uDAWPulseGrid PRIVATE cxx_std_20)
target_compile_definitions(uDAWPulseGrid PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(uDAWPulseGrid PRIVATE juce::juce_audio_processors juce::juce_gui_basics
    juce::juce_recommended_config_flags)

juce_add_plugin(uDAWCopperDuo
    VERSION 1.2.9
    COMPANY_NAME "uDAW"
    BUNDLE_ID "org.udaw.copper-duo"
    PLUGIN_MANUFACTURER_CODE Udaw
    PLUGIN_CODE CpDu
    PRODUCT_NAME "uDAW Copper Duo"
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(uDAWCopperDuo PRIVATE Source/Inserts/CopperDuo/CopperDuoPlugin.cpp Source/Inserts/CopperDuo/CopperDuo.cpp
    Source/Shared/PresetLibraryIo.cpp Source/Shared/Ui/UiLanguage.cpp)
target_compile_features(uDAWCopperDuo PRIVATE cxx_std_20)
target_compile_definitions(uDAWCopperDuo PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(uDAWCopperDuo PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_dsp
    juce::juce_recommended_config_flags)

juce_add_plugin(uDAWGlassCurrent
    VERSION 1.3.0
    COMPANY_NAME "uDAW"
    BUNDLE_ID "org.udaw.glass-current"
    PLUGIN_MANUFACTURER_CODE Udaw
    PLUGIN_CODE GlCr
    PRODUCT_NAME "uDAW Glass Current"
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(uDAWGlassCurrent PRIVATE Source/Inserts/GlassCurrent/GlassCurrentPlugin.cpp Source/Shared/PresetLibraryIo.cpp Source/Shared/Ui/UiLanguage.cpp)
target_compile_features(uDAWGlassCurrent PRIVATE cxx_std_20)
target_compile_definitions(uDAWGlassCurrent PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(uDAWGlassCurrent PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

function(udaw_add_amp_studio_vst3 target version code bundle_id product source)
    juce_add_plugin(${target}
        VERSION ${version}
        COMPANY_NAME "uDAW"
        BUNDLE_ID "${bundle_id}"
        PLUGIN_MANUFACTURER_CODE Udaw
        PLUGIN_CODE ${code}
        PRODUCT_NAME "${product}"
        FORMATS VST3
        VST3_CATEGORIES Fx Distortion
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(${target} PRIVATE "Source/Inserts/AmpStudio/${source}"
        Source/Inserts/AmpStudio/AmpStudioEditor.cpp Source/Inserts/AmpStudio/AmpHeadEditor.cpp
        Source/Shared/PresetLibraryIo.cpp Source/Shared/Ui/UiLanguage.cpp)
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(${target} PRIVATE juce::juce_audio_processors juce::juce_audio_formats
        juce::juce_gui_basics juce::juce_dsp juce::juce_recommended_config_flags)
endfunction()

udaw_add_amp_studio_vst3(uDAWAmpStudio 1.4.5 AmSt "org.udaw.amp-studio" "uDAW Amp Studio" AmpStudioPlugin.cpp)
udaw_add_amp_studio_vst3(uDAWSoundMeadowAmpStudio 1.1.28 SmAs "org.udaw.sound-meadow-amp-studio"
    "uDAW Sound Meadow Amp Studio" SoundMeadowAmpStudioPlugin.cpp)

juce_add_plugin(uDAWEchoChamber
    VERSION 1.1.7
    COMPANY_NAME "uDAW"
    BUNDLE_ID "org.udaw.echo-chamber"
    PLUGIN_MANUFACTURER_CODE Udaw
    PLUGIN_CODE EcCh
    PRODUCT_NAME "uDAW Echo Chamber"
    FORMATS VST3
    VST3_CATEGORIES Fx Delay
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(uDAWEchoChamber PRIVATE Source/Inserts/EchoChamber/EchoChamberPlugin.cpp Source/Shared/Ui/UiLanguage.cpp)
target_compile_features(uDAWEchoChamber PRIVATE cxx_std_20)
target_compile_definitions(uDAWEchoChamber PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(uDAWEchoChamber PRIVATE juce::juce_audio_processors juce::juce_gui_basics
    juce::juce_recommended_config_flags)

foreach(plugin IN ITEMS uDAWPulseGrid uDAWCopperDuo uDAWGlassCurrent uDAWAmpStudio uDAWSoundMeadowAmpStudio uDAWEchoChamber)
    udaw_bundle_vst3(${plugin})
endforeach()

function(udaw_add_effect_vst3 target version code bundle_id product category source)
    juce_add_plugin(${target}
        VERSION ${version}
        COMPANY_NAME "uDAW"
        BUNDLE_ID "${bundle_id}"
        PLUGIN_MANUFACTURER_CODE Udaw
        PLUGIN_CODE ${code}
        PRODUCT_NAME "${product}"
        FORMATS VST3
        VST3_CATEGORIES Fx ${category}
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(${target} PRIVATE "${source}" Source/Shared/Ui/UiLanguage.cpp)
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(${target} PRIVATE juce::juce_audio_processors juce::juce_gui_basics
        juce::juce_recommended_config_flags)
    udaw_bundle_vst3(${target})
endfunction()

udaw_add_effect_vst3(uDAWSpringTank 1.0.6 SpTk "org.udaw.spring-tank" "uDAW Spring Tank" Reverb Source/Inserts/SpringTank/SpringTankPlugin.cpp)
udaw_add_effect_vst3(uDAWReflectionSequencer 1.1.7 RfSq "org.udaw.reflection-sequencer" "uDAW Reflection Sequencer" Delay Source/Inserts/ReflectionSequencer/ReflectionSequencerPlugin.cpp)
udaw_add_effect_vst3(uDAWResonanceRoom 1.0.6 RsRm "org.udaw.resonance-room" "uDAW Resonance Room" Reverb Source/Inserts/ResonanceRoom/ResonanceRoomPlugin.cpp)
udaw_add_effect_vst3(uDAWAcousticSpaces 1.2.8 AcSp "org.udaw.acoustic-spaces" "uDAW Acoustic Spaces" Reverb Source/Inserts/AcousticSpaces/AcousticSpacesPlugin.cpp)
target_link_libraries(uDAWAcousticSpaces PRIVATE uDAWAcousticSpaceAssets)

udaw_add_effect_vst3(uDAWVinylCrackle 1.1.11 ViCr "org.udaw.vinyl-crackle" "uDAW Vinyl Crackle" Tools Source/Inserts/VinylCrackle/VinylCracklePlugin.cpp)

function(udaw_add_instrument_vst3 target version code identifier name source)
    juce_add_plugin(${target}
        VERSION ${version}
        COMPANY_NAME "uDAW"
        BUNDLE_ID "org.udaw.${identifier}"
        PLUGIN_MANUFACTURER_CODE Udaw
        PLUGIN_CODE ${code}
        PRODUCT_NAME "uDAW ${name}"
        FORMATS VST3
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        VST3_CATEGORIES Instrument Synth
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(${target} PRIVATE "${source}" Source/Shared/Ui/PluginPresetPanel.cpp Source/Shared/Ui/UiLanguage.cpp)
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(${target} PRIVATE juce::juce_audio_processors juce::juce_gui_basics
        juce::juce_recommended_config_flags)
    udaw_bundle_vst3(${target})
endfunction()

udaw_add_instrument_vst3(uDAWHelix13 1.1.1 Hlx3 helix-13 "Helix 13" Source/Inserts/Helix13/Helix13Plugin.cpp)
target_sources(uDAWHelix13 PRIVATE Source/Inserts/Helix13/Helix13.cpp Source/Inserts/Helix13/HelixEditor.cpp)

udaw_add_instrument_vst3(uDAWNightLoom 1.1.0 NtLm night-loom "Night Loom" Source/Inserts/NightLoom/NightLoomPlugin.cpp)
udaw_add_instrument_vst3(uDAWDayInTokyo 1.1.5 TkDy day-in-tokyo "Day in Tokyo" Source/Inserts/CitySoundscapes/CitySoundscapePlugin.cpp)
target_compile_definitions(uDAWDayInTokyo PRIVATE UDAW_CITY_TOKYO=1)
target_sources(uDAWDayInTokyo PRIVATE Source/Inserts/CitySoundscapes/TokyoRailRecording.cpp)
target_link_libraries(uDAWDayInTokyo PRIVATE uDAWTokyoRailAudio uDAWSoundscapeFieldAudio)
get_target_property(tokyoBundle uDAWDayInTokyo_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
get_filename_component(tokyoBundleName "${tokyoBundle}" NAME)
add_custom_command(TARGET uDAWDayInTokyo_VST3 POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${tokyoBundle}/Contents/Resources"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Assets/TokyoRailCredits.txt"
        "${tokyoBundle}/Contents/Resources/TokyoRailCredits.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Assets/TokyoRailCredits.txt"
        "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/${tokyoBundleName}/Contents/Resources/TokyoRailCredits.txt"
    VERBATIM)
udaw_add_instrument_vst3(uDAWSpiritOfKyoto 1.1.4 KySp spirit-of-kyoto "Spirit of Kyoto" Source/Inserts/CitySoundscapes/CitySoundscapePlugin.cpp)
target_compile_definitions(uDAWSpiritOfKyoto PRIVATE UDAW_CITY_KYOTO=1)
target_sources(uDAWSpiritOfKyoto PRIVATE Source/Inserts/CitySoundscapes/KyotoRecording.cpp)
target_link_libraries(uDAWSpiritOfKyoto PRIVATE uDAWKyotoAudio uDAWSoundscapeFieldAudio)
get_target_property(kyotoBundle uDAWSpiritOfKyoto_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
get_filename_component(kyotoBundleName "${kyotoBundle}" NAME)
add_custom_command(TARGET uDAWSpiritOfKyoto_VST3 POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Assets/KyotoRecordingCredits.txt"
        "${kyotoBundle}/Contents/Resources/KyotoRecordingCredits.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Assets/KyotoRecordingCredits.txt"
        "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/${kyotoBundleName}/Contents/Resources/KyotoRecordingCredits.txt"
    VERBATIM)
udaw_add_instrument_vst3(uDAWReinisfjara 1.1.4 RnFj reinisfjara "Reinisfjara" Source/Inserts/Reinisfjara/ReinisfjaraPlugin.cpp)
target_link_libraries(uDAWReinisfjara PRIVATE uDAWReinisfjaraAudio uDAWSoundscapeFieldAudio)
target_compile_definitions(uDAWReinisfjara PRIVATE UDAW_COAST=1)
get_target_property(reinisfjaraBundle uDAWReinisfjara_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
get_filename_component(reinisfjaraBundleName "${reinisfjaraBundle}" NAME)
add_custom_command(TARGET uDAWReinisfjara_VST3 POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${reinisfjaraBundle}/Contents/Resources"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Assets/ReynisfjaraRecordingCredits.txt"
        "${reinisfjaraBundle}/Contents/Resources/ReynisfjaraRecordingCredits.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Assets/ReynisfjaraRecordingCredits.txt"
        "$<TARGET_FILE_DIR:MyDaw>/Plugins/Inserts/${reinisfjaraBundleName}/Contents/Resources/ReynisfjaraRecordingCredits.txt"
    VERBATIM)

function(udaw_add_creative_insert target code id name category implementation)
    udaw_add_effect_vst3(${target} 1.0.4 "${code}" "org.udaw.${id}" "uDAW ${name}" "${category}"
        Source/Inserts/CreativeMotion/CreativeMotionPlugin.cpp)
    target_compile_definitions(${target} PRIVATE UDAW_CREATIVE_${implementation}=1)
    target_sources(${target} PRIVATE Source/Shared/Ui/PluginPresetPanel.cpp)
endfunction()

udaw_add_creative_insert(uDAWIceRelay IcRy ice-relay "Ice Relay" "Pitch Shift" ICE_RELAY)
udaw_add_creative_insert(uDAWSignalWeather SiWt signal-weather "Signal Weather" Distortion SIGNAL_WEATHER)
udaw_add_creative_insert(uDAWSwitchyard SwYd switchyard "Switchyard" Modulation SWITCHYARD)

function(udaw_add_studio_insert target version code identifier name category processor)
    udaw_add_effect_vst3(${target} ${version} ${code} "org.udaw.${identifier}" "uDAW ${name}" "${category}" Source/Inserts/StudioInsertPlugin.cpp)
    target_compile_definitions(${target} PRIVATE UDAW_STUDIO_INSERT_${processor}=1)
    if(processor MATCHES "INTERACTIVE_EQ|TRUE_PEAK|STEREO_DELAY|TRANSIENT|MULTIBAND_DRIVE|RETRO_TEXTURE|CABINET_IR")
        target_link_libraries(${target} PRIVATE juce::juce_dsp)
    endif()
    if(processor MATCHES "^PITCH_")
        target_sources(${target} PRIVATE Source/Inserts/Pitch/PitchKeyboard.cpp)
    endif()
    if(processor MATCHES "^PITCH_|^VOICE_CHANGER$|^ROBOT_VOICE$")
        target_include_directories(${target} SYSTEM PRIVATE "${signalsmithstretch_SOURCE_DIR}/include" "${signalsmithlinear_SOURCE_DIR}/include")
    endif()
endfunction()

udaw_add_studio_insert(uDAWInteractiveDynamicEq 1.1.0 IdEq interactive-dynamic-eq "Interactive Dynamic EQ" EQ INTERACTIVE_EQ)
udaw_add_studio_insert(uDAWTruePeakLimiter 1.0.7 TpLm true-peak-limiter "True-Peak Limiter" Dynamics TRUE_PEAK)
udaw_add_studio_insert(uDAWTempoCurveShaper 1.0.5 TcSh tempo-curve-shaper "Tempo Curve Shaper" Modulation CURVE_SHAPER)
udaw_add_studio_insert(uDAWPitchCorrection 1.1.6 PtCr pitch-correction "Pitch Correction" "Pitch Shift" PITCH_CORRECTION)
udaw_add_studio_insert(uDAWPitchHarmonizer 1.0.6 PtHz pitch-harmonizer "Pitch Harmonizer" "Pitch Shift" PITCH_HARMONIZER)
udaw_add_studio_insert(uDAWBloomReverb 1.2.0 BlRv bloom-reverb "Bloom Reverb" Reverb BLOOM)
udaw_add_studio_insert(uDAWStereoTempoDelay 1.2.0 StDl stereo-tempo-delay "Stereo Tempo Delay" Delay STEREO_DELAY)
udaw_add_studio_insert(uDAWCounterphrase 1.0.5 CpHr counterphrase "Counterphrase" Delay COUNTERPHRASE)
udaw_add_studio_insert(uDAWTransientDesigner 1.0.7 TrDn transient-designer "Transient Designer" Dynamics TRANSIENT)
udaw_add_studio_insert(uDAWMultibandDrive 1.0.7 MbDr multiband-drive "Multiband Drive" Distortion MULTIBAND_DRIVE)
udaw_add_studio_insert(uDAWRetroTexture 1.0.7 RtTx retro-texture "Retro Texture" Distortion RETRO_TEXTURE)
udaw_add_studio_insert(uDAWCabinetIR 1.2.6 CbIr cabinet-ir-loader "Cabinet IR Loader" Filter CABINET_IR)
udaw_add_studio_insert(uDAWVoiceChanger 1.0.6 VcCh voice-changer "Voice Changer" "Pitch Shift" VOICE_CHANGER)
udaw_add_studio_insert(uDAWRobotVoice 1.0.6 RbVc robot-voice "Robot Voice" Modulation ROBOT_VOICE)

udaw_add_effect_vst3(uDAWNamLoader 1.0.5 NaLd "org.udaw.nam-loader" "uDAW NAM Loader" Distortion Source/Inserts/NamLoader/NamLoaderPlugin.cpp)
target_sources(uDAWNamLoader PRIVATE Source/Inserts/NamLoader/NamLoader.cpp Source/Shared/Ui/PluginPresetPanel.cpp)
target_link_libraries(uDAWNamLoader PRIVATE uDAWNamHeaders)
target_sources(uDAWNamLoader_VST3 PRIVATE $<TARGET_OBJECTS:uDAWNamCore>)

foreach(target IN ITEMS uDAWAmpStudio uDAWSoundMeadowAmpStudio uDAWAcousticSpaces uDAWBloomReverb uDAWEchoChamber uDAWGlassCurrent uDAWCopperDuo uDAWVinylCrackle uDAWReflectionSequencer
                        uDAWSpringTank uDAWResonanceRoom uDAWCounterphrase uDAWStereoTempoDelay uDAWTruePeakLimiter
                        uDAWTransientDesigner uDAWMultibandDrive uDAWRetroTexture uDAWCabinetIR
                        uDAWInteractiveDynamicEq uDAWTempoCurveShaper uDAWPitchCorrection uDAWPitchHarmonizer
                        uDAWVoiceChanger uDAWRobotVoice)
    target_sources(${target} PRIVATE Source/Shared/Ui/PluginPresetPanel.cpp)
endforeach()

# Each effect's native regression runner uses the same compiled processor,
# editor, JUCE configuration and product identity as the shipped VST3.
function(udaw_add_device_tests target folder tests)
    set(dir "Source/Inserts/${folder}")
    set(runner "${target}Tests")
    add_executable(${runner} EXCLUDE_FROM_ALL "${dir}/${tests}")
    target_compile_features(${runner} PRIVATE cxx_std_20)
    target_compile_definitions(${runner} PRIVATE "$<TARGET_PROPERTY:${target},COMPILE_DEFINITIONS>")
    target_include_directories(${runner} PRIVATE "$<TARGET_PROPERTY:${target},INCLUDE_DIRECTORIES>")
    target_link_libraries(${runner} PRIVATE ${target} MyDawAssets juce::juce_recommended_config_flags)
    add_dependencies(uDAWTests ${runner})
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/previews")
    add_test(NAME ${runner} COMMAND ${runner} "${CMAKE_CURRENT_BINARY_DIR}/previews/${folder}.png")
    set_tests_properties(${runner} PROPERTIES TIMEOUT 60)
endfunction()

udaw_add_device_tests(uDAWGlassCurrent GlassCurrent Tests.cpp)

function(udaw_add_device target version code slug product category folder tests)
    set(dir "Source/Inserts/${folder}")
    udaw_add_effect_vst3(${target} ${version} ${code} "org.udaw.${slug}" "uDAW ${product}"
        "${category}" "${dir}/${folder}Plugin.cpp")
    foreach(source IN LISTS ARGN)
        target_sources(${target} PRIVATE "${dir}/${source}")
    endforeach()
    target_sources(${target} PRIVATE Source/Shared/PresetLibraryIo.cpp Source/Shared/Ui/PluginPresetPanel.cpp)
    target_link_libraries(${target} PRIVATE juce::juce_dsp)

    udaw_add_device_tests(${target} ${folder} ${tests})
endfunction()

udaw_add_device(uDAWMemoryMosaic 1.0.0 MmSa memory-mosaic "Memory Mosaic" Other MemoryMosaic Tests.cpp
    MemoryMosaic.cpp MemoryMosaicVisual.cpp MemoryMosaicEditor.cpp)

udaw_add_device(uDAWPrismChoir 1.0.1 PrCh prism-choir "Prism Choir" Other PrismChoir Tests.cpp
    PrismChoir.cpp PrismChoirVisual.cpp PrismChoirEditor.cpp)

udaw_add_device(uDAWOrbitTheatre 1.0.1 OrTh orbit-theatre "Orbit Theatre" Spatial OrbitTheatre Tests.cpp
    OrbitTheatre.cpp OrbitTheatreVisual.cpp OrbitTheatreEditor.cpp)

udaw_add_device(uDAWGlassComet 1.0.1 GlCt glass-comet "Glass Comet" Delay GlassComet Tests.cpp
    GlassComet.cpp GlassCometEditor.cpp)

udaw_add_device(uDAWOrbitLoom 1.0.1 OrLm orbit-loom "Orbit Loom" Modulation OrbitLoom Tests.cpp
    OrbitLoom.cpp OrbitLoomEditor.cpp)

udaw_add_device(uDAWRadioWave 1.0.0 RdWv radio-wave "Radio Wave" Filter RadioWave Tests.cpp
    RadioWave.cpp RadioWaveEditor.cpp)

udaw_add_device(uDAWGraphicEQ32 1.0.0 Ge32 graphic-eq-32 "Graphic EQ 32" EQ GraphicEQ32 Tests.cpp
    GraphicEQ32.cpp GraphicEQ32Editor.cpp)

udaw_add_device(uDAWSmoozyBoard 1.0.1 SmB1 smoozy-board "Smoozy Board" Distortion SmoozyBoard Tests.cpp
    SmoozyBoard.cpp BoardEngine.cpp SmoozyBoardEditor.cpp)

udaw_add_device(uDAWStereoWidth 1.1.3 StWd stereo-width "Stereo Width" Tools StereoWidth StereoWidthTests.cpp
    StereoWidth.cpp StereoWidthEditor.cpp)

udaw_add_device(uDAWQuickeningEcho 1.0.3 QkEc quickening-echo "Quickening Echo" Delay QuickeningEcho Tests.cpp
    QuickeningEcho.cpp QuickeningEchoEditor.cpp EchoEngine.cpp)

udaw_add_device(uDAWSpectralDuck 1.0.3 SpDk spectral-duck "Spectral Duck" Dynamics SpectralDuck Tests.cpp
    SpectralEngine.cpp SpectralEditor.cpp)

udaw_add_device(uDAWFrequencyShift 1.0.3 FqSh frequency-shift "Frequency Shift" "Pitch Shift" FrequencyShift FrequencyShiftTests.cpp
    FrequencyShift.cpp FrequencyShiftEditor.cpp)

udaw_add_device(uDAWTapeGesture 1.0.4 TpGs tape-gesture "Tape Gesture" Other TapeGesture Tests.cpp
    TapeGesture.cpp TapeGestureEditor.cpp TapeTransport.cpp)

udaw_add_device(uDAWMotionFilter 1.0.3 MtFt motion-filter "Motion Filter" Filter MotionFilter Tests.cpp
    MotionEngine.cpp MotionEditor.cpp)

udaw_add_device(uDAWCarrierVoice 1.0.3 CrVc carrier-voice "Carrier Voice" Vocals CarrierVoice Tests.cpp
    CarrierEngine.cpp CarrierEditor.cpp)

udaw_add_device(uDAWBeatRepeat 1.0.4 BtRp beat-repeat "Beat Repeat" Delay BeatRepeat Tests.cpp
    BeatRepeat.cpp BeatRepeatEditor.cpp RepeatEngine.cpp)

udaw_add_device(uDAWPhaseAlign 1.0.3 PhAl phase-align "Phase Align" Tools PhaseAlign Tests.cpp
    PhaseAlign.cpp PhaseAlignEditor.cpp AlignmentMeter.cpp)

udaw_add_device(uDAWOpticalLevel 1.1.0 OpLv optical-level "Optical Level" Dynamics OpticalLevel OpticalLevelTests.cpp
    OpticalLevel.cpp OpticalLevelEditor.cpp)

udaw_add_device(uDAWBandDrive 1.0.3 BnDr band-drive "Band Drive" Distortion BandDrive Tests.cpp
    DriveEngine.cpp BandDriveEditor.cpp ../BandTools/Crossover.cpp)

udaw_add_device(uDAWBandImage 1.0.3 BnIm band-image "Band Image" Tools BandImage Tests.cpp
    BandImage.cpp BandImageEditor.cpp ../BandTools/Crossover.cpp)

udaw_add_device(uDAWBandDynamics 1.0.3 BnDy band-dynamics "Band Dynamics" Dynamics BandDynamics Tests.cpp
    DynamicsEngine.cpp BandDynamicsEditor.cpp ../BandTools/Crossover.cpp)

udaw_add_device(uDAWBandEnvelope 1.0.3 BnEn band-envelope "Band Envelope" Dynamics BandEnvelope Tests.cpp
    BandEnvelope.cpp BandEnvelopeEditor.cpp ../BandTools/Crossover.cpp)

function(udaw_add_synth_device target version code slug product folder)
    set(dir "Source/Inserts/${folder}")
    udaw_add_instrument_vst3(${target} ${version} ${code} ${slug} "${product}" "${dir}/${folder}Plugin.cpp")
    foreach(source IN LISTS ARGN)
        target_sources(${target} PRIVATE "${dir}/${source}")
    endforeach()
    target_sources(${target} PRIVATE Source/Shared/PresetLibraryIo.cpp)
    target_link_libraries(${target} PRIVATE juce::juce_audio_utils juce::juce_dsp)
    udaw_add_device_tests(${target} ${folder} Tests.cpp)
endfunction()

udaw_add_synth_device(uDAWWaveAtlas 1.0.3 WvAt wave-atlas "Wave Atlas" WaveAtlas
    WaveAtlas.cpp WaveAtlasEditor.cpp AtlasPanel.cpp AtlasEngine.cpp AtlasVoices.cpp AtlasPresets.cpp)

udaw_add_synth_device(uDAWVowelKeys 1.1.0 VwKy vowel-keys "Vowel Keys" VowelKeys
    VowelEditor.cpp VowelEngine.cpp VowelPatch.cpp)

udaw_add_synth_device(uDAWVocalSlicer 1.1.1 VcSl vocal-slicer "Vocal Slicer" VocalSlicer
    VocalSlicer.cpp VocalSlicerEditor.cpp)
