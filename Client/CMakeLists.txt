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
    app.rc
    mainwindow.h mainwindow.cpp mainwindow.ui
    selfinfo.h
    chatitem.h chatitem.cpp chatitem.ui
    contactspanel.h contactspanel.cpp
    elidedlabel.h elidedlabel.cpp
    textbubble.h textbubble.cpp textbubble.ui
    filemessagewidget.h filemessagewidget.cpp
    groupdetail.h groupdetail.cpp
    frienddetail.h frienddetail.cpp
    userprofilepopup.h userprofilepopup.cpp
    baseprofile.h baseprofile.cpp
    avatarbutton.h avatarbutton.cpp
    avatarcropdialog.h avatarcropdialog.cpp
    windowtitlebar.h windowtitlebar.cpp
    theme.h theme.cpp
    windoweffects.h windoweffects.cpp
    icons/cameraicon.h icons/cameraicon.cpp
    icons/editicon.h icons/editicon.cpp
    icons/navicons.h icons/navicons.cpp
    icons/plusbutton.h icons/plusbutton.cpp
    addfrienddialog.h addfrienddialog.cpp
    creategroupdialog.h creategroupdialog.cpp
    invitefriendsdialog.h invitefriendsdialog.cpp
    confirmdialog.h confirmdialog.cpp
    memberprofiledialog.h memberprofiledialog.cpp
    detailwindow.h detailwindow.cpp
    ../Common/passwordhash.h
    ../Common/accountrules.h
    ../Common/group_rules.h
    icons/fileicon.h icons/fileicon.cpp
    icons/downloadicon.h icons/downloadicon.cpp
)

target_link_libraries(ChatClient PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Sql
)

if(WIN32)
    target_link_libraries(ChatClient PRIVATE dwmapi)
endif()

set_target_properties(ChatClient PROPERTIES WIN32_EXECUTABLE TRUE)

target_include_directories(ChatClient PRIVATE ${CMAKE_SOURCE_DIR}/Common)