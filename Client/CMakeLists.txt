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

include(ClientTransport.cmake)

add_library(ClientCore STATIC
    presenters/requestsender.h presenters/contactitems.h
    presenters/contactpresenter.h presenters/contactpresenter.cpp
    presenters/grouppresenter.h presenters/grouppresenter.cpp
    presenters/searchpresenter.h presenters/searchpresenter.cpp
    presenters/chatpresenter.h presenters/chatpresenter.cpp
    services/messagestatemachine.h
    services/messageservice.h services/messageservice.cpp
    services/messageretrymanager.h services/messageretrymanager.cpp
    presenters/loginpresenter.h presenters/loginpresenter.cpp
    factories/messagecontent.h factories/messagecontent.cpp
)
target_include_directories(ClientCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ClientCore PUBLIC ChatStorage)

# 对象库保留 qrc 自动注册，程序与界面测试共用编译后的控件和资源。
add_library(ClientUi OBJECT
    factories/messagewidgetfactory.h factories/messagewidgetfactory.cpp
    ui/profile/avatar.h ui/profile/avatar.cpp
    ui/chat/textbubble.h ui/chat/textbubble.cpp ui/chat/textbubble.ui
    ui/chat/filemessagewidget.h ui/chat/filemessagewidget.cpp
    ui/common/theme.h ui/common/theme.cpp
    icons/fileicon.h icons/fileicon.cpp
    icons/downloadicon.h icons/downloadicon.cpp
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
    icons/navicons.h icons/navicons.cpp
    ui/chat/chatcomposer.h ui/chat/chatcomposer.cpp
    ui/chat/chatnavigation.h ui/chat/chatnavigation.cpp
    ui/chat/conversationlist.h ui/chat/conversationlist.cpp
    ui/chat/messagetimeline.h ui/chat/messagetimeline.cpp
    ui/chat/searchpopup.h ui/chat/searchpopup.cpp
    ui/chat/transientscrollbar.h ui/chat/transientscrollbar.cpp
    ui/chat/chatitem.h ui/chat/chatitem.cpp ui/chat/chatitem.ui
    ui/windows/attachmentcontroller.h ui/windows/attachmentcontroller.cpp
    ui/windows/conversationcontroller.h ui/windows/conversationcontroller.cpp
    ui/chat/messagerenderer.h ui/chat/messagerenderer.cpp
    ui/windows/chatpage.h ui/windows/chatpage.cpp
    selfinfo.h
    icons/plusbutton.h icons/plusbutton.cpp
    ui/windows/mainwindow.ui
    ui/common/framelesswindow.h ui/common/framelesswindow.cpp
    ui/windows/detailpagecontroller.h ui/windows/detailpagecontroller.cpp
    ui/chat/connectionstatusbar.h ui/chat/connectionstatusbar.cpp
    ui/windows/loginwindow.h ui/windows/loginwindow.cpp ui/windows/loginwindow.ui
    resources.qrc
    ui/windows/mainwindow.h ui/windows/mainwindow.cpp
    ui/chat/contactspanel.h ui/chat/contactspanel.cpp
    ui/profile/userprofilepopup.h ui/profile/userprofilepopup.cpp
    ui/windows/detailwindow.h ui/windows/detailwindow.cpp
    ../Common/passwordhash.h
    ../Common/accountrules.h
    ../Common/group_rules.h
)

target_link_libraries(ClientUi PUBLIC ClientCore ClientTransport Qt6::Widgets)
if(WIN32)
    target_link_libraries(ClientUi PUBLIC dwmapi)
endif()

qt_add_executable(ChatClient
    main.cpp app.rc
)
target_link_libraries(ChatClient PRIVATE ClientUi)
set_target_properties(ChatClient PROPERTIES WIN32_EXECUTABLE TRUE)

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)

    function(add_client_test target library)
        string(TOLOWER "${target}" source)
        add_executable(${target} tests/${source}.cpp)
        target_link_libraries(${target} PRIVATE Qt6::Test ${library})
        target_include_directories(${target} PRIVATE store presenters services ui/chat)
        add_test(NAME ${target} COMMAND ${target} ${ARGN})
    endfunction()

    function(add_ui_test target)
        add_client_test(${target} ClientUi -platform offscreen)
        if(WIN32 AND IS_DIRECTORY "$ENV{SystemRoot}/Fonts")
            set_tests_properties(${target} PROPERTIES ENVIRONMENT "QT_QPA_FONTDIR=$ENV{SystemRoot}/Fonts")
        endif()
    endfunction()

    foreach(target IN ITEMS MainWindowTest ConversationControllerTest ReadProgressTest
            ClientDatabaseFailureTest ClientDeliveryTest AttachmentControllerTest
            ChatPageTest MessageRendererTest FramelessWindowTest PopupLifecycleTest BubbleMemoryTest)
        add_ui_test(${target})
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests")
    endforeach()
    if(WIN32)
        target_link_libraries(BubbleMemoryTest PRIVATE psapi)
    endif()
    set_target_properties(AttachmentControllerTest PROPERTIES AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/ui/windows")
    add_ui_test(UiComponentsTest)
    add_ui_test(RoundedSurfaceTest)
    if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
        set(scenario_tests ChatScenarioTest MessageReliabilityTest FileReliabilityTest
                           SocialConsistencyTest DesktopStabilityTest ConcurrentChatTest
                           DesktopRecoveryTest QuickSearchTest PendingGroupRequestTest)
        set(CHAT_SCENARIO_TESTS ${scenario_tests} PARENT_SCOPE)
        foreach(target IN LISTS scenario_tests)
            add_ui_test(${target})
            target_sources(${target} PRIVATE tests/chatscenariofixture.h)
            set_tests_properties(${target} PROPERTIES TIMEOUT 90 LABELS "integration")
        endforeach()
    endif()
    add_ui_test(MessageWidgetFactoryTest)

    add_client_test(LocalStoreTest ChatStorage)
    foreach(target IN ITEMS ContactPresenterTest GroupPresenterTest SearchPresenterTest
            LoginPresenterTest ChatPresenterTest MessageRetryTest MessageServiceTest)
        add_client_test(${target} ClientCore)
    endforeach()

    add_client_test(FileTransferTest ClientTransport)
    add_client_test(FileStreamingTest ClientTransport -platform offscreen)
    target_link_libraries(FileStreamingTest PRIVATE Qt6::Widgets)
    if(WIN32 AND IS_DIRECTORY "$ENV{SystemRoot}/Fonts")
        set_tests_properties(FileStreamingTest PROPERTIES ENVIRONMENT "QT_QPA_FONTDIR=$ENV{SystemRoot}/Fonts")
    endif()
endif()
