cmake_minimum_required(VERSION 3.21)
project(ChatServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)

# 服务端只要 Core + Network——没有 Gui/Widgets（无界面程序）
# 以后接数据库时再把 Sql 加进 COMPONENTS
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Network Sql)

qt_add_executable(ChatServer
    main.cpp
    chatserver.h chatserver.cpp
    chatserver_auth.cpp
    chatserver_friend.cpp
    chatserver_group.cpp
    chatserver_group_admin.cpp
    chatserver_profile.cpp
    chatserver_file.cpp
    logger.h logger.cpp
    ratelimiter.h ratelimiter.cpp
    servermetrics.h servermetrics.cpp
    tokens.h tokens.cpp
    fileioworker.h fileioworker.cpp
    messagestore.h messagestore.cpp
    ../Common/protocol.h
    ../Common/passwordhash.h
    ../Common/accountrules.h
    ../Common/group_rules.h
    # ---- 逐步添加（服务端路线）----
    # chatserver.h     chatserver.cpp      # Step1: 监听 + accept，每连接一个 socket
    # clientsession.h  clientsession.cpp   # Step2: 每连接会话（粘包切包 + 命令分发）
)

target_link_libraries(ChatServer PRIVATE
    Qt6::Core
    Qt6::Network
    Qt6::Sql
)

target_include_directories(ChatServer PRIVATE ${CMAKE_SOURCE_DIR}/Common)
# 注意：这里故意不设 WIN32_EXECUTABLE——保留控制台，qInfo/qDebug 日志直接可见。
# "后台运行"是操作系统的启动方式问题（见 main.cpp 里的注释），
# 不是编译选项——隐藏控制台只会让你失去日志。
