cmake_minimum_required(VERSION 3.24)
project(EasyLinkMicrophone VERSION 0.6.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
include(CTest)

if(BUILD_TESTING)
    find_package(Threads REQUIRED)
    add_executable(pcm_test tests/pcm.cpp)
    target_include_directories(pcm_test PRIVATE .)
    target_link_libraries(pcm_test PRIVATE Threads::Threads)
    add_test(NAME bounded_user_scoped_pcm COMMAND pcm_test)
endif()

if(NOT APPLE)
    message(STATUS "Only PCM tests are available outside macOS")
    return()
endif()

set(EASYLINK_TEAM_ID "" CACHE STRING "Apple Team ID signing io.easylinklabs.easylink")
if(EASYLINK_TEAM_ID STREQUAL "")
    message(STATUS "No Team ID configured. All PCM writes to this driver will be denied.")
else()
    string(LENGTH "${EASYLINK_TEAM_ID}" team_length)
    if(NOT team_length EQUAL 10 OR NOT EASYLINK_TEAM_ID MATCHES "^[A-Z0-9]+$")
        message(FATAL_ERROR "Expected a 10-character Apple Team ID")
    endif()
endif()

include(FetchContent)
# Compile the checked-in generated sources. Avoid upstream installers,
# Git tag lookups and code generation at configure or build time.
FetchContent_Declare(libaspl
    URL https://codeload.github.com/gavv/libASPL/tar.gz/633e0f70203edd87d320fc5a3cae901e1363aac5
    URL_HASH SHA256=8583fb549419eab14b5c636ee4eb1f0b1df74c534eaf2f990d8bb0fb5de6e01b
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
    SOURCE_SUBDIR no_cmake)
FetchContent_MakeAvailable(libaspl)
file(GLOB aspl_sources "${libaspl_SOURCE_DIR}/src/*.cpp")
add_library(aspl STATIC ${aspl_sources})
target_include_directories(aspl SYSTEM PUBLIC "${libaspl_SOURCE_DIR}/include")
target_link_libraries(aspl PUBLIC "-framework CoreFoundation" "-framework CoreAudio")

add_library(EasyLinkMicClient STATIC EasyLinkMic.cpp)
target_include_directories(EasyLinkMicClient PUBLIC .)
target_link_libraries(EasyLinkMicClient PUBLIC "-framework CoreAudio" "-framework CoreFoundation" "-framework Security")

add_library(mic_device STATIC Microphone.cpp Authority.cpp)
target_compile_definitions(mic_device PRIVATE EASYLINK_TEAM_ID="${EASYLINK_TEAM_ID}")
target_link_libraries(mic_device PUBLIC aspl "-framework Security")
target_include_directories(mic_device PUBLIC .)

add_library(EasyLinkMicrophone MODULE Factory.cpp)
target_link_libraries(EasyLinkMicrophone PRIVATE mic_device)
set_target_properties(EasyLinkMicrophone PROPERTIES
    BUNDLE TRUE BUNDLE_EXTENSION "driver" PREFIX "" SUFFIX ""
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in")
add_custom_command(TARGET EasyLinkMicrophone POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libASPL"
        "$<TARGET_BUNDLE_CONTENT_DIR:EasyLinkMicrophone>/Resources/libASPL"
    VERBATIM)

if(BUILD_TESTING)
    add_executable(hal_test tests/hal.cpp Factory.cpp)
    target_link_libraries(hal_test PRIVATE mic_device EasyLinkMicClient)
    add_test(NAME hal_input_without_installation COMMAND hal_test)
endif()
