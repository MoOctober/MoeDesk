cmake_minimum_required(VERSION 3.16)

# Generate embedded assets before ESP-IDF resolves EMBED_FILES.
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "tools/build_lyric_downloads.py" "tools/client-files.json"
    "console/src/index.html" "console/src/app.js" "offline_content/moedesk-offline.tsv"
    "music_resources/MoeDesk-Demo.lrc" "music_resources/MoeDesk-Lyric-Guide.txt")
file(GLOB CLIENT_INPUTS CONFIGURE_DEPENDS
    "windows/*.py" "windows/*.bat" "windows/*.md" "windows/requirements.txt"
    "android/*.gradle" "android/*.md" "android/app/*.gradle"
    "android/app/src/main/*.xml" "android/app/src/main/java/com/moedesk/bridge/*.java")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CLIENT_INPUTS})
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_lyric_downloads.py"
    RESULT_VARIABLE console_result)
if(NOT console_result STREQUAL "0")
    message(FATAL_ERROR "Failed to prepare the MoeDesk console")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(moedesk)
