include_guard(GLOBAL)

add_library(lume-sidebar-core STATIC
  core/sidebar/sidebar_model.cpp)
target_include_directories(lume-sidebar-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(lume-sidebar-core PUBLIC cxx_std_17)
target_link_libraries(lume-sidebar-core PUBLIC lume-widget-core)
lume_enable_native_warnings(lume-sidebar-core)

add_library(lume-sidebar-runtime STATIC
  platform/windows/sidebar/sidebar_window.cpp)
target_include_directories(lume-sidebar-runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(lume-sidebar-runtime PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(lume-sidebar-runtime PUBLIC lume-sidebar-core lume-widget-ui lume-widget-material lume-shell-actions
  PRIVATE user32 gdi32 shell32 ole32 dwmapi shcore)
lume_enable_native_warnings(lume-sidebar-runtime)

add_library(lume-settings-sidebar STATIC
  apps/settings-shell/sidebar/sidebar_controller.cpp)
target_include_directories(lume-settings-sidebar PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(lume-settings-sidebar PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(lume-settings-sidebar PUBLIC lume-sidebar-runtime lume-widget-platform
  PRIVATE lume-dock-runtime shell32 ole32 uuid)
lume_enable_native_warnings(lume-settings-sidebar)

if(BUILD_TESTING)
  add_executable(lume-sidebar-model-test tests/unit/sidebar_model_test.cpp)
  target_link_libraries(lume-sidebar-model-test PRIVATE lume-sidebar-core)
  lume_enable_native_warnings(lume-sidebar-model-test)
  add_test(NAME lume-sidebar-model COMMAND lume-sidebar-model-test)
  set_tests_properties(lume-sidebar-model PROPERTIES TIMEOUT 15 LABELS "isolated;sidebar")
endif()
