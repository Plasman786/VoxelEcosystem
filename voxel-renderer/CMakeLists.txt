cmake_minimum_required(VERSION 3.20)
project(voxel_renderer VERSION 0.2.0 LANGUAGES C CXX)

option(VOXEL_RENDERER_BUILD_EXAMPLE "Build the textured rendering example" ON)
option(VOXEL_RENDERER_ALLOW_GLEW_TEST_FALLBACK
       "Use installed GLEW only as an offline/local validation fallback" OFF)

find_package(OpenGL REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(glfw3 3.4 REQUIRED)

if(VOXEL_RENDERER_ALLOW_GLEW_TEST_FALLBACK)
    # This fallback exists only so the source can be compiled in an offline
    # environment. Normal builds use GLAD 2 and must leave this option OFF.
    find_package(GLEW REQUIRED)
    add_library(voxel_gl_loader INTERFACE)
    target_link_libraries(voxel_gl_loader INTERFACE GLEW::GLEW)
    target_compile_definitions(voxel_gl_loader INTERFACE VOXEL_RENDERER_GLEW_FALLBACK=1)
else()
    include(FetchContent)
    FetchContent_Declare(
        glad
        GIT_REPOSITORY https://github.com/Dav1dde/glad.git
        GIT_TAG v2.0.8
        GIT_SHALLOW TRUE
        # GLAD 2 keeps its CMake project in the cmake/ subdirectory.
        SOURCE_SUBDIR cmake
    )
    FetchContent_MakeAvailable(glad)

    # GLAD 2's generator reads the checked-out repository from this directory.
    set(GLAD_SOURCES_DIR "${glad_SOURCE_DIR}")
    find_package(Python COMPONENTS Interpreter REQUIRED)
    execute_process(
        COMMAND "${Python_EXECUTABLE}" -c "import jinja2"
        RESULT_VARIABLE GLAD_JINJA_RESULT
        OUTPUT_QUIET ERROR_QUIET
    )
    if(NOT GLAD_JINJA_RESULT EQUAL 0)
        message(FATAL_ERROR
            "GLAD 2 requires the Python Jinja2 package. Install it with: sudo apt install python3-jinja2")
    endif()

    glad_add_library(glad_gl_core_33 STATIC REPRODUCIBLE API gl:core=3.3)
    add_library(voxel_gl_loader ALIAS glad_gl_core_33)
endif()

add_library(voxel_renderer
    src/Renderer.cpp
    src/Camera.cpp
    src/Shader.cpp
    src/Texture.cpp
    src/VertexArray.cpp
    src/VertexBuffer.cpp
    src/IndexBuffer.cpp
    third_party/stb_image/stb_image.cpp
)
add_library(voxel_renderer::voxel_renderer ALIAS voxel_renderer)

target_compile_features(voxel_renderer PUBLIC cxx_std_17)
target_include_directories(voxel_renderer
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb_image
)
target_link_libraries(voxel_renderer
    PUBLIC OpenGL::GL glm::glm voxel_gl_loader)

if(MSVC)
    target_compile_options(voxel_renderer PRIVATE /W4 /permissive-)
else()
    target_compile_options(voxel_renderer PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
endif()

if(VOXEL_RENDERER_BUILD_EXAMPLE)
    add_executable(renderer_textured_quad examples/textured_quad.cpp)
    target_compile_features(renderer_textured_quad PRIVATE cxx_std_17)
    target_link_libraries(renderer_textured_quad PRIVATE voxel_renderer::voxel_renderer glfw)

    add_executable(renderer_textured_cube examples/textured_cube.cpp)
    target_compile_features(renderer_textured_cube PRIVATE cxx_std_17)
    target_link_libraries(renderer_textured_cube PRIVATE voxel_renderer::voxel_renderer glfw)

    # Resolve example assets independently of the shell's current directory.
    foreach(example_target IN ITEMS renderer_textured_quad renderer_textured_cube)
        target_compile_definitions(${example_target} PRIVATE
            "VOXEL_RENDERER_ASSET_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/assets\"")
    endforeach()
endif()
