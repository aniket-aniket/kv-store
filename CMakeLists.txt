cmake_minimum_required(VERSION 3.16)
project(kv_store LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KV_TSAN "Build with ThreadSanitizer" OFF)

find_package(Threads REQUIRED)

add_library(kv src/execute.cpp src/resp.cpp src/server.cpp src/store.cpp)
target_include_directories(kv PUBLIC include)
target_compile_options(kv PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(kv PUBLIC Threads::Threads)

if(KV_TSAN)
  target_compile_options(kv PUBLIC -fsanitize=thread -g)
  target_link_options(kv PUBLIC -fsanitize=thread)
endif()

add_executable(kv_server src/main.cpp)
target_link_libraries(kv_server PRIVATE kv)

enable_testing()
add_executable(store_test tests/store_test.cpp)
target_link_libraries(store_test PRIVATE kv)
add_test(NAME store_test COMMAND store_test)

add_executable(resp_test tests/resp_test.cpp)
target_link_libraries(resp_test PRIVATE kv)
add_test(NAME resp_test COMMAND resp_test)

add_executable(resp_writer_test tests/resp_writer_test.cpp)
target_link_libraries(resp_writer_test PRIVATE kv)
add_test(NAME resp_writer_test COMMAND resp_writer_test)

add_executable(execute_test tests/execute_test.cpp)
target_link_libraries(execute_test PRIVATE kv)
add_test(NAME execute_test COMMAND execute_test)

add_executable(server_test tests/server_test.cpp)
target_link_libraries(server_test PRIVATE kv)
add_test(NAME server_test COMMAND server_test)
# A mistake in network code often shows up as waiting forever.
set_tests_properties(server_test PROPERTIES TIMEOUT 30)

# These run the real program, so they need to know where that was built.
add_executable(shutdown_test tests/shutdown_test.cpp)
target_link_libraries(shutdown_test PRIVATE kv)
add_test(NAME shutdown_test COMMAND shutdown_test $<TARGET_FILE:kv_server>)
set_tests_properties(shutdown_test PROPERTIES TIMEOUT 30)

add_executable(end_to_end_test tests/end_to_end_test.cpp)
target_link_libraries(end_to_end_test PRIVATE kv)
add_test(NAME end_to_end_test COMMAND end_to_end_test $<TARGET_FILE:kv_server>)
set_tests_properties(end_to_end_test PROPERTIES TIMEOUT 30)
