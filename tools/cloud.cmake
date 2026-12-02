# Downloads that every build folder shares, and uploads to the release this repo hosts its own folders in.
include_guard(GLOBAL)

get_filename_component(NE_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE) # In cmake -P, CMAKE_SOURCE_DIR is the working directory

# Folders this repo hosts, as zips in this release named by ne_cloud_zip_name.
# Never replace or delete one: older commits still download it.
set(NE_CLOUD_REPO "nadernour/null")
set(NE_CLOUD_RELEASE "cloud")

# ne_download deletes <IN>/downloads/<name>, so a name can't hold a path that reaches outside it
function(ne_check_download_name name)
  if(NOT name MATCHES "^[a-z0-9_]+$")
    message(FATAL_ERROR "A download's name must be lowercase letters, digits and underscores, not '${name}'")
  endif()
endfunction()

# <name>-<first 12 characters of its SHA-256>.zip
function(ne_cloud_zip_name out_var name sha256)
  string(SUBSTRING "${sha256}" 0 12 short_sha256)
  set(${out_var} "${name}-${short_sha256}.zip" PARENT_SCOPE)
endfunction()

# Extracts URL's archive into <IN>/downloads/<name>: IN is tools for files the build runs, content for files the app reads.
# Without URL, it's the zip ne_upload uploaded, and SHA256 the hash it printed.
# A matching .sha256 in that folder skips it; a new hash replaces the folder. DIR_VARIABLE, if given, receives the folder.
# The archive's top level becomes the folder: unlike FetchContent, a single wrapping folder isn't stripped.
function(ne_download name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "IN;URL;SHA256;DIR_VARIABLE" "")
  if(arg_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "ne_download(${name}): unknown arguments '${arg_UNPARSED_ARGUMENTS}'")
  endif()
  ne_check_download_name(${name})
  if(NOT arg_IN MATCHES "^(tools|content)$")
    message(FATAL_ERROR "ne_download(${name}): IN must be tools or content, not '${arg_IN}'")
  endif()
  if(NOT arg_URL)
    ne_cloud_zip_name(zip_name ${name} "${arg_SHA256}")
    set(arg_URL "https://github.com/${NE_CLOUD_REPO}/releases/download/${NE_CLOUD_RELEASE}/${zip_name}")
  endif()
  set(download_dir "${NE_ROOT_DIR}/${arg_IN}/downloads/${name}")
  if(arg_DIR_VARIABLE)
    set(${arg_DIR_VARIABLE} "${download_dir}" PARENT_SCOPE)
  endif()

  # Build folders configured at once would extract over each other. The lock can't go in download_dir: it's deleted while held
  file(LOCK "${NE_ROOT_DIR}/build/downloads.lock" GUARD FUNCTION)
  set(hash_file "${download_dir}/.sha256")
  if(EXISTS "${hash_file}")
    file(READ "${hash_file}" extracted_sha256)
    if(extracted_sha256 STREQUAL arg_SHA256)
      return()
    endif()
  endif()

  set(archive "${CMAKE_BINARY_DIR}/_archives/${name}") # Extraction detects the format from the contents, not the extension
  message(STATUS "Downloading ${name}: ${arg_URL}")
  file(DOWNLOAD "${arg_URL}" "${archive}" EXPECTED_HASH SHA256=${arg_SHA256}) # A failure, or a wrong hash, ends the function here
  file(REMOVE_RECURSE "${download_dir}")
  file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${download_dir}" TOUCH) # With archive dates, a Slang bump wouldn't recompile shaders
  file(REMOVE "${archive}")
  file(WRITE "${hash_file}" "${arg_SHA256}") # Last, so an interrupted extract is redone
endfunction()

# Zips FOLDER's contents, named after it, and uploads them with gh if installed; without gh, the zip stays in build/.
function(ne_upload folder)
  get_filename_component(folder "${folder}" ABSOLUTE)
  get_filename_component(name "${folder}" NAME)
  ne_check_download_name(${name}) # Before an upload that can't be deleted

  # .sha256 is ne_download's record of what it extracted
  file(GLOB items RELATIVE "${folder}" "${folder}/*")
  list(REMOVE_ITEM items ".sha256")
  if(NOT items) # cmake -E tar would write a broken zip and succeed
    message(FATAL_ERROR "${folder} is missing or empty")
  endif()
  set(build_dir "${NE_ROOT_DIR}/build")
  file(MAKE_DIRECTORY "${build_dir}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${build_dir}/${name}.zip" --format=zip -- ${items}
    WORKING_DIRECTORY "${folder}" COMMAND_ERROR_IS_FATAL ANY)
  file(SHA256 "${build_dir}/${name}.zip" sha256)
  ne_cloud_zip_name(zip_name ${name} ${sha256})
  set(zip "${build_dir}/${zip_name}")
  file(RENAME "${build_dir}/${name}.zip" "${zip}")

  find_program(gh gh)
  if(gh)
    # No --clobber: older commits download the zip already there
    execute_process(COMMAND "${gh}" release upload "${NE_CLOUD_RELEASE}" "${zip}" --repo "${NE_CLOUD_REPO}" COMMAND_ERROR_IS_FATAL ANY)
    file(REMOVE "${zip}")
    message(STATUS "Uploaded ${zip_name}")
  else()
    message(WARNING "gh isn't installed: upload ${zip} to https://github.com/${NE_CLOUD_REPO}/releases/tag/${NE_CLOUD_RELEASE}")
  endif()
  message(STATUS "SHA256 ${sha256}")
endfunction()
