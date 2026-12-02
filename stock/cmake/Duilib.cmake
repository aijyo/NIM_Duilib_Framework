get_filename_component(stock_default_duilib "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(STOCK_DUILIB_ROOT "${stock_default_duilib}" CACHE PATH "NIM Duilib source with compatible chart extensions")
include("${CMAKE_CURRENT_LIST_DIR}/StockDuilibTargets.cmake")
option(STOCK_REBUILD_DUILIB "Incrementally build matching Duilib static libraries" ON)
if(STOCK_REBUILD_DUILIB)
  set(stock_msbuild "${CMAKE_VS_MSBUILD_COMMAND}")
  if(NOT stock_msbuild)
    find_program(stock_msbuild_exe MSBuild REQUIRED)
    set(stock_msbuild "${stock_msbuild_exe}")
  endif()
  set(stock_sdk "${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}")
  if(NOT stock_sdk)
    set(stock_sdk "$ENV{WindowsSDKVersion}")
    string(REGEX REPLACE "[/\\\\]+$" "" stock_sdk "${stock_sdk}")
  endif()
  if(stock_sdk)
    set(stock_sdk_arg "/p:WindowsTargetPlatformVersion=${stock_sdk}")
  endif()
  set(stock_msargs /m:4 /nologo /v:quiet /p:Platform=x64 /p:PlatformToolset=v${MSVC_TOOLSET_VERSION}
    "/p:Configuration=$<IF:$<CONFIG:Debug>,Debug,Release>" /p:BuildProjectReferences=false ${stock_sdk_arg})
  add_custom_target(stock_duilib_build
    COMMAND "${stock_msbuild}" "${STOCK_DUILIB_ROOT}/base/base.vcxproj" ${stock_msargs}
    COMMAND "${CMAKE_COMMAND}" -E env "CL=/source-charset:.936" "${stock_msbuild}" "${STOCK_DUILIB_ROOT}/duilib/duilib.vcxproj" ${stock_msargs}
    COMMAND "${stock_msbuild}" "${STOCK_DUILIB_ROOT}/ui_components/ui_components.vcxproj" ${stock_msargs}
    VERBATIM)
endif()
stock_library(ui_duilib ui/chart.cpp ui/grids.cpp)
target_link_libraries(stock_ui_duilib PUBLIC stock_core StockDuilib::framework)
if(TARGET stock_duilib_build)
  add_dependencies(stock_ui_duilib stock_duilib_build)
endif()
add_executable(stock_desktop examples/desktop.cpp)
target_link_libraries(stock_desktop PRIVATE stock_ui_duilib stock_runtime)
add_custom_target(stock_desktop_resources
  COMMAND "${CMAKE_COMMAND}" -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/resources" "$<TARGET_FILE_DIR:stock_desktop>/resources"
  VERBATIM)
add_dependencies(stock_desktop stock_desktop_resources)
install(TARGETS stock_desktop RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY resources/ DESTINATION "${CMAKE_INSTALL_BINDIR}/resources")
install(FILES cmake/StockDuilibTargets.cmake DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Stock")
if(STOCK_BUILD_TESTS)
  add_test(NAME stock_ui COMMAND stock_desktop --check)
  add_test(NAME stock_ui_replay COMMAND stock_desktop --check --replay
    "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay.jsonl" --instrument "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/instrument.json"
    --calendar "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calendar.json")
  set_tests_properties(stock_ui_replay PROPERTIES TIMEOUT 90 PASS_REGULAR_EXPRESSION "checked_daily=4 checked_minutes=3")
  set_tests_properties(stock_ui PROPERTIES TIMEOUT 90)
endif()
