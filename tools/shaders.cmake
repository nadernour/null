include("${CMAKE_CURRENT_LIST_DIR}/cloud.cmake")

# Compiles SOURCE_DIR's .slang files to <name>.spv in OUTPUT_DIR with a downloaded Slang, before TARGET builds.
function(ne_add_shaders target)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "SOURCE_DIR;OUTPUT_DIR" "")
  if(arg_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "ne_add_shaders(${target}): unknown arguments '${arg_UNPARSED_ARGUMENTS}'")
  endif()

  # Slang shader compiler: this platform's archive, with the SHA-256 GitHub lists for it
  set(slang_version "2026.20")
  set(slang_archive_Windows "windows-x86_64.zip")
  set(slang_sha256_Windows "e6dd32bbddf1720ebb4e679d55e9635ce792865a5bd84f3d2cd9af28647c0174")
  set(slang_archive_Linux "linux-x86_64-glibc-2.28.tar.gz") # No LLVM backend: 28 MB instead of 80 MB
  set(slang_sha256_Linux "84ebd777968caceea26b21bfd014341078be6047be6c5a963a69f984f896cebd")
  ne_download(slang IN tools
    URL "https://github.com/shader-slang/slang/releases/download/v${slang_version}/slang-${slang_version}-${slang_archive_${CMAKE_HOST_SYSTEM_NAME}}"
    SHA256 "${slang_sha256_${CMAKE_HOST_SYSTEM_NAME}}"
    DIR_VARIABLE slang_dir
  )
  set(slangc "${slang_dir}/bin/slangc${CMAKE_EXECUTABLE_SUFFIX}")
  message(STATUS "slangc: ${slangc}")

  file(GLOB_RECURSE shaders LIST_DIRECTORIES false CONFIGURE_DEPENDS "${arg_SOURCE_DIR}/*.slang")
  file(MAKE_DIRECTORY "${arg_OUTPUT_DIR}")
  set(spirv_files "")
  foreach(shader ${shaders})
    get_filename_component(shader_name "${shader}" NAME_WE)
    set(spirv "${arg_OUTPUT_DIR}/${shader_name}.spv")
    message(STATUS "SLANGC compile: ${shader}")
    add_custom_command(
      OUTPUT "${spirv}"
      COMMAND "${slangc}" "${shader}"
              -target spirv
              -profile sm_5_1+spirv_1_4 # Shader Model 5.1 adds NonUniformResourceIndex; later features still warn 41012
              -emit-spirv-directly
              -fvk-use-entrypoint-name
              -o "${spirv}"
      DEPENDS "${shader}" "${slangc}"
      COMMENT "compiling shader ${shader_name} to SPIR-V"
    )
    list(APPEND spirv_files "${spirv}")
  endforeach()

  add_custom_target(${target}_shaders DEPENDS ${spirv_files})
  add_dependencies(${target} ${target}_shaders)
endfunction()
