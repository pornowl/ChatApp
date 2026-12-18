cmake_minimum_required(VERSION 3.21)
project(MyChat VERSION 0.1 LANGUAGES CXX)

option(BUILD_TESTING "Build unit tests" OFF)
if(BUILD_TESTING)
    enable_testing()
endif()

add_subdirectory(Client)
add_subdirectory(Server)
