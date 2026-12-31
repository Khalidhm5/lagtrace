cmake_minimum_required(VERSION 3.16)
project(lagtrace LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic -Werror)

# Example: cmake -DSANITIZE=thread ...   or   -DSANITIZE=address,undefined
set(SANITIZE "" CACHE STRING "Sanitizers to build with")
if(SANITIZE)
  add_compile_options(-fsanitize=${SANITIZE} -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=${SANITIZE})
endif()

find_package(Threads REQUIRED)

# Everything the agent needs. This part also works on Windows.
add_library(lagtrace_agent_lib
  src/advice.cpp
  src/diagnosis.cpp
  src/protocol.cpp
  src/server_link.cpp)
target_include_directories(lagtrace_agent_lib PUBLIC src)
target_link_libraries(lagtrace_agent_lib PUBLIC Threads::Threads)
if(WIN32)
  target_sources(lagtrace_agent_lib PRIVATE
    src/client_socket_windows.cpp
    src/ping_windows.cpp
    src/this_computer_windows.cpp)
  target_compile_definitions(lagtrace_agent_lib PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
  target_link_libraries(lagtrace_agent_lib PUBLIC ws2_32 iphlpapi)
  add_link_options(-static)  # a single .exe that runs without extra files
else()
  target_sources(lagtrace_agent_lib PRIVATE
    src/client_socket_linux.cpp
    src/ping_linux.cpp
    src/this_computer_linux.cpp)
endif()

add_executable(lagtrace_agent src/agent_main.cpp)
target_link_libraries(lagtrace_agent PRIVATE lagtrace_agent_lib)

# The server uses epoll, so it only runs on Linux.
if(NOT WIN32)
  # Put the web page inside the program, so the server is a single file.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS web/index.html)
  file(READ web/index.html PAGE_HTML)
  configure_file(web/page.hpp.in generated/page.hpp @ONLY)

  add_library(lagtrace_server_lib
    src/monitor.cpp
    src/tcp_server.cpp
    src/thread_pool.cpp
    src/web.cpp)
  target_include_directories(lagtrace_server_lib PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
  target_link_libraries(lagtrace_server_lib PUBLIC lagtrace_agent_lib)

  add_executable(lagtrace_server src/server_main.cpp)
  target_link_libraries(lagtrace_server PRIVATE lagtrace_server_lib)
endif()

option(BUILD_TESTING "Build the tests" ON)
if(BUILD_TESTING)
  enable_testing()
  add_executable(lagtrace_tests
    tests/advice_test.cpp
    tests/diagnosis_test.cpp
    tests/ping_test.cpp
    tests/protocol_test.cpp
    tests/server_link_test.cpp)
  if(WIN32)
    include(FetchContent)
    FetchContent_Declare(googletest
      URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
      URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c)
    FetchContent_MakeAvailable(googletest)
    target_link_libraries(lagtrace_tests PRIVATE lagtrace_agent_lib GTest::gtest_main)
    add_test(NAME lagtrace_tests COMMAND lagtrace_tests)
  else()
    find_package(GTest REQUIRED)
    include(GoogleTest)
    target_sources(lagtrace_tests PRIVATE
      tests/monitor_test.cpp
      tests/tcp_server_test.cpp
      tests/thread_pool_test.cpp
      tests/web_test.cpp)
    target_link_libraries(lagtrace_tests PRIVATE lagtrace_server_lib GTest::gtest_main)
    gtest_discover_tests(lagtrace_tests PROPERTIES TIMEOUT 60)
  endif()
endif()
# Throws random input at the code that reads network data. Needs clang.
option(BUILD_FUZZER "Build the fuzz test" OFF)
if(BUILD_FUZZER)
  add_executable(fuzz_input fuzz/fuzz_input.cpp
    src/advice.cpp src/diagnosis.cpp src/monitor.cpp src/protocol.cpp src/web.cpp)
  target_include_directories(fuzz_input PRIVATE src ${CMAKE_CURRENT_BINARY_DIR}/generated)
  target_compile_options(fuzz_input PRIVATE -fsanitize=fuzzer,address,undefined -g)
  target_link_options(fuzz_input PRIVATE -fsanitize=fuzzer,address,undefined)
endif()
