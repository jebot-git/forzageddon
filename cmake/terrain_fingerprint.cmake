# The offline mesh certificate is valid for one native terrain definition.
function(fz_stamp_distant_terrain root)
  set(hashes "")
  foreach(input IN ITEMS src/region.cpp src/region_data.inc src/world.cpp src/road_mesh.hpp src/region.hpp src/world.hpp)
    set(file "${root}/${input}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
    file(SHA256 "${file}" hash)
    string(APPEND hashes "${hash}\n")
  endforeach()
  string(SHA256 terrain_hash "${hashes}")
  set_property(SOURCE "${root}/src/distant_terrain.cpp" "${root}/tools/terrain-evaluation/bake.cpp"
    APPEND PROPERTY COMPILE_DEFINITIONS "FZ_TERRAIN_SOURCE_HASH=\"${terrain_hash}\"")
endfunction()
