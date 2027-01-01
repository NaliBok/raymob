cmake_minimum_required(VERSION 3.16)
project(nbapp_dedicated_server C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(nbapp_server server.c)
add_library(nbapp_net_client STATIC ../game/net_session.c)
target_include_directories(nbapp_net_client PUBLIC ../game)

if(WIN32)
    target_link_libraries(nbapp_server PRIVATE ws2_32)
    target_link_libraries(nbapp_net_client PUBLIC ws2_32)
else()
    target_link_libraries(nbapp_server PRIVATE m)
    target_link_libraries(nbapp_net_client PUBLIC m)
endif()

if(MSVC)
    target_compile_options(nbapp_server PRIVATE /W4)
    target_compile_options(nbapp_net_client PRIVATE /W4)
else()
    target_compile_options(nbapp_server PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(nbapp_net_client PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

if(NOT WIN32)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_executable(net_session_client_test net_session_client_test.c)
    target_link_libraries(net_session_client_test PRIVATE nbapp_net_client)
    target_compile_options(net_session_client_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
    enable_testing()
    add_test(NAME server_smoke_test
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/server_smoke_test.py
                $<TARGET_FILE:nbapp_server> $<TARGET_FILE:net_session_client_test>)
endif()
