cmake_minimum_required(VERSION 3.20)
project(cpp_tiny_di_container LANGUAGES CXX)

add_library(cpp-tiny-di-container INTERFACE)
add_library(tiny_di::container ALIAS cpp-tiny-di-container)
target_include_directories(cpp-tiny-di-container INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(cpp-tiny-di-container INTERFACE cxx_std_17)

add_library(cpp-tiny-di-composition-root STATIC src/CompositionRoot.cpp)
add_library(tiny_di::composition_root ALIAS cpp-tiny-di-composition-root)
target_link_libraries(cpp-tiny-di-composition-root PUBLIC tiny_di::container)
set_target_properties(cpp-tiny-di-composition-root PROPERTIES CXX_EXTENSIONS OFF)

add_executable(tiny-di-example
    examples/main.cpp
    examples/LoggingModule.cpp
    examples/GreetingModule.cpp
)
target_link_libraries(tiny-di-example PRIVATE tiny_di::composition_root)
set_target_properties(tiny-di-example PROPERTIES CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_library(cpp-tiny-di-async INTERFACE)
add_library(tiny_di::async ALIAS cpp-tiny-di-async)
target_include_directories(cpp-tiny-di-async INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(cpp-tiny-di-async INTERFACE cxx_std_17)
target_link_libraries(cpp-tiny-di-async INTERFACE Threads::Threads)

add_executable(tiny-di-async-example
    examples/AsyncMain.cpp
    examples/LoggingModule.cpp
)
target_include_directories(tiny-di-async-example PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/examples")
target_link_libraries(tiny-di-async-example PRIVATE tiny_di::composition_root tiny_di::async)
set_target_properties(tiny-di-async-example PROPERTIES CXX_EXTENSIONS OFF)

include(CTest)
if(BUILD_TESTING)
    add_executable(tiny-di-tests
        tests/DIContainerTests.cpp
        examples/LoggingModule.cpp
        examples/GreetingModule.cpp
    )
    target_include_directories(tiny-di-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/examples")
    target_link_libraries(tiny-di-tests PRIVATE tiny_di::composition_root)
    set_target_properties(tiny-di-tests PROPERTIES CXX_EXTENSIONS OFF)

    add_executable(tiny-di-async-tests tests/AsyncResultTests.cpp)
    target_link_libraries(tiny-di-async-tests PRIVATE tiny_di::async tiny_di::container)
    set_target_properties(tiny-di-async-tests PROPERTIES CXX_EXTENSIONS OFF)

    add_test(NAME tiny-di-tests COMMAND tiny-di-tests)
    add_test(NAME tiny-di-async-tests COMMAND tiny-di-async-tests)
    add_test(NAME tiny-di-custom-queue-tests COMMAND tiny-di-async-tests --custom-queue)
    add_test(NAME tiny-di-example COMMAND tiny-di-example)
    add_test(NAME tiny-di-async-example COMMAND tiny-di-async-example)
    set_tests_properties(tiny-di-example PROPERTIES
        PASS_REGULAR_EXPRESSION "\\[info\\] Hello, dependency injection!"
    )
    set_tests_properties(tiny-di-async-example PROPERTIES
        PASS_REGULAR_EXPRESSION "\\[info\\] Pages: 3"
    )
endif()
