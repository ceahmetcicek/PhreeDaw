# M3: model clips -> placement-driven arrangement.
# The core library is JUCE-free so both playback engines test headless.
add_library(phree_m3_core STATIC
    src/ArrangementPlayer.cpp
    src/ArrangementRender.cpp
    src/ClipNotes.cpp
    src/EditNames.cpp
    src/ExportFormat.cpp
    src/SampleInstrument.cpp
    src/Sidechain.cpp
    src/SessionContent.cpp
    src/ContentBank.cpp
    src/RangeEdit.cpp
    src/AutomationDraw.cpp
    src/SliceEdit.cpp
    src/AudioToMidi.cpp
    src/PatternEdit.cpp
    src/GenerateEdit.cpp
    src/StepGrid.cpp
    src/SandboxBridge.cpp
    src/AudioClipNode.cpp
    src/AutomationNode.cpp
    src/Warp.cpp
    src/AudioRepair.cpp
    src/PitchCorrection.cpp
    src/InstrumentPresets.cpp
    src/DrumRack.cpp
    src/MidiArp.cpp
    src/MidiFx.cpp
    src/MultiSample.cpp
    src/MonitorNode.cpp
    src/LiveMidi.cpp
    src/MidiTake.cpp
    src/MidiCC.cpp
    src/RecordingInput.cpp
    src/TakePlan.cpp
    src/TrackFreeze.cpp
)

target_include_directories(phree_m3_core PUBLIC src)
target_link_libraries(phree_m3_core PUBLIC phree_engine phree_graph phree_dsp phree_model signalsmith_stretch)
target_compile_features(phree_m3_core PUBLIC cxx_std_20)

# SessionSave is the one app-side translation unit the headless tests need:
# project saves are file I/O, so they can be proven without a window.
add_executable(phree_m3_tests tests/main.cpp tests/sample_to_midi.cpp
    tests/step_grid.cpp tests/midi_effects.cpp tests/export_rate.cpp
    tests/automation_draw.cpp tests/note_transform.cpp tests/warp_markers.cpp
    tests/audio_repair.cpp tests/pitch_correction.cpp tests/drum_rack.cpp tests/midi_arp.cpp tests/midi_fx.cpp tests/multi_sample.cpp tests/instrument_presets.cpp
    tests/project_media.cpp tests/project_close.cpp tests/user_library.cpp
    tests/clip_notes.cpp tests/mp3_writer.cpp tests/engine_identity.cpp tests/sampler_identity.cpp tests/mixer_identity.cpp tests/note_schedule.cpp tests/record_clip.cpp tests/carry_voices.cpp tests/output_fade.cpp tests/edit_names.cpp tests/navigation.cpp tests/shortcut_file.cpp tests/scheduling_identity.cpp tests/track_overhead_identity.cpp tests/translations.cpp tests/automation_identity.cpp
    src/SessionSave.cpp src/ProjectClose.cpp src/UserLibrary.cpp src/ShortcutFile.cpp
    src/AudioPool.cpp src/ProjectMedia.cpp src/Mp3Writer.cpp src/Translations.cpp)
target_include_directories(phree_m3_tests PRIVATE
    src
    "${CMAKE_SOURCE_DIR}/model/tests"
)
target_link_libraries(phree_m3_tests PRIVATE phree_m3_core phree_m3_assets juce::juce_core
    juce::juce_audio_formats
    juce::juce_gui_basics
    mfplat mfreadwrite mfuuid mf ole32)
target_compile_features(phree_m3_tests PRIVATE cxx_std_20)
target_compile_definitions(phree_m3_tests PRIVATE
    PHREE_GOLDEN_PROJECT="${CMAKE_SOURCE_DIR}/tests/projects/golden.phd"
    PHREE_M3_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src"
)

add_test(NAME m3_unit COMMAND phree_m3_tests)

# Built-in PhlyAudio devices (ADR 0043): headless, but JUCE DSP is needed.
add_executable(phree_devices_tests tests/devices.cpp tests/effects_identity.cpp tests/effects_rest.cpp src/PhlyDevices.cpp
    src/SynthInstrument.cpp src/SynthPresets.cpp src/EffectPresets.cpp src/MidiArp.cpp src/MidiFx.cpp
    src/GenerateEdit.cpp src/DeviceCard.cpp)
