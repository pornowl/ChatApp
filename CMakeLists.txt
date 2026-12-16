cmake_minimum_required(VERSION 3.21)
project(MyChat VERSION 0.1 LANGUAGES CXX)

# 仓库入口：Qt Creator 和 VSCode 都打开根目录的这个文件
# （Qt Creator: File → Open File or Project 选它；VSCode: 打开本文件夹即可自动识别）
option(BUILD_TESTING "Build unit tests" OFF)
if(BUILD_TESTING)
    enable_testing()
endif()

add_subdirectory(Client)
add_subdirectory(Server)
