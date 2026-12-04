cmake_minimum_required(VERSION 3.20)
project(PodStudioNative LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)                                              # one static C runtime for everything: a single self-contained .exe
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Version: a calendar version (native/VERSION) plus a build revision (native/REVISION)
file(STRINGS ${CMAKE_SOURCE_DIR}/VERSION PODSTUDIO_VERSION LIMIT_COUNT 1)
if(EXISTS ${CMAKE_SOURCE_DIR}/REVISION)
  file(STRINGS ${CMAKE_SOURCE_DIR}/REVISION PODSTUDIO_REVISION LIMIT_COUNT 1)
endif()
if(NOT PODSTUDIO_REVISION)
  set(PODSTUDIO_REVISION 1)
endif()
message(STATUS "PodStudio ${PODSTUDIO_VERSION}-${PODSTUDIO_REVISION}")

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
# Dependencies are pinned. Set FETCHCONTENT_SOURCE_DIR_<NAME> to use a local checkout instead of downloading.
FetchContent_Declare(json     GIT_REPOSITORY https://github.com/nlohmann/json.git     GIT_TAG v3.11.3 GIT_SHALLOW ON)
FetchContent_Declare(imgui    GIT_REPOSITORY https://github.com/ocornut/imgui.git      GIT_TAG v1.91.9 GIT_SHALLOW ON)
FetchContent_Declare(miniaudio GIT_REPOSITORY https://github.com/mackron/miniaudio.git GIT_TAG 0.11.22 GIT_SHALLOW ON)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(json imgui miniaudio)

# Apple clang fuses multiply-adds on arm64 by default, which nudges float results. The loudness tests were tuned on MSVC, so keep the
# maths unfused everywhere on Apple (this also applies to the app).
if(APPLE)
  add_compile_options(-ffp-contract=off)
endif()

# ---- core: no operating-system code, tested on every platform
add_library(pscore STATIC core/audio.cpp core/dsp.cpp core/project.cpp core/render.cpp core/podmic.cpp core/recovery.cpp core/buzzsprout.cpp core/chapters.cpp core/imageinfo.cpp core/sha256.cpp core/updates.cpp)
target_link_libraries(pscore PUBLIC nlohmann_json::nlohmann_json)
target_include_directories(pscore PUBLIC core)

enable_testing()
add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE pscore)
add_test(NAME core_tests COMMAND core_tests ${CMAKE_BINARY_DIR}/reference)
add_executable(buzz_tests tests/buzz_tests.cpp)
target_link_libraries(buzz_tests PRIVATE pscore)
add_test(NAME buzz_tests COMMAND buzz_tests ${CMAKE_BINARY_DIR})
add_executable(update_tests tests/update_tests.cpp)
target_link_libraries(update_tests PRIVATE pscore)
add_test(NAME update_tests COMMAND update_tests ${CMAKE_BINARY_DIR})
add_executable(curve_tests tests/curve_tests.cpp)
add_test(NAME curve_tests COMMAND curve_tests)
add_executable(podmic_tests tests/podmic_tests.cpp)
target_link_libraries(podmic_tests PRIVATE pscore)
add_test(NAME podmic_tests COMMAND podmic_tests)

# The audio engine has no OS code of its own (miniaudio picks WASAPI, CoreAudio or ALSA), so it and its tests build everywhere.
add_executable(engine_tests tests/engine_tests.cpp app/engine.cpp)
target_link_libraries(engine_tests PRIVATE pscore)
target_include_directories(engine_tests PRIVATE ${miniaudio_SOURCE_DIR})
if(MSVC)
  target_compile_definitions(engine_tests PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
elseif(APPLE)
  target_link_libraries(engine_tests PRIVATE "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(UNIX)
  find_package(Threads REQUIRED)
  target_link_libraries(engine_tests PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
add_test(NAME engine_tests COMMAND engine_tests ${CMAKE_BINARY_DIR})
set_tests_properties(engine_tests PROPERTIES ENVIRONMENT "PODSTUDIO_NULL_AUDIO=1")

# ---- the app
option(PODSTUDIO_BUILD_APP "Build the PodStudio application (Windows and macOS)" ON)
if(PODSTUDIO_BUILD_APP AND (WIN32 OR APPLE))
  add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp)
  target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/misc/cpp)

  # The app code every platform shares. Each platform adds its own window, platform helpers, HTTP, credentials, MP3 and mic files.
  set(APP_SOURCES app/app.cpp app/engine.cpp app/theme.cpp app/widgets.cpp app/denoise.cpp app/runtime.cpp
      app/page_session.cpp app/page_mic.cpp app/page_publish.cpp app/page_mix.cpp app/page_recordings.cpp app/page_script.cpp)

  if(WIN32)
    list(APPEND APP_SOURCES app/mp3_win32.cpp app/micctl_win32.cpp app/http_win32.cpp app/cred_win32.cpp)
    add_executable(PodStudio WIN32 ${APP_SOURCES} app/platform_win32.cpp app/main_win32.cpp app/podstudio.rc
      ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
    target_link_libraries(PodStudio PRIVATE d3d11 dxgi d3dcompiler dwmapi ole32 comdlg32 shell32 user32 gdi32 uuid mfplat mfreadwrite mfuuid setupapi hid winhttp advapi32)
    add_executable(windows_tests tests/windows_tests.cpp app/engine.cpp app/mp3_win32.cpp app/micctl_win32.cpp app/http_win32.cpp app/cred_win32.cpp)
    target_link_libraries(windows_tests PRIVATE pscore ole32 mfplat mfreadwrite mfuuid setupapi hid winhttp advapi32)
    target_include_directories(windows_tests PRIVATE ${miniaudio_SOURCE_DIR})
    if(MSVC)
      target_compile_definitions(windows_tests PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
      target_compile_options(windows_tests PRIVATE /utf-8)
    endif()
    if(MSVC)
      target_link_options(PodStudio PRIVATE /MANIFEST:NO)                              # the manifest is embedded by podstudio.rc
      target_compile_definitions(PodStudio PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX UNICODE _UNICODE)
      target_compile_options(PodStudio PRIVATE /utf-8 /W3)
    else()
      target_link_options(PodStudio PRIVATE -static -mwindows -municode)
    endif()
  elseif(APPLE)
    # Dear ImGui's Mac and Metal backends are Objective-C++ and need ARC. The app's own Mac files are built the same way.
    enable_language(OBJCXX)
    add_library(imgui_mac STATIC ${imgui_SOURCE_DIR}/backends/imgui_impl_osx.mm ${imgui_SOURCE_DIR}/backends/imgui_impl_metal.mm)
    target_link_libraries(imgui_mac PUBLIC imgui_lib)
    target_include_directories(imgui_mac PUBLIC ${imgui_SOURCE_DIR}/backends)
    target_compile_options(imgui_mac PRIVATE -fobjc-arc)
    # MP3 and mic control are still placeholders (stubs_macos.cpp) until their milestones.
    set(MAC_PLATFORM_SOURCES app/platform_macos.mm app/cred_macos.mm app/http_macos.mm)
    add_executable(PodStudio ${APP_SOURCES} ${MAC_PLATFORM_SOURCES} app/stubs_macos.cpp app/main_macos.mm)
    set_source_files_properties(${MAC_PLATFORM_SOURCES} app/main_macos.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set(MAC_SYSTEM_LIBS "-framework Cocoa" "-framework Security" "-framework UniformTypeIdentifiers" "-framework Foundation")
    target_link_libraries(PodStudio PRIVATE imgui_mac ${MAC_SYSTEM_LIBS}
      "-framework Metal" "-framework MetalKit" "-framework QuartzCore" "-framework GameController"
      "-framework Carbon" "-framework ImageIO" "-framework CoreGraphics" "-framework CoreAudio" "-framework AudioToolbox"
      "-framework CoreFoundation")
    # The platform layer on its own: running programs, the Keychain, HTTP, and "no mic" failing cleanly.
    add_executable(mac_tests tests/mac_tests.cpp ${MAC_PLATFORM_SOURCES} app/stubs_macos.cpp)
    target_link_libraries(mac_tests PRIVATE pscore ${MAC_SYSTEM_LIBS})
    target_include_directories(mac_tests PRIVATE ${miniaudio_SOURCE_DIR})
    add_test(NAME mac_tests COMMAND mac_tests)
  endif()
  foreach(t PodStudio)
    if(TARGET ${t})
      target_compile_definitions(${t} PRIVATE PS_VERSION="${PODSTUDIO_VERSION}" PS_REVISION="${PODSTUDIO_REVISION}")
      target_link_libraries(${t} PRIVATE pscore imgui_lib)
      target_include_directories(${t} PRIVATE ${miniaudio_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
      if(NOT MSVC)
        target_compile_options(${t} PRIVATE -Wall -Wextra -Wno-unused-parameter)
      endif()
    endif()
  endforeach()
endif()
