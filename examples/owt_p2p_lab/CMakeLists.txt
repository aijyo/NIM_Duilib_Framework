cmake_minimum_required(VERSION 3.21)
project(OwtP2PLab LANGUAGES CXX)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Use Visual Studio x64.")
endif()
set(CMAKE_CONFIGURATION_TYPES Release CACHE STRING "" FORCE)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_filename_component(DUI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(OWT_ROOT "" CACHE PATH "OWT dev_2026 source checkout")
set(DUI_LIB_DIR "${DUI_ROOT}/libs/x64" CACHE PATH "VS2022 x64 Release Duilib libraries")
set(OWT_LIB "${OWT_ROOT}/out/owt-release-x64/obj/talk/owt/owt.lib")
if(NOT EXISTS "${OWT_LIB}")
  message(FATAL_ERROR "Build the x64 Release SDK in OWT_ROOT first. Missing ${OWT_LIB}")
endif()
file(GLOB clang_runtime "${OWT_ROOT}/third_party/llvm-build/Release+Asserts/lib/clang/*/lib/windows/clang_rt.builtins-x86_64.lib")
add_library(lab_core STATIC session/session.cpp session/tcp_signaling.cpp media/media.cpp codec.cpp algorithms.cpp)
target_include_directories(lab_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${OWT_ROOT}/talk/owt/sdk/include/cpp"
                           PRIVATE "${OWT_ROOT}/third_party/libyuv/include")
target_compile_definitions(lab_core PUBLIC WEBRTC_WIN WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(lab_core PRIVATE /utf-8 /W4)
target_link_libraries(lab_core PUBLIC "${OWT_LIB}" ${clang_runtime}
  amstrmid d3d9 d3d11 dxgi dmoguids dxva2 mf mfplat mfuuid msdmo strmiids user32 wmcodecdspuuid
  ws2_32 advapi32 comdlg32 dbghelp dnsapi gdi32 msimg32 oleaut32 shell32 shlwapi usp10 uuid
  version wininet winmm winspool delayimp ole32 crypt32 iphlpapi secur32 shcore dwmapi bcrypt)
add_executable(owt_p2p_lab WIN32 ui/lab_window.cpp ui/main.cpp)
target_include_directories(owt_p2p_lab PRIVATE "${DUI_ROOT}")
target_compile_definitions(owt_p2p_lab PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_compile_options(owt_p2p_lab PRIVATE /utf-8 /bigobj /wd4828)
target_link_libraries(owt_p2p_lab PRIVATE lab_core "${DUI_LIB_DIR}/duilib.lib" "${DUI_LIB_DIR}/base.lib"
  comctl32 gdiplus imm32 rpcrt4 oleacc uxtheme)
add_custom_target(lab_assets
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/resources/themes/default"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${DUI_ROOT}/bin/resources/themes/default/global.xml" "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/resources/themes/default/global.xml"
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${DUI_ROOT}/bin/resources/themes/default/public" "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/resources/themes/default/public"
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${DUI_ROOT}/bin/resources/lang/zh_CN" "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/resources/lang/zh_CN"
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/ui/skin" "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/resources/themes/default/owt_p2p_lab")
add_dependencies(owt_p2p_lab lab_assets)

add_executable(owt_p2p_probe verify/probe.cpp)
target_compile_options(owt_p2p_probe PRIVATE /utf-8)
target_link_libraries(owt_p2p_probe PRIVATE lab_core)
