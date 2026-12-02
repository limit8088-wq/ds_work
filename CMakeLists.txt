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
# 不编译 raylib 自带示例
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(raylib)

# ---- 主程序 -----------------------------------------------------------------
add_executable(campus_nav campus_nav.c)

# raygui.h 与 campus_nav.c 在同一目录
target_include_directories(campus_nav PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(campus_nav PRIVATE raylib)

# 数学库（Linux / macOS 需要；Windows 的 MSVC 不需要）
if(NOT WIN32)
    target_link_libraries(campus_nav PRIVATE m)
endif()

# raylib 在 Linux 下默认链接 X11/OpenAL 等系统库，由其 CMake 自行处理；
# 若系统缺失依赖，Linux 需先装：libgl1-mesa-dev libx11-dev libxrandr-dev
# libxi-dev libxcursor-dev libxinerama-dev libasound2-dev

# ---- 配套制图工具 ------------------------------------------------------------
# campus_mapper.html 是浏览器端路网制图工具（Leaflet + 高德/OSM 底图），
# 构建时复制到可执行文件同级目录，方便一起分发。
add_custom_command(TARGET campus_nav POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/campus_mapper.html
            $<TARGET_FILE_DIR:campus_nav>/campus_mapper.html
    COMMENT "Copying campus_mapper.html next to the executable"
)

# ---- 安装 --------------------------------------------------------------------
install(TARGETS campus_nav RUNTIME DESTINATION .)
install(FILES campus_mapper.html DESTINATION .)
