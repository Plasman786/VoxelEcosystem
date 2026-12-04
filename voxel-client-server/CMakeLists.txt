cmake_minimum_required(VERSION 3.20)
project(voxel_client_server VERSION 0.3.0 LANGUAGES CXX)

option(VOXEL_NETWORK_BUILD_TESTS "Build protocol, transport, mesher and world tests" ON)
option(VOXEL_NETWORK_BUILD_EXAMPLES "Build standalone network examples" ON)
option(VOXEL_NETWORK_BUILD_WORLD_FEATURES "Build voxel meshing and server-side world service" ON)
if(VOXEL_NETWORK_BUILD_TESTS)
    enable_testing()
endif()

set(VOXEL_WORLD_GENERATOR_SOURCE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../procedural-world-generator"
    CACHE PATH "Path to the procedural world generator source project")

find_package(Threads REQUIRED)
find_path(ASIO_INCLUDE_DIR asio.hpp)
if(NOT ASIO_INCLUDE_DIR)
    # Boost.Asio is a supported compatibility fallback. Standalone Asio is
    # preferred automatically when the system package is installed.
    find_package(Boost 1.70 CONFIG REQUIRED)
    set(VOXEL_NETWORK_USE_BOOST_ASIO ON)
endif()

add_library(voxel_network_protocol src/Protocol.cpp)
add_library(voxel_network::protocol ALIAS voxel_network_protocol)
target_compile_features(voxel_network_protocol PUBLIC cxx_std_17)
target_include_directories(voxel_network_protocol
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
           $<INSTALL_INTERFACE:include>)

add_library(voxel_network_transport
    src/NetworkServer.cpp
    src/NetworkClient.cpp)
add_library(voxel_network::transport ALIAS voxel_network_transport)
target_compile_features(voxel_network_transport PUBLIC cxx_std_17)
target_include_directories(voxel_network_transport
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
           $<INSTALL_INTERFACE:include>)
target_link_libraries(voxel_network_transport
    PUBLIC voxel_network::protocol Threads::Threads)
if(ASIO_INCLUDE_DIR)
    target_include_directories(voxel_network_transport PUBLIC "${ASIO_INCLUDE_DIR}")
    target_compile_definitions(voxel_network_transport PUBLIC VOXEL_NETWORK_STANDALONE_ASIO=1)
elseif(VOXEL_NETWORK_USE_BOOST_ASIO)
    target_link_libraries(voxel_network_transport PUBLIC Boost::headers)
    target_compile_definitions(voxel_network_transport PUBLIC BOOST_ERROR_CODE_HEADER_ONLY=1)
endif()

foreach(target voxel_network_protocol voxel_network_transport)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
    endif()
endforeach()

if(VOXEL_NETWORK_BUILD_EXAMPLES)
    add_executable(voxel_server examples/server_main.cpp)
    target_link_libraries(voxel_server PRIVATE voxel_network::transport)
    add_executable(voxel_client examples/client_main.cpp)
    target_link_libraries(voxel_client PRIVATE voxel_network::transport)
endif()

if(VOXEL_NETWORK_BUILD_WORLD_FEATURES)
    if(NOT TARGET voxel_world::voxel_world)
        if(NOT EXISTS "${VOXEL_WORLD_GENERATOR_SOURCE_DIR}/CMakeLists.txt")
            message(FATAL_ERROR
                "World generator source not found. Set VOXEL_WORLD_GENERATOR_SOURCE_DIR.")
        endif()
        add_subdirectory("${VOXEL_WORLD_GENERATOR_SOURCE_DIR}"
                         "${CMAKE_CURRENT_BINARY_DIR}/voxel-world-generator")
    endif()

    add_library(voxel_meshing src/meshing/GreedyMesher.cpp)
    add_library(voxel_meshing::voxel_meshing ALIAS voxel_meshing)
    target_compile_features(voxel_meshing PUBLIC cxx_std_17)
    target_include_directories(voxel_meshing
        PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
               $<INSTALL_INTERFACE:include>)
    target_link_libraries(voxel_meshing PUBLIC voxel_world::voxel_world)

    add_library(voxel_world_service src/WorldService.cpp)
    add_library(voxel_network::world_service ALIAS voxel_world_service)
    target_compile_features(voxel_world_service PUBLIC cxx_std_17)
    target_include_directories(voxel_world_service
        PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
               $<INSTALL_INTERFACE:include>)
    target_link_libraries(voxel_world_service
        PUBLIC voxel_network::transport voxel_world::voxel_world)

    foreach(target voxel_meshing voxel_world_service)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4 /permissive-)
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
        endif()
    endforeach()

    if(VOXEL_NETWORK_BUILD_EXAMPLES)
        add_executable(voxel_world_server examples/world_server_main.cpp)
        target_link_libraries(voxel_world_server PRIVATE voxel_network::world_service)
        add_executable(voxel_world_client examples/world_client_main.cpp)
        target_link_libraries(voxel_world_client PRIVATE voxel_network::transport)
    endif()

    if(VOXEL_NETWORK_BUILD_TESTS)
        add_executable(mesher_tests tests/mesher_tests.cpp)
        target_link_libraries(mesher_tests PRIVATE voxel_meshing::voxel_meshing)
        add_test(NAME mesher_tests COMMAND mesher_tests)

        add_executable(world_service_tests tests/world_service_tests.cpp)
        target_link_libraries(world_service_tests PRIVATE voxel_network::world_service)
        add_test(NAME world_service_tests COMMAND world_service_tests)

        add_executable(world_transfer_tests tests/world_transfer_tests.cpp)
        target_link_libraries(world_transfer_tests PRIVATE voxel_network::world_service)
        add_test(NAME world_transfer_tests COMMAND world_transfer_tests)
        set_tests_properties(world_transfer_tests PROPERTIES TIMEOUT 30)
    endif()
endif()

if(VOXEL_NETWORK_BUILD_TESTS)
    add_executable(protocol_tests tests/protocol_tests.cpp)
    target_link_libraries(protocol_tests PRIVATE voxel_network::protocol)
    add_test(NAME protocol_tests COMMAND protocol_tests)

    add_executable(transport_tests tests/transport_tests.cpp)
    target_link_libraries(transport_tests PRIVATE voxel_network::transport)
    add_test(NAME transport_tests COMMAND transport_tests)
    set_tests_properties(transport_tests PROPERTIES TIMEOUT 20)
endif()
