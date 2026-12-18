file(GLOB_RECURSE app_sources ${CMAKE_SOURCE_DIR}/src/*.*)

# the PortaLoRa glue is an example of MeshLib, it is compiled straight from the submodule
set(mesh_glue ${CMAKE_SOURCE_DIR}/../MeshLib/examples/portalora)

idf_component_register(SRCS ${app_sources} ${mesh_glue}/src/portalora_glue.c
                       INCLUDE_DIRS "${CMAKE_SOURCE_DIR}/../common" ${mesh_glue}/include)
