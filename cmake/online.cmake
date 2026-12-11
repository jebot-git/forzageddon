include_guard(GLOBAL)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
include(FetchContent)
set(FZ_ONLINE_ENDPOINT "" CACHE STRING "Operator's dedicated ENet service hostname and optional UDP port")
if(FZ_ONLINE_ENDPOINT AND NOT FZ_ONLINE_ENDPOINT MATCHES "^[A-Za-z0-9.-]+(:[0-9]+)?$")
  message(FATAL_ERROR "FZ_ONLINE_ENDPOINT must be a hostname with optional UDP port")
endif()

function(fz_add_online root)
  find_package(Threads REQUIRED)
  if(TARGET xrengine-net)
    set(transport xrengine-net)
  else()
    # The headless server and standalone Android build need only XR64's peer
    # transport, endpoint parsing and snapshot codec.
    if(NOT TARGET enet)
      FetchContent_Declare(fz_enet
        URL https://codeload.github.com/lsalzman/enet/tar.gz/refs/tags/v1.3.18
        URL_HASH SHA256=28603c895f9ed24a846478180ee72c7376b39b4bb1287b73877e5eae7d96b0dd
        SOURCE_SUBDIR populated-by-xr64)
      FetchContent_MakeAvailable(fz_enet)
      set(XRENGINE_ENET_DIR "${fz_enet_SOURCE_DIR}")
      set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
      include("${root}/engine/packaging/enet.cmake")
    endif()
    get_target_property(enet_dir enet SOURCE_DIR)
    find_package(nlohmann_json 3.11 QUIET)
    if(NOT TARGET nlohmann_json::nlohmann_json)
      FetchContent_Declare(fz_json
        URL https://codeload.github.com/nlohmann/json/tar.gz/refs/tags/v3.11.3
        URL_HASH SHA256=0d8ef5af7f9794e3263480193c491549b2ba6cc74bb018906202ada498a79406)
      set(JSON_BuildTests OFF)
      set(JSON_Install OFF)
      FetchContent_MakeAvailable(fz_json)
    endif()
    add_library(forza_xr64_transport STATIC
      "${root}/engine/src/net/network.cpp" "${root}/engine/src/net/session.cpp"
      "${root}/engine/src/net/snapshot_packet.cpp")
    target_include_directories(forza_xr64_transport PUBLIC "${root}/engine/include" "${root}/engine/include/net" "${enet_dir}/include")
    target_link_libraries(forza_xr64_transport PUBLIC enet nlohmann_json::nlohmann_json Threads::Threads)
    set(transport forza_xr64_transport)
  endif()
  add_library(forza_online STATIC "${root}/src/online_session.cpp")
  target_include_directories(forza_online PUBLIC "${root}/src")
  target_link_libraries(forza_online PUBLIC ${transport} Threads::Threads)
  # A signed APK and desktop/server build from the same world data must agree.
  set(content "")
  foreach(input IN ITEMS region.cpp region_data.inc world.cpp road_mesh.hpp roster.cpp roster.hpp)
    set(path "${root}/src/${input}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    file(SHA256 "${path}" hash)
    string(APPEND content "${hash}")
  endforeach()
  string(SHA256 content_id "${content}")
  target_compile_definitions(forza_online PRIVATE FZ_ONLINE_CONTENT_ID="${content_id}")
endfunction()

function(fz_link_online_client target root)
  target_sources(${target} PRIVATE "${root}/src/online_drive.cpp")
  target_compile_definitions(${target} PRIVATE FZ_ONLINE_ENDPOINT="${FZ_ONLINE_ENDPOINT}")
  target_link_libraries(${target} PRIVATE forza_online)
endfunction()
