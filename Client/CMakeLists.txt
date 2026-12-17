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
    ui/profile/avatar.h ui/profile/avatar.cpp
    ui/chat/textbubble.h ui/chat/textbubble.cpp ui/chat/textbubble.ui
    ui/chat/filemessagewidget.h ui/chat/filemessagewidget.cpp
    ui/common/theme.h ui/common/theme.cpp
    icons/fileicon.h icons/fileicon.cpp
    icons/downloadicon.h icons/downloadicon.cpp
)

set(DIALOG_SOURCES
    icons/cameraicon.h icons/cameraicon.cpp
    icons/editicon.h icons/editicon.cpp
    ui/common/appdialog.h ui/common/appdialog.cpp
    ui/common/editablerow.h ui/common/editablerow.cpp
    ui/common/elidedlabel.h ui/common/elidedlabel.cpp
    ui/common/windoweffects.h ui/common/windoweffects.cpp
    ui/common/windowtitlebar.h ui/common/windowtitlebar.cpp
    ui/dialogs/addfrienddialog.h ui/dialogs/addfrienddialog.cpp
    ui/dialogs/avatarcropdialog.h ui/dialogs/avatarcropdialog.cpp
    ui/dialogs/confirmdialog.h ui/dialogs/confirmdialog.cpp
    ui/dialogs/creategroupdialog.h ui/dialogs/creategroupdialog.cpp
    ui/dialogs/invitefriendsdialog.h ui/dialogs/invitefriendsdialog.cpp
    ui/dialogs/memberprofiledialog.h ui/dialogs/memberprofiledialog.cpp
    ui/profile/avatarbutton.h ui/profile/avatarbutton.cpp
    ui/profile/avatarpicker.h ui/profile/avatarpicker.cpp
    ui/profile/baseprofile.h ui/profile/baseprofile.cpp
    ui/profile/detailscrollarea.h ui/profile/detailscrollarea.cpp
    ui/profile/frienddetail.h ui/profile/frienddetail.cpp
    ui/profile/groupdetail.h ui/profile/groupdetail.cpp
    ui/profile/profilecard.h ui/profile/profilecard.cpp
)

set(CHAT_COMPONENT_SOURCES
    icons/navicons.h icons/navicons.cpp
    ui/chat/chatcomposer.h ui/chat/chatcomposer.cpp
    ui/chat/chatnavigation.h ui/chat/chatnavigation.cpp
    ui/chat/conversationlist.h ui/chat/conversationlist.cpp
    ui/chat/messagetimeline.h ui/chat/messagetimeline.cpp
    ui/chat/searchpopup.h ui/chat/searchpopup.cpp
    ui/chat/transientscrollbar.h ui/chat/transientscrollbar.cpp
    ui/chat/chatitem.h ui/chat/chatitem.cpp ui/chat/chatitem.ui
)

set(FILE_TRANSFER_SOURCES
    services/filetransferservice.h services/filetransferservice.cpp
    services/filetransferworker.h services/filetransferworker.cpp
)

set(CHAT_PAGE_SOURCES
    ui/windows/attachmentcontroller.h ui/windows/attachmentcontroller.cpp
    ui/windows/conversationcontroller.h ui/windows/conversationcontroller.cpp
    ui/chat/messagerenderer.h ui/chat/messagerenderer.cpp
    ui/windows/chatpage.h ui/windows/chatpage.cpp
    ${CHAT_COMPONENT_SOURCES}
    ${MESSAGE_WIDGET_SOURCES}
    ${FILE_TRANSFER_SOURCES}
    presenters/chatpresenter.h presenters/chatpresenter.cpp
    services/messagestatemachine.h
    services/messageservice.h services/messageservice.cpp
    services/messageretrymanager.h services/messageretrymanager.cpp
    ${DIRECTORY_SOURCES}
    selfinfo.h
    icons/plusbutton.h icons/plusbutton.cpp
    ui/windows/mainwindow.ui
)

set(MAIN_WINDOW_SOURCES
    ${CHAT_PAGE_SOURCES}
    ui/common/framelesswindow.h ui/common/framelesswindow.cpp
    ui/windows/detailpagecontroller.h ui/windows/detailpagecontroller.cpp
    ui/chat/connectionstatusbar.h ui/chat/connectionstatusbar.cpp
    ${DIALOG_SOURCES}
    net/chatclient.h net/chatclient.cpp
    net/filechannel.h net/filechannel.cpp
    resources.qrc
    ui/windows/mainwindow.h ui/windows/mainwindow.cpp
    ui/chat/contactspanel.h ui/chat/contactspanel.cpp
    ui/profile/userprofilepopup.h ui/profile/userprofilepopup.cpp
    ui/windows/detailwindow.h ui/windows/detailwindow.cpp
    ../Common/passwordhash.h
    ../Common/accountrules.h
    ../Common/group_rules.h
)

