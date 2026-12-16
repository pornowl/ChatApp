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
add_library(ChatStorage STATIC
    store/localstore.h store/localstore.cpp
    store/localdatabase.h store/localdatabase.cpp
    store/localmodels.h store/sqltransaction.h
    store/messagerepository.h store/messagerepository.cpp
    store/conversationrepository.h store/conversationrepository.cpp
    store/friendrepository.h store/friendrepository.cpp
    store/grouprepository.h store/grouprepository.cpp
)
target_include_directories(ChatStorage PUBLIC ${CMAKE_SOURCE_DIR}/Common)
target_link_libraries(ChatStorage PUBLIC Qt6::Sql)

set(DIRECTORY_SOURCES
    presenters/requestsender.h presenters/contactitems.h
    presenters/contactpresenter.h presenters/contactpresenter.cpp
    presenters/grouppresenter.h presenters/grouppresenter.cpp
    presenters/searchpresenter.h presenters/searchpresenter.cpp
)

set(MESSAGE_WIDGET_SOURCES
    factories/messagecontent.h factories/messagecontent.cpp
    factories/messagewidgetfactory.h factories/messagewidgetfactory.cpp
    avatar.h avatar.cpp
    textbubble.h textbubble.cpp textbubble.ui
    filemessagewidget.h filemessagewidget.cpp
    theme.h theme.cpp
    icons/fileicon.h icons/fileicon.cpp
    icons/downloadicon.h icons/downloadicon.cpp
)

qt_add_executable(ChatClient
    ${MESSAGE_WIDGET_SOURCES}
    main.cpp
    loginwindow.h loginwindow.cpp loginwindow.ui
    services/filetransferservice.h services/filetransferservice.cpp
    presenters/chatpresenter.h presenters/chatpresenter.cpp
    services/messageservice.h services/messageservice.cpp
    services/messageretrymanager.h services/messageretrymanager.cpp
    net/chatclient.h net/chatclient.cpp
    ${DIRECTORY_SOURCES}
    presenters/loginpresenter.h presenters/loginpresenter.cpp
    resources.qrc
    app.rc
    mainwindow.h mainwindow.cpp mainwindow.ui
    selfinfo.h
    chatitem.h chatitem.cpp chatitem.ui
    contactspanel.h contactspanel.cpp
    elidedlabel.h elidedlabel.cpp
    groupdetail.h groupdetail.cpp
    frienddetail.h frienddetail.cpp
    userprofilepopup.h userprofilepopup.cpp
    baseprofile.h baseprofile.cpp
    avatarbutton.h avatarbutton.cpp
    avatarcropdialog.h avatarcropdialog.cpp
    windowtitlebar.h windowtitlebar.cpp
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
)

target_link_libraries(ChatClient PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    ChatStorage
)

if(WIN32)
    target_link_libraries(ChatClient PRIVATE dwmapi)
endif()

set_target_properties(ChatClient PROPERTIES WIN32_EXECUTABLE TRUE)

target_include_directories(ChatClient PRIVATE ${CMAKE_SOURCE_DIR}/Common)

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)

    add_executable(LocalStoreTest tests/localstoretest.cpp)
    target_include_directories(LocalStoreTest PRIVATE store)
    target_link_libraries(LocalStoreTest PRIVATE Qt6::Test ChatStorage)
    add_test(NAME LocalStoreTest COMMAND LocalStoreTest)

    add_library(PresenterTestSupport STATIC
        ${DIRECTORY_SOURCES}
        factories/messagecontent.h factories/messagecontent.cpp
        presenters/loginpresenter.h presenters/loginpresenter.cpp
    )
    target_include_directories(PresenterTestSupport PUBLIC ${CMAKE_SOURCE_DIR}/Common presenters)
    target_link_libraries(PresenterTestSupport PUBLIC ChatStorage)
    foreach(module IN ITEMS Contact Group Search Login)
        string(TOLOWER "${module}" source)
        add_executable(${module}PresenterTest tests/${source}presentertest.cpp)
        target_link_libraries(${module}PresenterTest PRIVATE Qt6::Test PresenterTestSupport)
        add_test(NAME ${module}PresenterTest COMMAND ${module}PresenterTest)
    endforeach()

    add_executable(MessageWidgetFactoryTest tests/messagewidgetfactorytest.cpp ${MESSAGE_WIDGET_SOURCES})
    target_include_directories(MessageWidgetFactoryTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(MessageWidgetFactoryTest PRIVATE Qt6::Test Qt6::Widgets)
    add_test(NAME MessageWidgetFactoryTest COMMAND MessageWidgetFactoryTest -platform offscreen)


    add_executable(MessageRetryTest
        tests/messageretrytest.cpp
        services/messageretrymanager.h services/messageretrymanager.cpp
    )
    target_include_directories(MessageRetryTest PRIVATE ${CMAKE_SOURCE_DIR}/Common services)
    target_link_libraries(MessageRetryTest PRIVATE Qt6::Test)
    add_test(NAME MessageRetryTest COMMAND MessageRetryTest)

    add_executable(FileTransferTest
        tests/filetransfertest.cpp
        services/filetransferservice.h services/filetransferservice.cpp
    )
    target_include_directories(FileTransferTest PRIVATE ${CMAKE_SOURCE_DIR}/Common services)
    target_link_libraries(FileTransferTest PRIVATE Qt6::Test)
    add_test(NAME FileTransferTest COMMAND FileTransferTest)

    add_executable(MessageServiceTest
        tests/messageservicetest.cpp
        services/messageservice.h services/messageservice.cpp
        services/messageretrymanager.h services/messageretrymanager.cpp
    )
    target_include_directories(MessageServiceTest PRIVATE ${CMAKE_SOURCE_DIR}/Common services)
    target_link_libraries(MessageServiceTest PRIVATE Qt6::Test ChatStorage)
    add_test(NAME MessageServiceTest COMMAND MessageServiceTest)

    add_executable(ChatPresenterTest
        tests/chatpresentertest.cpp
        presenters/chatpresenter.h presenters/chatpresenter.cpp
        services/messageservice.h services/messageservice.cpp
        services/messageretrymanager.h services/messageretrymanager.cpp
    )
    target_include_directories(ChatPresenterTest PRIVATE ${CMAKE_SOURCE_DIR}/Common presenters)
    target_link_libraries(ChatPresenterTest PRIVATE Qt6::Test ChatStorage)
    add_test(NAME ChatPresenterTest COMMAND ChatPresenterTest)
endif()
