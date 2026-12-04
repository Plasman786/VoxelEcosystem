cmake_minimum_required(VERSION 3.20)
project(voxel_application VERSION 0.4.0 LANGUAGES CXX)

option(VOXEL_APPLICATION_BUILD_TESTS "Build voxel application tests" ON)

find_package(Threads REQUIRED)
find_package(glfw3 3.4 REQUIRED)

add_library(voxel_application_core
    src/BlockRaycaster.cpp
    src/LocalWorldSource.cpp
    src/RemoteWorldSource.cpp
    src/ChunkManager.cpp
    src/MeshWorker.cpp
)
add_library(voxel_application::core ALIAS voxel_application_core)
target_compile_features(voxel_application_core PUBLIC cxx_std_17)
target_include_directories(voxel_application_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
target_link_libraries(voxel_application_core
    PUBLIC voxel_world::voxel_world voxel_meshing::voxel_meshing
           voxel_network::transport Threads::Threads
)

add_library(voxel_application_graphics
    src/BlockSelectionRenderer.cpp
    src/BlockTextureAtlas.cpp
    src/WorldCamera.cpp
    src/ChunkGpuMesh.cpp
    src/ChunkRenderManager.cpp
)
add_library(voxel_application::graphics ALIAS voxel_application_graphics)
target_compile_features(voxel_application_graphics PUBLIC cxx_std_17)
target_include_directories(voxel_application_graphics
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
target_link_libraries(voxel_application_graphics
    PUBLIC voxel_application::core voxel_renderer::voxel_renderer
           voxel_meshing::voxel_meshing glfw
)

add_executable(voxel_app src/main.cpp)
target_compile_features(voxel_app PRIVATE cxx_std_17)
target_link_libraries(voxel_app PRIVATE voxel_application::graphics glfw)
target_compile_definitions(voxel_app PRIVATE
    "VOXEL_APPLICATION_ASSET_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/assets\""
    "VOXEL_APPLICATION_BLOCK_CATALOGUE_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/../voxel-client-server/assets/blocks.json\"")

if(MSVC)
    target_compile_options(voxel_application_core PRIVATE /W4 /permissive-)
    target_compile_options(voxel_application_graphics PRIVATE /W4 /permissive-)
    target_compile_options(voxel_app PRIVATE /W4 /permissive-)
else()
    foreach(target voxel_application_core voxel_application_graphics voxel_app)
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
    endforeach()
endif()

if(VOXEL_APPLICATION_BUILD_TESTS)
    enable_testing()

    add_executable(application_tests tests/application_tests.cpp)
    target_compile_features(application_tests PRIVATE cxx_std_17)
    target_link_libraries(application_tests PRIVATE voxel_application::core)

    add_executable(application_graphics_tests tests/graphics_tests.cpp)
    target_compile_features(application_graphics_tests PRIVATE cxx_std_17)
    target_link_libraries(application_graphics_tests PRIVATE voxel_application::graphics)

    add_executable(block_raycast_tests tests/block_raycast_tests.cpp)
    target_compile_features(block_raycast_tests PRIVATE cxx_std_17)
    target_link_libraries(block_raycast_tests PRIVATE voxel_application::core)

    add_executable(remote_world_source_tests tests/remote_world_source_tests.cpp)
    target_compile_features(remote_world_source_tests PRIVATE cxx_std_17)
    target_link_libraries(remote_world_source_tests PRIVATE
        voxel_application::core voxel_network::world_service)
    target_compile_definitions(application_graphics_tests PRIVATE
        "VOXEL_APPLICATION_ASSET_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/assets\""
        "VOXEL_APPLICATION_BLOCK_CATALOGUE_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/../voxel-client-server/assets/blocks.json\"")

    if(MSVC)
        target_compile_options(application_tests PRIVATE /W4 /permissive-)
        target_compile_options(application_graphics_tests PRIVATE /W4 /permissive-)
        target_compile_options(remote_world_source_tests PRIVATE /W4 /permissive-)
    else()
        foreach(target application_tests application_graphics_tests block_raycast_tests remote_world_source_tests)
            target_compile_options(${target} PRIVATE
                -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
        endforeach()
    endif()

    add_test(NAME application_tests COMMAND application_tests)
    add_test(NAME application_graphics_tests COMMAND application_graphics_tests)
    add_test(NAME block_raycast_tests COMMAND block_raycast_tests)
    add_test(NAME remote_world_source_tests COMMAND remote_world_source_tests)
    set_tests_properties(application_tests application_graphics_tests
        PROPERTIES TIMEOUT 30)
    set_tests_properties(block_raycast_tests PROPERTIES TIMEOUT 20)
    set_tests_properties(remote_world_source_tests PROPERTIES TIMEOUT 45)
endif()
