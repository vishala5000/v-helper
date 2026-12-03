cmake_minimum_required(VERSION 3.20)
project(VHelper VERSION 1.0.0 LANGUAGES C CXX RC)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
set(SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")
configure_file("${SRC}/app.rc.in" "${CMAKE_BINARY_DIR}/app.rc" @ONLY)
add_executable(VHelper WIN32
  src/main.cpp src/tools.cpp src/util.cpp src/zipio.cpp src/server.cpp
  "${CMAKE_BINARY_DIR}/app.rc"
  third_party/qrcodegen.cpp third_party/puff.c)
target_include_directories(VHelper PRIVATE src third_party)
target_compile_definitions(VHelper PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  _WIN32_WINNT=0x0601 WINVER=0x0601 _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
target_compile_options(VHelper PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8 /W3>)
target_link_libraries(VHelper PRIVATE comctl32 ws2_32 iphlpapi shell32 ole32 comdlg32 gdi32 user32 advapi32)
