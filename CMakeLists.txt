cmake_minimum_required(VERSION 3.15)
project(ClipVault LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
  message(FATAL_ERROR "ClipVault builds only on Windows")
endif()

if (MSVC)
  enable_language(RC)
else()
  enable_language(RC)  # windres for MinGW
endif()

add_executable(ClipVault WIN32
  src/main.cpp
  src/app.cpp
  src/app_clipboard.cpp
  src/app_update.cpp
  src/capture.cpp
  src/restore.cpp
  src/sensitive.cpp
  src/imaging.cpp
  src/history.cpp
  src/storage.cpp
  src/settings.cpp
  src/theme.cpp
  src/util.cpp
  src/popup.cpp
  src/edit_dialog.cpp
  src/popup_mouse.cpp
  src/popup_paint.cpp
  src/popup_preview.cpp
  src/settings_window.cpp
  src/settings_layout.cpp
  src/settings_paint.cpp
  src/settings_actions.cpp
  src/tutorial.cpp
  src/appicon.cpp
  src/backup.cpp
  src/sensitive.cpp
  src/search.cpp
  src/update.cpp
  src/winv.cpp
  resources/app.rc
)

target_compile_definitions(ClipVault PRIVATE
  UNICODE _UNICODE
  WIN32_LEAN_AND_MEAN NOMINMAX
  _CRT_SECURE_NO_WARNINGS
)

# inbox system libraries only — no third-party dependencies
target_link_libraries(ClipVault PRIVATE
  gdi32 user32 shell32 advapi32 comctl32 dwmapi gdiplus winhttp comdlg32
)

if (MSVC)
  target_compile_options(ClipVault PRIVATE /utf-8 /O2 /GL /Gy /Gw /EHsc /W4)
  # embed the PerMonitorV2 + common-controls-6 manifest (MinGW does this below)
  target_link_options(ClipVault PRIVATE /LTCG /OPT:REF /OPT:ICF /MANIFEST:EMBED "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/resources/app.manifest")
  set_property(TARGET ClipVault PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  target_compile_options(ClipVault PRIVATE -O2 -ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter)
  # fully static: no libstdc++/libgcc/libwinpthread DLLs needed at runtime
  target_link_options(ClipVault PRIVATE -static -static-libgcc -static-libstdc++ -municode -s -Wl,--gc-sections)
  # MinGW's toolchain auto-links a bare default manifest; shadow it with ours
  # (PerMonitorV2 + comctl6) by placing our compiled manifest first on the
  # startfile search path.
  add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/default-manifest.o
    COMMAND ${CMAKE_RC_COMPILER} ${CMAKE_CURRENT_SOURCE_DIR}/resources/manifest_only.rc
            -O coff -o ${CMAKE_CURRENT_BINARY_DIR}/default-manifest.o
    DEPENDS resources/manifest_only.rc resources/app.manifest
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/resources
    COMMENT "Compiling application manifest"
  )
  add_custom_target(manifest_obj DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/default-manifest.o)
  add_dependencies(ClipVault manifest_obj)
  target_link_options(ClipVault PRIVATE "-B${CMAKE_BINARY_DIR}")
endif()

set_target_properties(ClipVault PROPERTIES OUTPUT_NAME "ClipVault")

# app.rc embeds app.ico via #include, but the Ninja RC step tracks no header
# deps for windres — without this, a regenerated icon would be silently
# ignored. The stamp forces a resource recompile whenever the icon changes.
set(_icon_stamp ${CMAKE_CURRENT_BINARY_DIR}/icon_update.stamp)
add_custom_command(
  OUTPUT ${_icon_stamp}
  COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc
  COMMAND ${CMAKE_COMMAND} -E touch ${_icon_stamp}
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/resources/app.ico
  COMMENT "app.ico changed - forcing resource recompile"
)
add_custom_target(icon_touch ALL DEPENDS ${_icon_stamp})
add_dependencies(ClipVault icon_touch)

# deterministic core regression tests (blob GC, DIB bounds, history edges,
# restore safety, config migration, JSON, theme contrast)
add_executable(test_core EXCLUDE_FROM_ALL
  tests/test_core.cpp
  src/winv.cpp
  src/capture.cpp
  src/history.cpp
  src/settings.cpp
  src/storage.cpp
  src/theme.cpp
  src/util.cpp
  src/imaging.cpp
  src/restore.cpp
  src/backup.cpp
  src/sensitive.cpp
  src/search.cpp
  src/update.cpp
)
target_compile_definitions(test_core PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(test_core PRIVATE gdiplus gdi32 user32 shell32 advapi32 ole32 uuid winhttp)
if (MSVC)
  target_compile_options(test_core PRIVATE /utf-8 /EHsc)
else()
  target_compile_options(test_core PRIVATE -O1 -static -static-libgcc -static-libstdc++)
  target_link_options(test_core PRIVATE -static -static-libgcc -static-libstdc++)
endif()
