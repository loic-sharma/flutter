cmake_minimum_required(VERSION 3.14)
project(runner LANGUAGES CXX)

# Define the application target. To change its name, change BINARY_NAME in the
# top-level CMakeLists.txt, not the value here, or `flutter run` will no longer
# work.
#
# Any new source files that you add to the application should be added here.
add_executable(${BINARY_NAME} WIN32
  "flutter_window.cpp"
  "main.cpp"
  "webview_platform_view.cpp"
  "utils.cpp"
  "win32_window.cpp"
  "Runner.rc"
  "runner.exe.manifest"
)

# Apply the standard set of build settings. This can be removed for applications
# that need different build settings.
apply_standard_settings(${BINARY_NAME})

# Add preprocessor definitions for the build version.
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION=\"${FLUTTER_VERSION}\"")
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION_MAJOR=${FLUTTER_VERSION_MAJOR}")
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION_MINOR=${FLUTTER_VERSION_MINOR}")
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION_PATCH=${FLUTTER_VERSION_PATCH}")
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION_BUILD=${FLUTTER_VERSION_BUILD}")

# Disable Windows macros that collide with C++ standard library functions.
target_compile_definitions(${BINARY_NAME} PRIVATE "NOMINMAX")

# Add dependency libraries and include directories. Add any application-specific
# dependencies here.
target_link_libraries(${BINARY_NAME} PRIVATE flutter)
target_link_libraries(${BINARY_NAME} PRIVATE "dwmapi.lib")
target_include_directories(${BINARY_NAME} PRIVATE "${CMAKE_SOURCE_DIR}")

# Run the Flutter tool portions of the build. This must not be removed.
add_dependencies(${BINARY_NAME} flutter_assemble)

# The internal platform view API is not part of the engine's public headers.
get_filename_component(FLUTTER_ENGINE_SRC "${CMAKE_SOURCE_DIR}/../../../../engine/src" ABSOLUTE)

# Set WEBVIEW2_SDK to the extracted Microsoft.Web.WebView2 NuGet package.
if(NOT EXISTS "$ENV{WEBVIEW2_SDK}/build/native/include/WebView2.h")
  message(FATAL_ERROR "Set WEBVIEW2_SDK to the extracted Microsoft.Web.WebView2 NuGet package.")
endif()
file(TO_CMAKE_PATH "$ENV{WEBVIEW2_SDK}/build/native" WEBVIEW2_NATIVE)
target_include_directories(${BINARY_NAME} PRIVATE "${WEBVIEW2_NATIVE}/include" "${FLUTTER_ENGINE_SRC}")
target_link_libraries(${BINARY_NAME} PRIVATE "${WEBVIEW2_NATIVE}/x64/WebView2LoaderStatic.lib")
