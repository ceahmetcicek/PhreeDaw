add_library(phree_engine STATIC
    src/Transport.cpp
    src/ClickSource.cpp
    src/Engine.cpp
)

target_include_directories(phree_engine PUBLIC include)

# The real-time core deliberately has no JUCE dependency: it must be testable
# headless, deterministic, and portable. JUCE lives in the app layer only.
target_compile_features(phree_engine PUBLIC cxx_std_20)

if (MSVC)
    target_compile_options(phree_engine PRIVATE /W4 /permissive- /fp:fast)
endif()
