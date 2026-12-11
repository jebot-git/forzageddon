include_guard(GLOBAL)
include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

# Khronos ships the native x64 loader, its import library, and matching headers.
FetchContent_Declare(fz_windows_openxr
  URL https://github.com/KhronosGroup/OpenXR-SDK-Source/releases/download/release-1.1.65/openxr_loader_windows-1.1.65.zip
  URL_HASH SHA256=859d7de35b7a968112db770b09ed8bddeed3cb16fd8ae070643a857676bea6fd
  SOURCE_SUBDIR archive-only)
FetchContent_Declare(fz_windows_sdl
  URL https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.tar.gz
  URL_HASH SHA256=83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2
  SOURCE_SUBDIR archive-only)
FetchContent_Declare(fz_windows_glew
  URL https://github.com/nigels-com/glew/releases/download/glew-2.2.0/glew-2.2.0.tgz
  URL_HASH SHA256=d4fc82893cfb00109578d0a1a2337fb8ca335b3ceccf97b97e5cc7f08e4353e1
  SOURCE_SUBDIR archive-only)
FetchContent_Declare(fz_windows_opus
  URL https://downloads.xiph.org/releases/opus/opus-1.6.tar.gz
  URL_HASH SHA256=b7637334527201fdfd6dd6a02e67aceffb0e5e60155bbd89175647a80301c92c)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(fz_windows_openxr fz_windows_sdl fz_windows_glew fz_windows_opus)

add_library(OpenXR::openxr_loader SHARED IMPORTED GLOBAL)
set_target_properties(OpenXR::openxr_loader PROPERTIES
  IMPORTED_LOCATION "${fz_windows_openxr_SOURCE_DIR}/x64/bin/openxr_loader.dll"
  IMPORTED_IMPLIB "${fz_windows_openxr_SOURCE_DIR}/x64/lib/openxr_loader.lib"
  INTERFACE_INCLUDE_DIRECTORIES "${fz_windows_openxr_SOURCE_DIR}/include")
set(sdl_root "${fz_windows_sdl_SOURCE_DIR}/x86_64-w64-mingw32")
add_library(SDL2::SDL2 SHARED IMPORTED GLOBAL)
set_target_properties(SDL2::SDL2 PROPERTIES
  IMPORTED_LOCATION "${sdl_root}/bin/SDL2.dll" IMPORTED_IMPLIB "${sdl_root}/lib/libSDL2.dll.a"
  INTERFACE_INCLUDE_DIRECTORIES "${sdl_root}/include;${sdl_root}/include/SDL2")
add_library(forza_glew STATIC "${fz_windows_glew_SOURCE_DIR}/src/glew.c")
target_compile_definitions(forza_glew PUBLIC GLEW_STATIC)
target_include_directories(forza_glew PUBLIC "${fz_windows_glew_SOURCE_DIR}/include")
target_link_libraries(forza_glew PUBLIC opengl32)
add_library(GLEW::GLEW ALIAS forza_glew)
if(NOT TARGET Opus::opus)
  add_library(Opus::opus ALIAS opus)
endif()
# XR64 includes <opus/opus.h>, whereas upstream's build target exposes <opus.h>.
file(COPY "${fz_windows_opus_SOURCE_DIR}/include/" DESTINATION "${CMAKE_BINARY_DIR}/include/opus" FILES_MATCHING PATTERN "*.h")
target_include_directories(opus PUBLIC "$<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/include>")

install(FILES "$<TARGET_FILE:SDL2::SDL2>" "$<TARGET_FILE:OpenXR::openxr_loader>" DESTINATION bin)
install(FILES "${fz_windows_sdl_SOURCE_DIR}/LICENSE.txt" DESTINATION share/licenses/forzageddon RENAME SDL2.txt)
install(FILES "${fz_windows_openxr_SOURCE_DIR}/share/doc/openxr/LICENSE" DESTINATION share/licenses/forzageddon RENAME OpenXR.txt)
install(FILES "${fz_windows_glew_SOURCE_DIR}/LICENSE.txt" DESTINATION share/licenses/forzageddon RENAME GLEW.txt)
install(FILES "${fz_windows_opus_SOURCE_DIR}/COPYING" DESTINATION share/licenses/forzageddon RENAME Opus.txt)
