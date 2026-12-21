cmake_minimum_required(VERSION 3.22)
project(EasyLinkCamera LANGUAGES CXX)
# Use standard coroutines in C++/WinRT, including on Visual Studio 2026.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
enable_testing()

add_executable(CameraFrameTest frame_test.cpp)
add_test(NAME frames COMMAND CameraFrameTest)

# Frame validation and blackout tests also run on non-Windows hosts.
if(NOT WIN32)
    return()
endif()
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Use Visual Studio 2022 or newer (x64) and Windows 11 SDK 22621 or newer")
endif()
find_package(Python3 3.9 COMPONENTS Interpreter REQUIRED)
set(sample "${CMAKE_CURRENT_BINARY_DIR}/prepared")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS prepare.py CameraId.h)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/prepare.py" "${sample}"
                COMMAND_ERROR_IS_FATAL ANY)
add_compile_definitions(UNICODE _UNICODE NOMINMAX _WIN32_WINNT=0x0A00)
add_compile_options(/utf-8 /bigobj /EHsc /guard:cf)
add_link_options(/guard:cf)

add_library(EasyLinkCameraSource SHARED
    PipeReader.cpp
    "${sample}/dllmain.cpp"
    "${sample}/SimpleMediaSource.cpp"
    "${sample}/SimpleMediaStream.cpp"
    "${sample}/VirtualCameraMediaSourceActivate.cpp"
    "${sample}/winrtCommon.cpp"
    "${sample}/VirtualCameraMediaSource.def")
target_include_directories(EasyLinkCameraSource PRIVATE "${sample}" "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(EasyLinkCameraSource PRIVATE mf mfplat mfuuid mfsensorgroup windowsapp
    ole32 advapi32)
add_library(CameraSession STATIC CameraSession.cpp)
target_link_libraries(CameraSession PUBLIC ole32 advapi32)
add_executable(EasyLinkCameraControl CameraControl.cpp)
target_link_libraries(EasyLinkCameraControl PRIVATE CameraSession)
add_executable(CameraPipeTest pipe_test.cpp PipeReader.cpp)
target_compile_definitions(CameraPipeTest PRIVATE EL_CAMERA_TEST_PIPE)
target_link_libraries(CameraPipeTest PRIVATE advapi32)
add_test(NAME pipe COMMAND CameraPipeTest)
set_tests_properties(pipe PROPERTIES TIMEOUT 15)

# Link the production writer only to the test executable. No test ACL or
# self-reader exception is permitted when exercising the Frame Server.
add_executable(CameraActivationTest activation_test.cpp ../bridge/PipeWriter.cpp)
target_include_directories(CameraActivationTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(CameraActivationTest PRIVATE CameraSession mf mfplat mfreadwrite mfuuid cfgmgr32)
add_dependencies(CameraActivationTest EasyLinkCameraSource)
add_test(NAME activation COMMAND CameraActivationTest "$<TARGET_FILE:EasyLinkCameraSource>")
set_tests_properties(activation PROPERTIES TIMEOUT 35)
