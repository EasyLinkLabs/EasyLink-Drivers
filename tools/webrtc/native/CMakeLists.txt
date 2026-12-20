cmake_minimum_required(VERSION 3.21)
project(easylink_track_probe LANGUAGES CXX)

# Match flutter_webrtc 1.8.0 third_party/libwebrtc_version.ini.
set(sdk_tag m150.7871.10)
if(NOT MSVC OR NOT CMAKE_GENERATOR_PLATFORM STREQUAL "x64")
  message(FATAL_ERROR "Use a Visual Studio generator with -A x64")
endif()
set(sdk_zip "${CMAKE_CURRENT_BINARY_DIR}/libwebrtc.zip")
set(sdk "${CMAKE_CURRENT_BINARY_DIR}/libwebrtc-x64-release")
file(DOWNLOAD
  "https://github.com/webrtc-sdk/webrtc-build/releases/download/${sdk_tag}/libwebrtc-win-x64-release.zip"
  "${sdk_zip}"
  TLS_VERIFY ON
  EXPECTED_HASH SHA256=07bbc368878aa79b4e1dc30f94f6184f34ce6d9b7bec48452b0850221be98120)
file(ARCHIVE_EXTRACT INPUT "${sdk_zip}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(track_probe track_probe.cc)
target_compile_features(track_probe PRIVATE cxx_std_17)
target_compile_definitions(track_probe PRIVATE LIB_WEBRTC_API_DLL RTC_DESKTOP_DEVICE)
target_include_directories(track_probe PRIVATE "${sdk}/include")
target_link_libraries(track_probe PRIVATE "${sdk}/lib/libwebrtc.dll.lib")
add_custom_command(TARGET track_probe POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${sdk}/lib/libwebrtc.dll" "$<TARGET_FILE_DIR:track_probe>")
enable_testing()
add_test(NAME native_tracks COMMAND track_probe)
set_tests_properties(native_tracks PROPERTIES TIMEOUT 20)
