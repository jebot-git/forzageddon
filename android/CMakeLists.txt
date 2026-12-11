cmake_minimum_required(VERSION 3.20)
project(forzageddon_quest LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
include(FetchContent)
FetchContent_Declare(opus
  URL https://downloads.xiph.org/releases/opus/opus-1.6.tar.gz
  URL_HASH SHA256=b7637334527201fdfd6dd6a02e67aceffb0e5e60155bbd89175647a80301c92c)
FetchContent_GetProperties(opus)
if(NOT opus_POPULATED)
  FetchContent_Populate(opus)
  add_subdirectory("${opus_SOURCE_DIR}" "${opus_BINARY_DIR}" EXCLUDE_FROM_ALL)
endif()
include("${ROOT}/cmake/terrain_fingerprint.cmake")
fz_stamp_distant_terrain("${ROOT}")
include("${ROOT}/cmake/online.cmake")
fz_add_online("${ROOT}")
set(GLUE "${ANDROID_NDK}/sources/android/native_app_glue")
add_library(openxr_loader SHARED IMPORTED)
set_target_properties(openxr_loader PROPERTIES IMPORTED_LOCATION "${OPENXR_AAR}/jni/arm64-v8a/libopenxr_loader.so")
add_library(forzageddon SHARED
  "${GLUE}/android_native_app_glue.c"
  "${ROOT}/engine/src/mop.cpp" "${ROOT}/engine/src/collision.cpp" "${ROOT}/engine/src/md3.cpp" "${ROOT}/engine/src/mesh_renderer.cpp"
  "${ROOT}/src/quest_runtime.cpp" "${ROOT}/src/quest_audio.cpp" "${ROOT}/src/engine_sound.cpp" "${ROOT}/src/radio_player.cpp" "${ROOT}/src/pace_notes.cpp" "${ROOT}/src/quest_wheel.cpp" "${ROOT}/src/quest_g29.cpp"
  "${ROOT}/src/environment.cpp" "${ROOT}/src/materials.cpp" "${ROOT}/src/world_renderer.cpp" "${ROOT}/src/showroom.cpp" "${ROOT}/src/headlights.cpp" "${ROOT}/src/atmosphere.cpp" "${ROOT}/src/crash_effects.cpp"
  "${ROOT}/src/game.cpp" "${ROOT}/src/replay.cpp" "${ROOT}/src/nitro.cpp" "${ROOT}/src/garage.cpp" "${ROOT}/src/profiles.cpp" "${ROOT}/src/roster.cpp" "${ROOT}/src/traffic.cpp" "${ROOT}/src/vehicle_contact.cpp" "${ROOT}/src/pedestrian_contact.cpp" "${ROOT}/src/career.cpp" "${ROOT}/src/driving.cpp" "${ROOT}/src/mayhem.cpp"
  "${ROOT}/src/region.cpp" "${ROOT}/src/region_props.cpp" "${ROOT}/src/regional_buildings.cpp" "${ROOT}/src/map_navigation.cpp" "${ROOT}/src/map_guidance.cpp" "${ROOT}/src/streaming.cpp" "${ROOT}/src/distant_terrain.cpp"
  "${ROOT}/src/cockpit.cpp" "${ROOT}/src/event_signs.cpp" "${ROOT}/src/world.cpp" "${ROOT}/src/render.cpp" "${ROOT}/src/dashboard.cpp" "${ROOT}/src/region_map.cpp")
target_include_directories(forzageddon PRIVATE "${GLUE}" "${ROOT}/src" "${ROOT}/engine/include"
  "${OPENXR_AAR}/prefab/modules/headers/include")
target_link_libraries(forzageddon PRIVATE Opus::opus openxr_loader android log aaudio EGL GLESv3)
fz_link_online_client(forzageddon "${ROOT}")
target_link_options(forzageddon PRIVATE "-Wl,-u,ANativeActivity_onCreate" "-Wl,--no-undefined")
install(TARGETS forzageddon LIBRARY DESTINATION .)
