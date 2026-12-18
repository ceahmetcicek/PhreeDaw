cmake_minimum_required(VERSION 3.28)

project(PhreeDaw VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

# All build directories share one dependency checkout, so a second build
# directory does not clone JUCE again.
set(FETCHCONTENT_BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.deps"
    CACHE PATH "Shared dependency sources for parallel build dirs")

include(FetchContent)

FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.9
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE
)

FetchContent_MakeAvailable(juce)

add_subdirectory(engine)

# Core audio graph, dsp, and model libraries.
add_subdirectory(graph)     # audio graph + PDC
add_subdirectory(dsp)       # sampler + gain/pan
add_subdirectory(model)     # clip model, undo, persistence

# Integration harnesses.
add_subdirectory(third_party/phly_core)   # PhlyAudio effect cores (ADR 0043)
add_subdirectory(third_party/signalsmith-stretch)   # tempo warp (ADR 0046)
add_subdirectory(apps/m3)
add_subdirectory(tests)
