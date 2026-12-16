add_executable(phree_tests
    src/main.cpp
)

target_link_libraries(phree_tests PRIVATE phree_engine)
target_compile_features(phree_tests PRIVATE cxx_std_20)

add_test(NAME phree_unit COMMAND phree_tests)
