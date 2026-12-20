cmake_minimum_required(VERSION 3.20)
project(AVD LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Compile resources (conditionally embed icon if res/app.ico exists)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/res/app.ico" OR EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app.ico")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app.ico" AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/res/app.ico")
        file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/app.ico" DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/res")
    endif()
    set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} -DHAVE_APP_ICON -I${CMAKE_CURRENT_SOURCE_DIR}/res")
endif()
set(RESOURCES res/resource.rc)

# Source files
set(SOURCES
    src/main.cpp
    src/dialogs.cpp
    src/queue_manager.cpp
    src/card_list_view.cpp
    src/dep_checker.cpp
    src/config.cpp
    src/utils.cpp
    src/external_ipc.cpp
    ${RESOURCES}
)

add_executable(AVD WIN32 ${SOURCES})

# Target static and lightweight build
if(MINGW)
    target_compile_options(AVD PRIVATE -O2 -Wall -Wextra -Wno-missing-field-initializers)
    target_link_options(AVD PRIVATE
        -mwindows
        -static
        -static-libgcc
        -static-libstdc++
        -s
        -B${CMAKE_CURRENT_SOURCE_DIR}/res
    )
endif()

target_link_libraries(AVD PRIVATE
    comctl32
    shlwapi
    shell32
    ole32
    uuid
    comdlg32
    winhttp
    ws2_32
)

# Output directly to project root for portability next to yt-dlp.exe and deno.exe
set_target_properties(AVD PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}"
)

# Test target
add_executable(test_dep_checker
    tests/test_dep_checker.cpp
    src/dep_checker.cpp
    src/utils.cpp
)
target_include_directories(test_dep_checker PRIVATE src)
target_compile_options(test_dep_checker PRIVATE -UNDEBUG)
target_link_libraries(test_dep_checker PRIVATE
    comctl32
    shlwapi
    shell32
    ole32
    uuid
    comdlg32
    winhttp
)

add_executable(test_runner
    tests/test_history_duplicates.cpp
    src/queue_manager.cpp
    src/config.cpp
    src/utils.cpp
    src/external_ipc.cpp
)
target_include_directories(test_runner PRIVATE src)
target_compile_options(test_runner PRIVATE -UNDEBUG)
target_link_libraries(test_runner PRIVATE
    comctl32
    shlwapi
    shell32
    ole32
    uuid
    comdlg32
    winhttp
    ws2_32
)
