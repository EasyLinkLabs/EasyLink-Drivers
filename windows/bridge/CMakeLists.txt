cmake_minimum_required(VERSION 3.21)
project(easylink_remote_output LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
add_executable(media_blocks blocks_test.cpp)
target_include_directories(media_blocks PRIVATE ../camera)
target_compile_definitions(media_blocks PRIVATE EASYLINK_LAB_AUDIO)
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
  set(camera_sources "${CMAKE_CURRENT_SOURCE_DIR}" CACHE PATH "Camera-only bridge directory")
  function(test_pipe target)
    target_include_directories(${target} PRIVATE ../camera)
    target_compile_definitions(${target} PRIVATE EL_CAMERA_TEST_PIPE UNICODE _UNICODE)
    target_link_libraries(${target} PRIVATE advapi32)
    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES RESOURCE_LOCK isolated_pipe TIMEOUT 45)
  endfunction()

  foreach(target IN ITEMS denied_user denied_nonservice)
    add_executable(${target} security_test.cpp "${camera_sources}/PipeWriter.cpp")
    test_pipe(${target})
  endforeach()
  # Keep production service validation, but let a local process try to read.
  target_compile_definitions(denied_nonservice PRIVATE EL_BRIDGE_TEST_GRANT)

  add_executable(remote_output pipe_test.cpp RemoteOutput.cpp PipeWriter.cpp
    ../camera/PipeReader.cpp ../audio/AudioFeed.cpp)
  target_include_directories(remote_output PRIVATE ../audio)
  target_compile_definitions(remote_output PRIVATE EASYLINK_LAB_AUDIO)
  target_link_libraries(remote_output PRIVATE ole32 uuid propsys)
  add_executable(camera_output video_test.cpp "${camera_sources}/RemoteOutput.cpp"
    "${camera_sources}/PipeWriter.cpp" ../camera/PipeReader.cpp)
  target_link_libraries(camera_output PRIVATE ws2_32)
  foreach(target IN ITEMS remote_output camera_output)
    test_pipe(${target})
    target_include_directories(${target} PRIVATE "${sdk}/include")
    target_compile_definitions(${target} PRIVATE LIB_WEBRTC_API_DLL RTC_DESKTOP_DEVICE
      EL_BRIDGE_TEST_GRANT EL_BRIDGE_TEST_SELF)
    target_link_libraries(${target} PRIVATE "${sdk}/lib/libwebrtc.dll.lib")
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${sdk}/lib/libwebrtc.dll" "$<TARGET_FILE_DIR:${target}>")
  endforeach()
endif()
