cmake_minimum_required(VERSION 3.21)
project(KeyFlip LANGUAGES C)

add_executable(KeyFlip main.c)
target_link_libraries(KeyFlip PRIVATE user32)

if(MSVC)
    target_compile_options(KeyFlip PRIVATE /utf-8)
endif()
