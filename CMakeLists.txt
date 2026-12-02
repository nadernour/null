cmake_minimum_required(VERSION 3.24)
project(null VERSION 1.0.0 LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # generate compile_commands.json for nvim's lsp
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Standalone/Packaged build option. Defaults to OFF for all configurations.
option(NE_PACKAGED_BUILD "Build the application as a packaged standalone build" OFF)

set(NE_ENGINE_TARGET "null_engine")
set(NE_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
set(NE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(NE_BIN_DIR "${CMAKE_BINARY_DIR}/bin")
set(NE_COMPILED_SHADER_REL_DIR "compiled_shaders")
set(NE_BIN_SHADER_DIR "${NE_BIN_DIR}/${NE_COMPILED_SHADER_REL_DIR}")

include("${CMAKE_CURRENT_SOURCE_DIR}/tools/content.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/tools/shaders.cmake")

# ----------------------------------------------------------------------
# Thirdparty
# ----------------------------------------------------------------------
# Vulkan headers, utility headers, volk, and VMA, vendored at Vulkan SDK 1.4.350.1
add_subdirectory("${NE_THIRD_PARTY_DIR}/vulkan")
add_subdirectory("${NE_THIRD_PARTY_DIR}/vulkan_utility")
add_subdirectory("${NE_THIRD_PARTY_DIR}/volk")
add_subdirectory("${NE_THIRD_PARTY_DIR}/vma")

set(GLFW_BUILD_DOCS OFF) # The docs folder is not vendored
add_subdirectory("${NE_THIRD_PARTY_DIR}/glfw")
add_subdirectory("${NE_THIRD_PARTY_DIR}/cgltf")
add_subdirectory("${NE_THIRD_PARTY_DIR}/stb")
add_subdirectory("${NE_THIRD_PARTY_DIR}/imgui")
add_subdirectory("${NE_THIRD_PARTY_DIR}/mikktspace")

# ----------------------------------------------------------------------
# The Main App
# ----------------------------------------------------------------------
add_executable(${NE_ENGINE_TARGET})

file(GLOB_RECURSE NE_SOURCE_FILES
  LIST_DIRECTORIES false
  RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
  CONFIGURE_DEPENDS
  src/*.h src/*.cpp
)

if(MSVC)
  string(REGEX REPLACE "/EH[a-z]+" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}") # Disable Exceptions
endif()

target_sources(${NE_ENGINE_TARGET} PRIVATE ${NE_SOURCE_FILES})
target_include_directories(${NE_ENGINE_TARGET} PRIVATE ${NE_SOURCE_DIR})
target_link_libraries(${NE_ENGINE_TARGET} PRIVATE
  vulkan_headers
  vulkan_utility
  volk
  vma
  glfw
  cgltf
  stb
  imgui
  mikktspace
)
target_compile_definitions(${NE_ENGINE_TARGET} PRIVATE
  $<$<CONFIG:Debug>:NE_BUILD_DEBUG>
  $<$<CONFIG:RelWithDebInfo>:NE_BUILD_DEVELOPMENT>
  $<$<CONFIG:Release>:NE_BUILD_SHIPPING>

  $<$<PLATFORM_ID:Windows>:NE_PLATFORM_WINDOWS>
  $<$<PLATFORM_ID:Linux>:NE_PLATFORM_LINUX>
  $<$<PLATFORM_ID:Darwin>:NE_PLATFORM_APPLE>

  # Asset referencing configuration
  NE_CONTENT_DIR="$<IF:$<BOOL:${NE_PACKAGED_BUILD}>,content,../../../content>"
  NE_SHADER_DIR="${NE_COMPILED_SHADER_REL_DIR}"
  NE_SAVED_DIR="saved"

  # Disable Exceptions
  $<$<CXX_COMPILER_ID:MSVC>:_HAS_EXCEPTIONS=0>

  VK_NO_PROTOTYPES
  VMA_STATIC_VULKAN_FUNCTIONS=0
  VMA_DYNAMIC_VULKAN_FUNCTIONS=0
  GLFW_INCLUDE_NONE # Vulkan only: glfw3.h skips the OpenGL headers (libgl-dev on Linux)
)

target_compile_options(${NE_ENGINE_TARGET} PRIVATE
  $<$<CXX_COMPILER_ID:MSVC>:/W4 /utf-8 /Zc:preprocessor /MP>
  $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-Wall;-Wextra;-Wpedantic;-fno-exceptions>
)

set_target_properties(${NE_ENGINE_TARGET} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${NE_BIN_DIR})

# ----------------------------------------------------------------------
# Shaders
# ----------------------------------------------------------------------
ne_add_shaders(${NE_ENGINE_TARGET} SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders" OUTPUT_DIR "${NE_BIN_SHADER_DIR}")

# Post-build asset copying for packaged builds
if(NE_PACKAGED_BUILD)
  add_custom_command(
    TARGET ${NE_ENGINE_TARGET} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/content"
            "${NE_BIN_DIR}/content"
    COMMENT "Copying assets to build binary directory for packaged build..."
  )
endif()

message(STATUS "✅ ${NE_ENGINE_TARGET} configured with C++${CMAKE_CXX_STANDARD}")
