# The pinned XR64 engine has a WGL OpenXR binding. Its standalone build
# currently requires GLX/EGL. Build its client components against Win32 here.
set(engine_dir "${CMAKE_CURRENT_SOURCE_DIR}/engine")
add_library(xrengine STATIC "${engine_dir}/src/collision.cpp" "${engine_dir}/src/md3.cpp")
target_include_directories(xrengine PUBLIC "${engine_dir}/include")
target_compile_definitions(xrengine PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
add_library(xrengine-gl STATIC "${engine_dir}/src/mesh_renderer.cpp")
target_link_libraries(xrengine-gl PUBLIC xrengine GLEW::GLEW opengl32)

add_library(xrengine-openxr STATIC "${engine_dir}/src/xr.cpp" "${engine_dir}/src/xr_hand_input.cpp")
target_compile_definitions(xrengine-openxr PRIVATE TEMPEST_OPENXR=1)
target_link_libraries(xrengine-openxr PUBLIC xrengine-gl SDL2::SDL2 OpenXR::openxr_loader)

add_library(xrengine-audio STATIC "${engine_dir}/src/mop.cpp" "${engine_dir}/src/speech.cpp" "${engine_dir}/src/wav.cpp")
target_link_libraries(xrengine-audio PUBLIC xrengine SDL2::SDL2 Opus::opus)

# Apply the WGL host changes in the build tree. Reconfigure when either input
# changes and fail if updating the submodule invalidates the patch.
find_package(Git REQUIRED)
set(wgl_dir "${CMAKE_CURRENT_BINARY_DIR}/xr64-wgl")
file(MAKE_DIRECTORY "${wgl_dir}")
set(wgl_patch "${CMAKE_CURRENT_LIST_DIR}/xr64-wgl.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${wgl_patch}")
configure_file("${engine_dir}/src/xr64.cpp" "${wgl_dir}/xr64.cpp" COPYONLY)
execute_process(COMMAND "${GIT_EXECUTABLE}" apply --no-index "${wgl_patch}"
                WORKING_DIRECTORY "${wgl_dir}" COMMAND_ERROR_IS_FATAL ANY)
add_library(xrengine-xr64 STATIC "${wgl_dir}/xr64.cpp")
target_compile_definitions(xrengine-xr64 PUBLIC XR64_HAS_GL=1 XR64_HAS_XR=1 XR64_HAS_AUDIO=1)
target_include_directories(xrengine-xr64 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(xrengine-xr64 PUBLIC xrengine-openxr xrengine-audio)
