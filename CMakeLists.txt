cmake_minimum_required(VERSION 3.25)
# One self-contained exe: static libraries and a static C++ runtime.
set(VCPKG_TARGET_TRIPLET x64-windows-static CACHE STRING "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(altr LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(/utf-8 /W4)
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

find_package(ftxui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(tomlplusplus CONFIG REQUIRED)

add_library(core STATIC src/platform/win.cpp src/platform/crypto.cpp src/core/store.cpp src/core/riot.cpp src/core/actions.cpp src/gfx/fx.cpp src/gfx/logo.cpp src/gfx/scenes.cpp src/ui/view.cpp)
target_include_directories(core PUBLIC src src/core src/platform src/gfx src/ui)
target_link_libraries(core PUBLIC nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus
  winhttp bcrypt crypt32 advapi32 shell32 gdi32 user32 ole32 uuid)

add_executable(altr src/main.cpp src/ui/ui.cpp themes/themes.rc)
target_link_libraries(altr PRIVATE core ftxui::screen ftxui::dom ftxui::component)
# The finished program goes to dist\, apart from the build's working files.
set_target_properties(altr PROPERTIES RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_SOURCE_DIR}/dist)

enable_testing()
add_executable(tests tests/tests.cpp themes/themes.rc)
target_link_libraries(tests PRIVATE core gdi32)
add_test(NAME tests COMMAND tests)
