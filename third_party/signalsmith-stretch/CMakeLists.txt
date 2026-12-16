# Vendored offline tempo warp (ADR 0046). Header-only; the include directory
# carries both this library and its vendored signalsmith-linear dependency, so
# builds never fetch at configure time.
add_library(signalsmith_stretch INTERFACE)

target_include_directories(signalsmith_stretch INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../signalsmith-linear/include"
)

target_compile_features(signalsmith_stretch INTERFACE cxx_std_20)
