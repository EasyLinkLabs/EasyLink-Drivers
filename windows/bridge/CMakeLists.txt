cmake_minimum_required(VERSION 3.21)
project(easylink_remote_output LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
add_executable(media_blocks blocks_test.cpp)
target_include_directories(media_blocks PRIVATE ../camera)
add_test(NAME conversions COMMAND media_blocks)
if(WIN32)
  if(NOT MSVC OR NOT CMAKE_GENERATOR_PLATFORM STREQUAL "x64")
    message(FATAL_ERROR "Use Visual Studio with -A x64")
  endif()
  set(sdk "${CMAKE_CURRENT_BINARY_DIR}/libwebrtc-x64-release")
  set(archive "${CMAKE_CURRENT_BINARY_DIR}/libwebrtc.zip")
  file(DOWNLOAD
    "https://github.com/webrtc-sdk/webrtc-build/releases/download/m150.7871.10/libwebrtc-win-x64-release.zip"
    "${archive}" TLS_VERIFY ON
    EXPECTED_HASH SHA256=07bbc368878aa79b4e1dc30f94f6184f34ce6d9b7bec48452b0850221be98120)
  file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
  add_executable(remote_output pipe_test.cpp RemoteOutput.cpp PipeWriter.cpp
    ../camera/PipeReader.cpp ../audio/AudioFeed.cpp)
  target_include_directories(remote_output PRIVATE ../camera ../audio "${sdk}/include")
  target_compile_definitions(remote_output PRIVATE LIB_WEBRTC_API_DLL RTC_DESKTOP_DEVICE UNICODE _UNICODE)
  target_link_libraries(remote_output PRIVATE "${sdk}/lib/libwebrtc.dll.lib"
    ole32 uuid propsys advapi32)
  add_custom_command(TARGET remote_output POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${sdk}/lib/libwebrtc.dll" "$<TARGET_FILE_DIR:remote_output>")
  add_test(NAME owner_bound_ipc COMMAND remote_output)
  set_tests_properties(owner_bound_ipc PROPERTIES TIMEOUT 20)
endif()