target_include_directories(phree_devices_tests PRIVATE
    src
    "${CMAKE_SOURCE_DIR}/model/tests"
)
target_link_libraries(phree_devices_tests PRIVATE
    phree_model
    phree_engine
    phree_phly_core
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_gui_basics
    phree_m3_assets
    juce::juce_recommended_config_flags
)
target_compile_definitions(phree_devices_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1)
target_compile_options(phree_devices_tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
add_test(NAME m3_devices COMMAND phree_devices_tests)

# Timing benchmark (docs/STATUS.md §Performance). Deliberately NOT registered
# with ctest: block timings are machine- and load-dependent, so this stays a
# tool that is run by hand in a Release build.
#   cmake --build build-app --config Release --target phree_bench
#   build-app/apps/m3/Release/phree_bench.exe [--only <substr>]
add_executable(phree_bench tests/bench.cpp
    src/PhlyDevices.cpp src/SynthInstrument.cpp src/SynthPresets.cpp
    src/EffectPresets.cpp)
target_include_directories(phree_bench PRIVATE
    src
    "${CMAKE_SOURCE_DIR}/model/tests")
target_link_libraries(phree_bench PRIVATE
    phree_m3_core
    phree_phly_core
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_recommended_config_flags)
target_compile_definitions(phree_bench PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1
    PHREE_GOLDEN_PROJECT="${CMAKE_SOURCE_DIR}/tests/projects/golden.phd"
    PHREE_M3_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(phree_bench PRIVATE cxx_std_20)
target_compile_options(phree_bench PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# Engine timing benchmark (docs/STATUS.md). Not registered with ctest: block
# timings depend on the machine and its load.
add_executable(phree_bench_engine tests/bench_engine.cpp)
target_include_directories(phree_bench_engine PRIVATE
    src
    "${CMAKE_SOURCE_DIR}/model/tests")
target_link_libraries(phree_bench_engine PRIVATE
    phree_m3_core
    juce::juce_core
    juce::juce_audio_formats
    mfplat mfreadwrite mfuuid mf ole32)
target_compile_features(phree_bench_engine PRIVATE cxx_std_20)
target_compile_options(phree_bench_engine PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# The window is deliberately thin: launch and arrangement timing live in
# phree_m3_core, which is the part the headless tests prove.
juce_add_gui_app(phree_m3
    PRODUCT_NAME "PhreeDaw M3"
    COMPANY_NAME "PhreeDaw"
)

# The UI typeface and its licence live in assets/fonts; do not check
# in a second copy.
juce_add_binary_data(phree_m3_assets
    HEADER_NAME PhreeM3Assets.h
    NAMESPACE   PhreeM3Assets
    SOURCES
        assets/fonts/ManropeRegular.ttf
        assets/fonts/ManropeBold.ttf
        assets/lang/tr.txt
        assets/lang/de.txt
)



# Paint timing of the arrangement while the transport runs. Not registered with
# ctest: timings depend on the machine.
add_executable(phree_bench_ui tests/bench_ui.cpp src/ArrangementView.cpp src/RoutingUi.cpp
    src/PianoRoll.cpp src/StepGridComponent.cpp src/MixerPanel.cpp)
target_include_directories(phree_bench_ui PRIVATE src)
target_link_libraries(phree_bench_ui PRIVATE
    phree_m3_core
    phree_m3_assets
    juce::juce_gui_basics
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    mfplat mfreadwrite mfuuid mf ole32)
target_compile_definitions(phree_bench_ui PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1)
target_compile_features(phree_bench_ui PRIVATE cxx_std_20)
target_compile_options(phree_bench_ui PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# The partial repaints leave the same picture as a whole paint (no window, the
# view paints into an image).
add_executable(phree_ui_tests tests/ui_paint.cpp tests/mixer_paint_identity.cpp tests/arrangement_paint_identity.cpp src/ArrangementView.cpp src/RoutingUi.cpp
    src/PianoRoll.cpp src/StepGridComponent.cpp src/MixerPanel.cpp)
target_include_directories(phree_ui_tests PRIVATE
    src
    "${CMAKE_SOURCE_DIR}/model/tests")
target_link_libraries(phree_ui_tests PRIVATE
    phree_m3_core
    phree_m3_assets
    juce::juce_gui_basics
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    mfplat mfreadwrite mfuuid mf ole32)
target_compile_definitions(phree_ui_tests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1)
target_compile_features(phree_ui_tests PRIVATE cxx_std_20)
target_compile_options(phree_ui_tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
add_test(NAME m3_ui COMMAND phree_ui_tests)

target_sources(phree_m3 PRIVATE
    src/main.cpp
    src/MainComponent.cpp
    src/ProjectMedia.cpp
    src/SessionSave.cpp
    src/ProjectClose.cpp
    src/UserLibrary.cpp
    src/ArrangementView.cpp
    src/ShortcutFile.cpp
    src/ShortcutsPanel.cpp
    src/DetailPanel.cpp
    src/MixerPanel.cpp
    src/RoutingUi.cpp
    src/PianoRoll.cpp
    src/StepGridComponent.cpp
    src/SampleEditor.cpp
    src/PluginHost.cpp
    src/MidiImport.cpp
    src/AudioPool.cpp
    src/BrowserPanel.cpp
    src/DeviceCard.cpp
    src/Eq8Editor.cpp
    src/PhlyDevices.cpp
    src/Mp3Writer.cpp
    src/SynthInstrument.cpp
    src/SynthPresets.cpp
    src/EffectPresets.cpp
    src/M3LookAndFeel.cpp
    src/Translations.cpp
    src/M3Theme.h
    src/M3LookAndFeel.h
)

target_include_directories(phree_m3 PRIVATE src)
target_link_libraries(phree_m3
    PRIVATE
        phree_m3_core
        phree_m3_assets
        juce::juce_audio_devices
        juce::juce_audio_basics
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_audio_utils
        juce::juce_dsp
        phree_phly_core
        juce::juce_gui_extra
        juce::juce_events
        juce::juce_core
        juce::juce_graphics
        mfplat
        mfreadwrite
        mfuuid
        mf
        ole32
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

target_compile_definitions(phree_m3 PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:phree_m3,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}"
)

# Source and execution character sets are UTF-8 whatever the editor or the
# system code page did: the UI's "·" literals (theme::operator""_u) need the
# same bytes in every file, with or without a BOM.
if (MSVC)
    target_compile_options(phree_m3 PRIVATE /utf-8)
    target_compile_options(phree_m3_core PRIVATE /utf-8)
endif()

# The factory sample pack is a separate download (ADR 0079): it is not part of
# the repository or the build, so nothing is copied next to the exe. People
# extract it into Documents\PhreeDaw\User Library\Factory Samples.

# Opt-in post-build: copy the build to %LOCALAPPDATA% and update a Desktop shortcut.
option(PHREE_INSTALL_LOCAL "Install the Release build to %LOCALAPPDATA% and repoint the shortcut" OFF)

if (MSVC AND PHREE_INSTALL_LOCAL)
    add_custom_command(TARGET phree_m3 POST_BUILD
        COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_SOURCE_DIR}/scripts/install-local.ps1" -From "$<TARGET_FILE_DIR:phree_m3>"
    )
endif()
