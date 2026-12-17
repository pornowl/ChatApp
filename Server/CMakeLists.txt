cmake_minimum_required(VERSION 3.21)
project(ChatServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Network Sql)

add_library(ServerStorage STATIC
    serverdatabase.h serverdatabase.cpp
    database/schemamigration.h database/schemamigration.cpp
    repositories/messageinsert.h repositories/messageinsert.cpp
    repositories/sqlhelpers.h
    repositories/userrepository.h repositories/userrepository.cpp
    repositories/friendrepository.h repositories/friendrepository.cpp
    repositories/filerepository.h repositories/filerepository.cpp
    repositories/grouprepository.h repositories/grouprepository.cpp
    repositories/groupmessagerepository.h repositories/groupmessagerepository.cpp
    logger.h logger.cpp
    servermetrics.h servermetrics.cpp
    tokens.h tokens.cpp
    messagestore.h messagestore.cpp
)
target_include_directories(ServerStorage PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../Common)
target_link_libraries(ServerStorage PUBLIC Qt6::Core Qt6::Network Qt6::Sql)

add_library(ChatServices STATIC
    sessiongateway.h messagestream.h requestdispatcher.h
    services/serverservices.h services/messagewriteerror.h
    services/authservice.h services/authservice.cpp
    services/friendservice.h services/friendservice.cpp
    services/messageservice.h services/messageservice.cpp
    services/groupservice.h services/groupservice.cpp services/groupservice_admin.cpp
    services/profileservice.h services/profileservice.cpp
    services/fileservice.h services/fileservice.cpp
    services/filechannelservice.h services/filechannelservice.cpp
    ratelimiter.h ratelimiter.cpp
    fileioworker.h fileioworker.cpp
)
target_link_libraries(ChatServices PUBLIC ServerStorage)

qt_add_executable(ChatServer main.cpp chatserver.h chatserver.cpp)
target_link_libraries(ChatServer PRIVATE ChatServices)

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(RequestDispatcherTest tests/requestdispatchertest.cpp)
    target_include_directories(RequestDispatcherTest PRIVATE . ../Common)
    target_link_libraries(RequestDispatcherTest PRIVATE Qt6::Test Qt6::Network)
    add_test(NAME RequestDispatcherTest COMMAND RequestDispatcherTest)

    add_executable(ServerDatabaseTest tests/serverdatabasetest.cpp)
    target_link_libraries(ServerDatabaseTest PRIVATE ServerStorage Qt6::Test)
    add_test(NAME ServerDatabaseTest COMMAND ServerDatabaseTest)

    add_executable(ChatServicesTest tests/chatservicestest.cpp)
    target_link_libraries(ChatServicesTest PRIVATE ChatServices Qt6::Test)
    add_test(NAME ChatServicesTest COMMAND ChatServicesTest)

    foreach(target IN ITEMS MessageIdempotencyTest GroupMessageIdempotencyTest ServerDeliveryTest ServerDatabaseFailureTest ServerFileStreamingTest)
        string(TOLOWER "${target}" source)
        add_executable(${target} tests/${source}.cpp tests/idempotencyfixture.h)
        target_link_libraries(${target} PRIVATE ChatServices Qt6::Test)
        add_test(NAME ${target} COMMAND ${target})
    endforeach()

    find_package(Qt6 REQUIRED COMPONENTS Gui)
    set(CLIENT_TRANSFER_SOURCES
        ../Client/services/filetransferservice.h ../Client/services/filetransferservice.cpp
        ../Client/services/filetransferworker.h ../Client/services/filetransferworker.cpp)
    add_executable(FileResumeTest tests/fileresumetest.cpp ${CLIENT_TRANSFER_SOURCES})
    target_include_directories(FileResumeTest PRIVATE ../Client/services)
    target_link_libraries(FileResumeTest PRIVATE ChatServices Qt6::Test Qt6::Gui)
    add_test(NAME FileResumeTest COMMAND FileResumeTest)

    add_executable(FileChannelTest tests/filechanneltest.cpp chatserver.h chatserver.cpp ${CLIENT_TRANSFER_SOURCES}
        ../Client/net/chatclient.h ../Client/net/chatclient.cpp
        ../Client/net/filechannel.h ../Client/net/filechannel.cpp)
    target_include_directories(FileChannelTest PRIVATE ../Client/net ../Client/services)
    target_link_libraries(FileChannelTest PRIVATE ChatServices Qt6::Test Qt6::Gui)
    set_target_properties(FileChannelTest PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests")
    add_test(NAME FileChannelTest COMMAND FileChannelTest)

    add_executable(ServerRepositoryTest tests/serverrepositorytest.cpp)
    target_link_libraries(ServerRepositoryTest PRIVATE ServerStorage Qt6::Test)
    add_test(NAME ServerRepositoryTest COMMAND ServerRepositoryTest)
endif()
