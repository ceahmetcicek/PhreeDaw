# PhlyAudio effect cores (AGPLv3, same author; ADR 0043), copied from
# PhlyAudio modules/phly_core at b6bb290 without the synth, Nest rack,
# presets and randomiser; the synth engine and randomiser were added later
# (ADR 0070). The PhlyWave wavetable engine (ADR 0117) was removed on 9 Nov
# 2026. Each module is one PhreeDaw built-in device.
# An INTERFACE library: the sources compile into the consumer (the app), so
# the JUCE module code is not built twice into one executable.
add_library(phree_phly_core INTERFACE)

target_sources(phree_phly_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/PhlyModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/GainModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/WidthModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FilterModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Eq3Module.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Eq8Module.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/CompModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/MultibandModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/DriveModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/DelayModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ReverbModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/LimiterModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/CrushModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ChorusModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PhaserModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FlangerModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/GateModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TransientModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/DeEsserModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TapeModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/PitchModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ConvolveModule.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/MeterModule.cpp
    # PhlySynth engine (ADR 0070): the built-in "PhlySynth" instrument.
    ${CMAKE_CURRENT_SOURCE_DIR}/SynthEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/SynthVoice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/SynthArp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/SynthRandomizer.cpp
)

target_include_directories(phree_phly_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
