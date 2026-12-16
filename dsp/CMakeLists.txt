file(GLOB_RECURSE PHREE_DSP_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_library(phree_dsp STATIC ${PHREE_DSP_SOURCES})

target_include_directories(phree_dsp PUBLIC include)
target_link_libraries(phree_dsp PUBLIC phree_engine)
target_compile_features(phree_dsp PUBLIC cxx_std_20)

if (MSVC)
    target_compile_options(phree_dsp PRIVATE /W4 /permissive-)
endif()

file(GLOB_RECURSE PHREE_DSP_TESTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")

if (PHREE_DSP_TESTS)
    add_executable(phree_dsp_tests ${PHREE_DSP_TESTS})
    target_link_libraries(phree_dsp_tests PRIVATE phree_dsp)
    target_include_directories(phree_dsp_tests PRIVATE tests)
    add_test(NAME dsp_unit COMMAND phree_dsp_tests)
endif()
