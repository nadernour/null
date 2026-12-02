# cmake -P tools/upload.cmake <folder>: see ne_upload
cmake_minimum_required(VERSION 3.24)
include("${CMAKE_CURRENT_LIST_DIR}/cloud.cmake")

if(NOT CMAKE_ARGC EQUAL 4) # CMAKE_ARGV0-2 are cmake -P <script>
  message(FATAL_ERROR "Usage: cmake -P tools/upload.cmake <folder>")
endif()
ne_upload("${CMAKE_ARGV3}")
