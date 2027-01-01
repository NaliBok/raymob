cmake_minimum_required(VERSION 3.16)
project(nbapp_dedicated_server C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(nbapp_server server.c)
if(WIN32)
    target_link_libraries(nbapp_server PRIVATE ws2_32)
else()
    target_link_libraries(nbapp_server PRIVATE m)
endif()

if(MSVC)
    target_compile_options(nbapp_server PRIVATE /W4)
else()
    target_compile_options(nbapp_server PRIVATE -Wall -Wextra -Wpedantic)
endif()
