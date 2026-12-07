cmake_minimum_required(VERSION 3.16)
project(campus_nav C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# ---- raylib 5.0：自动从 GitHub 下载编译，无需预装 ---------------------------
include(FetchContent)
FetchContent_Declare(
    raylib
    URL https://github.com/raysan5/raylib/archive/refs/tags/5.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(raylib)

# ---- 主程序 -----------------------------------------------------------------
add_executable(campus_nav
    src/main.c
    src/campus_algo.c
    src/campus_data.c
)

target_include_directories(campus_nav PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_link_libraries(campus_nav PRIVATE raylib)

# 数学库（Linux / macOS 需要；Windows 的 MSVC 不需要）
if(NOT WIN32)
    target_link_libraries(campus_nav PRIVATE m)
endif()

# MSVC 下显式指定 UTF-8 源码与执行字符集，避免中文字符串乱码或解析错误
if(MSVC)
    target_compile_options(campus_nav PRIVATE /utf-8)
endif()

# ---- 运行资源与配套工具自动复制到输出目录 -----------------------------------
add_custom_command(TARGET campus_nav POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/campus_mapper.html"
            "$<TARGET_FILE_DIR:campus_nav>/campus_mapper.html"
    COMMENT "Copying campus_mapper.html next to the executable"
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets")
    add_custom_command(TARGET campus_nav POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/assets"
                "$<TARGET_FILE_DIR:campus_nav>/assets"
        COMMENT "Copying map assets next to the executable"
    )
endif()

# ---- 安装 --------------------------------------------------------------------
install(TARGETS campus_nav RUNTIME DESTINATION .)
install(FILES tools/campus_mapper.html DESTINATION .)
install(DIRECTORY assets DESTINATION .)
