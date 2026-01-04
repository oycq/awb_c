cmake_minimum_required(VERSION 3.14)

# 项目信息
project(awb_c C)

# C 标准
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED True)

# 源文件
set(AWB_SRC
    main.c
    awb.c
    awb_read_config.c
    cJSON.c
)

set(AWB_INC
    awb.h
    awb_read_config.h
    cJSON.h
)

# 生成 dll/so
add_library(awb_c SHARED ${AWB_SRC} ${AWB_INC})
target_include_directories(awb_c PRIVATE ${CMAKE_CURRENT_LIST_DIR})

# 编译选项
if(MSVC)
    target_compile_options(awb_c PRIVATE /W0)
else()
    target_compile_options(awb_c PRIVATE -O3)
endif()

# 把输出放到 c/Release 或 c/Debug 里.
get_filename_component(OUT_DIR "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
set_target_properties(awb_c PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${OUT_DIR}/$<CONFIG>"
    LIBRARY_OUTPUT_DIRECTORY "${OUT_DIR}/$<CONFIG>"
    ARCHIVE_OUTPUT_DIRECTORY "${OUT_DIR}/$<CONFIG>"
)


