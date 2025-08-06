cmake_minimum_required(VERSION 3.14)
project(speedtest-client)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler flags
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -Wpedantic")
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -g -O0")
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -O3")
endif()

# Find required packages
find_package(Threads REQUIRED)

# Include directories
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

# Source files
set(SOURCES
    src/peer-manager.cpp
    src/control-protocol.cpp
    src/data-transfer-engine.cpp
    src/peer-selection.cpp
    src/throughput-aggregator.cpp
)

# Header files
set(HEADERS
    include/peer-manager.h
    include/control-protocol.h
    include/data-transfer-engine.h
    include/peer-selection.h
    include/throughput-aggregator.h
    include/common.h
)

# Core library components
add_library(throughput_aggregator src/throughput-aggregator.cpp)
add_library(peer_selection src/peer-selection.cpp)
target_link_libraries(peer_selection throughput_aggregator)

add_library(control_protocol src/control-protocol.cpp)
add_library(data_transfer_engine src/data-transfer-engine.cpp)
target_link_libraries(data_transfer_engine throughput_aggregator)

# Main executable
add_executable(speedtest-client src/peer-manager.cpp)
target_link_libraries(speedtest-client 
    control_protocol 
    data_transfer_engine 
    peer_selection 
    throughput_aggregator
    Threads::Threads
)

# Unit tests (optional, requires Google Test)
option(BUILD_TESTS "Build unit tests" ON)
if(BUILD_TESTS)
    enable_testing()
    
    # Download and configure Google Test
    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG release-1.11.0
    )
    FetchContent_MakeAvailable(googletest)
    
    # Test executable
    add_executable(unit_tests
        tests/peer-manager.test.cpp
        tests/control-protocol.test.cpp
        tests/data-transfer-engine.test.cpp
        tests/peer-selection.test.cpp
        tests/throughput-aggregator.test.cpp
    )
    
    target_link_libraries(unit_tests 
        control_protocol 
        data_transfer_engine 
        peer_selection 
        throughput_aggregator
        gtest_main
        Threads::Threads
    )
    
    add_test(NAME UnitTests COMMAND unit_tests)
endif()

# Installation
install(TARGETS speedtest-client DESTINATION bin)
install(FILES ${HEADERS} DESTINATION include/speedtest-client)