qt_add_executable(ChatClient
    main.cpp app.rc
    ui/windows/loginwindow.h ui/windows/loginwindow.cpp ui/windows/loginwindow.ui
    presenters/loginpresenter.h presenters/loginpresenter.cpp
    ${MAIN_WINDOW_SOURCES}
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

target_include_directories(ChatClient PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/Common)

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)

    function(add_window_test target source)
        add_executable(${target} ${source} ${ARGN})
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests")
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
        target_link_libraries(${target} PRIVATE Qt6::Test Qt6::Widgets Qt6::Network ChatStorage)
        if(WIN32)
            target_link_libraries(${target} PRIVATE dwmapi)
        endif()
        add_test(NAME ${target} COMMAND ${target} -platform offscreen)
    endfunction()

    add_window_test(MainWindowTest tests/mainwindowtest.cpp ${MAIN_WINDOW_SOURCES})
    add_window_test(ConversationControllerTest tests/conversationcontrollertest.cpp ${MAIN_WINDOW_SOURCES})
    add_window_test(ReadProgressTest tests/readprogresstest.cpp ${MAIN_WINDOW_SOURCES})
    add_window_test(ClientDatabaseFailureTest tests/clientdatabasefailuretest.cpp ${CHAT_PAGE_SOURCES})
    add_window_test(ClientDeliveryTest tests/clientdeliverytest.cpp ${CHAT_PAGE_SOURCES})
    add_window_test(AttachmentControllerTest tests/attachmentcontrollertest.cpp ${CHAT_PAGE_SOURCES})
    set_target_properties(AttachmentControllerTest PROPERTIES AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/ui/windows")
    add_window_test(ChatPageTest tests/chatpagetest.cpp ${MAIN_WINDOW_SOURCES})
    add_window_test(MessageRendererTest tests/messagerenderertest.cpp
        ui/chat/messagerenderer.h ui/chat/messagerenderer.cpp
        ui/chat/messagetimeline.h ui/chat/messagetimeline.cpp
        ui/chat/transientscrollbar.h ui/chat/transientscrollbar.cpp
        ${MESSAGE_WIDGET_SOURCES} ${DIRECTORY_SOURCES})
    add_window_test(FramelessWindowTest tests/framelesswindowtest.cpp
        ui/common/framelesswindow.h ui/common/framelesswindow.cpp
        ui/common/windowtitlebar.h ui/common/windowtitlebar.cpp
        ui/common/windoweffects.h ui/common/windoweffects.cpp
        ui/common/theme.h ui/common/theme.cpp
        ui/chat/connectionstatusbar.h ui/chat/connectionstatusbar.cpp)

    add_executable(UiComponentsTest tests/uicomponentstest.cpp ${DIALOG_SOURCES}
        net/chatclient.h net/chatclient.cpp
        ui/profile/avatar.h ui/profile/avatar.cpp
        ui/common/theme.h ui/common/theme.cpp)
    target_include_directories(UiComponentsTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/Common)
    target_link_libraries(UiComponentsTest PRIVATE Qt6::Test Qt6::Widgets Qt6::Network)
    if(WIN32)
        target_link_libraries(UiComponentsTest PRIVATE dwmapi)
    endif()
    add_test(NAME UiComponentsTest COMMAND UiComponentsTest -platform offscreen)

    if(WIN32 AND IS_DIRECTORY "$ENV{SystemRoot}/Fonts")
        set_tests_properties(UiComponentsTest MainWindowTest ChatPageTest FramelessWindowTest MessageRendererTest ConversationControllerTest AttachmentControllerTest ClientDeliveryTest ClientDatabaseFailureTest ReadProgressTest PROPERTIES ENVIRONMENT "QT_QPA_FONTDIR=$ENV{SystemRoot}/Fonts")
    endif()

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
    target_include_directories(MessageWidgetFactoryTest PRIVATE ui/chat ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(MessageWidgetFactoryTest PRIVATE Qt6::Test Qt6::Widgets)
    add_test(NAME MessageWidgetFactoryTest COMMAND MessageWidgetFactoryTest -platform offscreen)


    add_executable(MessageRetryTest
        tests/messageretrytest.cpp
        services/messageretrymanager.h services/messageretrymanager.cpp
    )
    target_include_directories(MessageRetryTest PRIVATE ${CMAKE_SOURCE_DIR}/Common services)
    target_link_libraries(MessageRetryTest PRIVATE Qt6::Test)
    add_test(NAME MessageRetryTest COMMAND MessageRetryTest)

    add_executable(FileStreamingTest tests/filestreamingtest.cpp ${FILE_TRANSFER_SOURCES})
    target_include_directories(FileStreamingTest PRIVATE ${CMAKE_SOURCE_DIR}/Common services)
    target_link_libraries(FileStreamingTest PRIVATE Qt6::Test Qt6::Widgets)
    add_test(NAME FileStreamingTest COMMAND FileStreamingTest -platform offscreen)
    if(WIN32 AND IS_DIRECTORY "$ENV{SystemRoot}/Fonts")
        set_tests_properties(FileStreamingTest PROPERTIES ENVIRONMENT "QT_QPA_FONTDIR=$ENV{SystemRoot}/Fonts")
    endif()

    add_executable(FileTransferTest
        tests/filetransfertest.cpp
        ${FILE_TRANSFER_SOURCES}
    )
    target_include_directories(FileTransferTest PRIVATE ${CMAKE_SOURCE_DIR}/Common services)
    target_link_libraries(FileTransferTest PRIVATE Qt6::Test Qt6::Gui)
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
