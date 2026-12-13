cmake_minimum_required(VERSION 3.10)
project(tiny-comm LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(COMM_REG_MODE "EXPLICIT" CACHE STRING "Module registration mode: EXPLICIT or STATIC_AUTO")
set_property(CACHE COMM_REG_MODE PROPERTY STRINGS EXPLICIT STATIC_AUTO)

set(COMM_LOOP_MODE "REACTOR" CACHE STRING "Event loop mode: REACTOR, REACTOR_POLL, or QUEUE")
set_property(CACHE COMM_LOOP_MODE PROPERTY STRINGS REACTOR REACTOR_POLL QUEUE)

if(NOT COMM_REG_MODE STREQUAL "EXPLICIT" AND NOT COMM_REG_MODE STREQUAL "STATIC_AUTO")
    message(FATAL_ERROR "Invalid COMM_REG_MODE='${COMM_REG_MODE}'. Expected EXPLICIT or STATIC_AUTO.")
endif()

if(NOT COMM_LOOP_MODE STREQUAL "REACTOR" AND NOT COMM_LOOP_MODE STREQUAL "REACTOR_POLL" AND NOT COMM_LOOP_MODE STREQUAL "QUEUE")
    message(FATAL_ERROR "Invalid COMM_LOOP_MODE='${COMM_LOOP_MODE}'. Expected REACTOR, REACTOR_POLL, or QUEUE.")
endif()

message(STATUS "arch/tiny_comm config: COMM_REG_MODE=${COMM_REG_MODE}, COMM_LOOP_MODE=${COMM_LOOP_MODE}")

find_package(Threads REQUIRED)

if(COMM_LOOP_MODE STREQUAL "QUEUE")
    set(COMM_LOOP_SRC src/core/queue_loop.cpp)
elseif(COMM_LOOP_MODE STREQUAL "REACTOR_POLL")
    set(COMM_LOOP_SRC src/core/reactor_poll_loop.cpp)
else()
    set(COMM_LOOP_SRC src/core/reactor_loop.cpp)
endif()

add_library(comm_core STATIC
    ${COMM_LOOP_SRC}
    src/core/registry.cpp
    src/core/application.cpp
    src/bus/message_bus.cpp
    src/transport/loopback_transport.cpp
    src/api/comm_c_api.cpp
)

target_include_directories(comm_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(comm_core PUBLIC Threads::Threads)

if(COMM_REG_MODE STREQUAL "STATIC_AUTO")
    target_compile_definitions(comm_core PUBLIC COMM_REG_MODE_STATIC_AUTO=1)
else()
    target_compile_definitions(comm_core PUBLIC COMM_REG_MODE_EXPLICIT=1)
endif()

if(COMM_LOOP_MODE STREQUAL "QUEUE")
    target_compile_definitions(comm_core PUBLIC COMM_LOOP_MODE_QUEUE=1)
elseif(COMM_LOOP_MODE STREQUAL "REACTOR_POLL")
    target_compile_definitions(comm_core PUBLIC COMM_LOOP_MODE_REACTOR_POLL=1)
else()
    target_compile_definitions(comm_core PUBLIC COMM_LOOP_MODE_REACTOR=1)
endif()

# Shared module sources compiled directly into executables to avoid static archive pruning in STATIC_AUTO mode
set(COMM_MODULE_SOURCES
    src/modules/echo_module.cpp
    src/modules/heartbeat_module.cpp
    src/modules/module_register.cpp
)

add_executable(comm_demo
    src/demo_main.cpp
    ${COMM_MODULE_SOURCES}
)
target_link_libraries(comm_demo PRIVATE comm_core)

enable_testing()

add_executable(test_comm
    test/test_comm.cpp
    ${COMM_MODULE_SOURCES}
)
target_link_libraries(test_comm PRIVATE comm_core)

add_executable(test_comm_c_api
    test/test_c_api.c
)
target_link_libraries(test_comm_c_api PRIVATE comm_core)
set_target_properties(test_comm_c_api PROPERTIES LINKER_LANGUAGE CXX)

add_test(NAME tiny_comm_unit COMMAND test_comm)
add_test(NAME tiny_comm_c_api COMMAND test_comm_c_api)
add_test(NAME tiny_comm_demo COMMAND comm_demo)

set_tests_properties(tiny_comm_unit tiny_comm_c_api tiny_comm_demo PROPERTIES TIMEOUT 15)
