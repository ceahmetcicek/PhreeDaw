file(GLOB_RECURSE PHREE_MODEL_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_library(phree_model STATIC ${PHREE_MODEL_SOURCES})

target_include_directories(phree_model PUBLIC include)
target_compile_features(phree_model PUBLIC cxx_std_20)

if (MSVC)
    target_compile_options(phree_model PRIVATE /W4 /permissive-)
endif()

file(GLOB_RECURSE PHREE_MODEL_TESTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")

if (PHREE_MODEL_TESTS)
    add_executable(phree_model_tests ${PHREE_MODEL_TESTS})
    target_link_libraries(phree_model_tests PRIVATE phree_model)
    target_include_directories(phree_model_tests PRIVATE tests)
    add_test(NAME model_unit COMMAND phree_model_tests)
endif()
