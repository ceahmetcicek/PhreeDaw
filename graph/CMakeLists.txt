file(GLOB_RECURSE PHREE_GRAPH_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_library(phree_graph STATIC ${PHREE_GRAPH_SOURCES})

target_include_directories(phree_graph PUBLIC include)
target_link_libraries(phree_graph PUBLIC phree_engine)
target_compile_features(phree_graph PUBLIC cxx_std_20)

if (MSVC)
    target_compile_options(phree_graph PRIVATE /W4 /permissive-)
endif()

file(GLOB_RECURSE PHREE_GRAPH_TESTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")

if (PHREE_GRAPH_TESTS)
    add_executable(phree_graph_tests ${PHREE_GRAPH_TESTS})
    target_link_libraries(phree_graph_tests PRIVATE phree_graph)
    target_include_directories(phree_graph_tests PRIVATE tests)
    add_test(NAME graph_unit COMMAND phree_graph_tests)
endif()
