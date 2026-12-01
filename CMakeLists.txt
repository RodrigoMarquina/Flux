cmake_minimum_required(VERSION 3.16)
project(Flux)

set(CMAKE_CXX_STANDARD 23)

include(FetchContent)
FETCHCONTENT_DECLARE(GLFW GIT_REPOSITORY https://github.com/glfw/glfw.git)
FETCHCONTENT_MAKEAVAILABLE(GLFW)

find_package(Vulkan REQUIRED)
find_package(glm REQUIRED)

add_executable(Flux
    src/projection.cpp
    src/voxel.cpp
    src/world.cpp
    src/chunk.cpp
    src/frustum.cpp
    src/descriptor_set.cpp
    src/uniform_buffer.cpp
    src/depth_buffer.cpp
    src/vertex.cpp
    src/sync_objects.cpp
    src/pipeline.cpp
    src/shader_module.cpp
    src/command_buffers.cpp
    src/command_pool.cpp
    src/frame_buffers.cpp
    src/render_pass.cpp
    src/swapchain_images.cpp
    src/swapchain.cpp
    src/logical_device.cpp
    src/physical_device.cpp
    src/vulkan_surface.cpp
    src/vulkan_instance.cpp
    src/window.cpp
    src/main.cpp
)

target_include_directories(Flux PUBLIC include)

target_link_libraries(Flux glfw Vulkan::Vulkan glm::glm)

target_compile_options(Flux PRIVATE -Wall -Wextra -Wshadow -Wconversion)