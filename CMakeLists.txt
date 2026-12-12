cmake_minimum_required(VERSION 3.22)
# Must come BEFORE project(), or CMake ignores them: universal (Apple Silicon + Intel), macOS 11+
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
# One version for the whole Castle Danger Mix System
project(CD_MIX_SYSTEM VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Same JUCE as every other Castle Danger plugin. -DJUCE_LOCAL_DIR=/path/to/JUCE builds against a local checkout.
if(JUCE_LOCAL_DIR)
    add_subdirectory(${JUCE_LOCAL_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.15
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# code every plugin in the system shares (Castle Danger Link, the listening report, the look)
set(CDMS_SHARED ${CMAKE_CURRENT_SOURCE_DIR}/shared)

add_subdirectory(plugins/guitar)
add_subdirectory(plugins/vocals)
add_subdirectory(plugins/drums)
add_subdirectory(plugins/bass)
add_subdirectory(plugins/mix-bus)
