cmake_minimum_required(VERSION 3.20)
project(procedural_world_generator VERSION 0.1.0 LANGUAGES CXX)

option(VOXEL_WORLD_BUILD_TESTS "Build world generator tests" ON)
option(VOXEL_WORLD_BUILD_TOOLS "Build world generator command-line tools" ON)

add_library(voxel_world
    src/NoiseGenerator.cpp
    src/TerrainGenerator.cpp
    src/ChunkStorage.cpp
    src/WorldMetadataStorage.cpp
)
add_library(voxel_world::voxel_world ALIAS voxel_world)

target_compile_features(voxel_world PUBLIC cxx_std_17)
target_include_directories(voxel_world
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

if(MSVC)
    target_compile_options(voxel_world PRIVATE /W4 /permissive-)
else()
    target_compile_options(voxel_world PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
endif()

if(VOXEL_WORLD_BUILD_TOOLS)
    add_executable(worldgen_cli tools/worldgen_cli.cpp)
    target_link_libraries(worldgen_cli PRIVATE voxel_world::voxel_world)

    add_executable(worldgen_profile tools/worldgen_profile.cpp)
    target_link_libraries(worldgen_profile PRIVATE voxel_world::voxel_world)
endif()

if(VOXEL_WORLD_BUILD_TESTS)
    enable_testing()
    add_executable(worldgen_tests tests/worldgen_tests.cpp)
    target_link_libraries(worldgen_tests PRIVATE voxel_world::voxel_world)
    add_test(NAME worldgen_tests COMMAND worldgen_tests)
endif()
