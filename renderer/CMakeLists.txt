cmake_minimum_required(VERSION 4.5.1)
project(VulkanRenderer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Vulkan REQUIRED)

file(DOWNLOAD 
https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/c5b0ce68f5449667f6efe03cdf2867e2c1e4feb7/include/vk_mem_alloc.h 
${CMAKE_CURRENT_SOURCE_DIR}/external/vk_mem_alloc.h
     EXPECTED_HASH SHA256=d99e2e0bb77413cc38c152998d17c649370bf165043bd293559dc0cc950d94fd)

file(DOWNLOAD
https://raw.githubusercontent.com/tinyobjloader/tinyobjloader/v2.0.0rc13/tiny_obj_loader.h
${CMAKE_CURRENT_SOURCE_DIR}/external/tiny_obj_loader.h
     EXPECTED_HASH SHA256=a55a0933a29caa0e9e84ef62a45cbe8cb25dd0e17bc2850c591c6b06f95d5ebe)


file(DOWNLOAD
https://raw.githubusercontent.com/nothings/stb/1da9ade1e66195252114f5da497f244704a6c58d/stb_image.h
${CMAKE_CURRENT_SOURCE_DIR}/external/stb_image.h
     EXPECTED_HASH SHA256=dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020)


set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
include(FetchContent)


FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG        3.4
)

FetchContent_Declare(
    freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG        VER-2-14-1
)

FetchContent_Declare(
	glm
	GIT_REPOSITORY	https://github.com/g-truc/glm.git
	GIT_TAG 	0af55ccecd98d4e5a8d1fad7de25ba429d60e863 #refs/tags/1.0.1
)

FetchContent_MakeAvailable(glfw freetype glm)

add_library(VulkanRenderer
    source/main.cpp
    source/DescriptorAllocator.cpp
    source/FontRenderer.cpp
    source/PipelineManager.cpp
    source/Quickmath.cpp
    source/renderObject.cpp
    source/VulkanHelper.cpp
    source/vma.cpp  
    source/Config.cpp 
    source/FrameManager.cpp
    source/RenderContext.cpp
    source/Swapchain.cpp
    source/AppWindow.cpp
    source/AssetManager.cpp
    source/int64vector.cpp
    source/ImageManager.cpp
    source/PipelineBuilder.cpp)

target_include_directories(VulkanRenderer PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/external
)

target_link_libraries(VulkanRenderer PUBLIC glfw freetype Vulkan::Vulkan glm::glm)
