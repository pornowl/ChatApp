cmake_minimum_required(VERSION 3.21)
project(ChatClient LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qt 三件套自动处理：
#   AUTOMOC —— 头文件里的 Q_OBJECT 类自动跑 moc（信号槽必需）
#   AUTOUIC —— .ui 文件自动编译成 ui_xxx.h
#   AUTORCC —— .qrc 资源文件自动编译
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# Network 给 QSslSocket（TLS）用；SQL 给本地消息库用
find_package(Qt6 6.4 COMPONENTS Core Gui Widgets Network Sql REQUIRED)

# 源文件明确列出，不用 GLOB——每次新建文件在这里加一行，
# CMake 检测到 CMakeLists.txt 变化会自动重新配置，Qt Creator/VSCode 都会刷新
qt_add_executable(ChatClient
    main.cpp
    loginwindow.h loginwindow.cpp loginwindow.ui
    net/chatclient.h net/chatclient.cpp
    store/localstore.h store/localstore.cpp
    avatar.h avatar.cpp
    resources.qrc
    mainwindow.h mainwindow.cpp mainwindow.ui
    selfinfo.h
    chatitem.h chatitem.cpp chatitem.ui
    textbubble.h textbubble.cpp textbubble.ui
    groupdetail.h groupdetail.cpp
    frienddetail.h frienddetail.cpp
    ../Common/passwordhash.h

    # ---- 以后逐步添加（按学习路线）----
    # net/tcpclient.h      net/tcpclient.cpp        # Step1 协议层
    # app/logging.h        app/logging.cpp
    # app/logging.ui                                # Step2 登录窗口
    # app/mainwindow.h     app/mainwindow.cpp
    # app/mainwindow.ui                             # Step3 主窗口
    # res/icons.qrc                                 # Step6 图标资源
)

target_link_libraries(ChatClient PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Sql
)

# 学习阶段保留控制台窗口：qDebug() 输出直接可见，调试协议最方便。
# 以后要发布“双击运行不弹黑框”的版本时，取消下面注释重新配置即可：
set_target_properties(ChatClient PROPERTIES WIN32_EXECUTABLE TRUE)

target_include_directories(ChatClient PRIVATE ${CMAKE_SOURCE_DIR}/Common)