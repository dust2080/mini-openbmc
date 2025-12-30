cmake_minimum_required(VERSION 3.16)
project(bmc_daemon)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Boost REQUIRED COMPONENTS system)

add_executable(bmc_daemon bmc_daemon.cpp)

target_include_directories(bmc_daemon PRIVATE ${Boost_INCLUDE_DIRS})
target_link_libraries(bmc_daemon ${Boost_LIBRARIES} pthread)
