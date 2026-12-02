# Content the app reads, downloaded into content/downloads/. Each folder is uploaded with tools/upload.cmake.
include("${CMAKE_CURRENT_LIST_DIR}/cloud.cmake")

ne_download(test_assets IN content SHA256 "508676724b97e2fc2b368440658bf051f647dca890041c85e7d6675c778adb01") # glTF test models
