# Content the app reads, downloaded into content/downloads/. Each folder is uploaded with tools/upload.cmake.
include("${CMAKE_CURRENT_LIST_DIR}/cloud.cmake")

ne_download(test_assets IN content SHA256 "508676724b97e2fc2b368440658bf051f647dca890041c85e7d6675c778adb01") # glTF test models
ne_download(environment_maps IN content SHA256 "e8aaa67cd1c67f528ff8a13de97979a1798335a0a63c694d1d8d6eb9e1649986") # HDR skies
