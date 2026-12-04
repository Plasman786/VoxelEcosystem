cmake_minimum_required(VERSION 3.20)
project(voxel_ecosystem_preview VERSION 0.3.0 LANGUAGES C CXX)

enable_testing()

# The three libraries remain separately defined and independently buildable.
# This workspace-level target is only a local integration/visualisation harness.
add_subdirectory(voxel-renderer)
add_subdirectory(procedural-world-generator)
add_subdirectory(voxel-client-server)
add_subdirectory(voxel-application)

add_executable(voxel_world_preview examples/world_preview.cpp)
target_compile_features(voxel_world_preview PRIVATE cxx_std_17)
target_link_libraries(voxel_world_preview PRIVATE
    voxel_renderer
    voxel_world
    voxel_meshing
    glfw
)
if(MSVC)
    target_compile_options(voxel_world_preview PRIVATE /W4 /permissive-)
else()
    target_compile_options(voxel_world_preview PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
endif()
