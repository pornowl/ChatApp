# 客户端和服务端联调测试复用同一份网络与传输实现。
include_guard(GLOBAL)
find_package(Qt6 6.4 REQUIRED COMPONENTS Gui Network)
add_library(ClientTransport STATIC
    ${CMAKE_CURRENT_LIST_DIR}/net/chatclient.h
    ${CMAKE_CURRENT_LIST_DIR}/net/chatclient.cpp
    ${CMAKE_CURRENT_LIST_DIR}/net/filechannel.h
    ${CMAKE_CURRENT_LIST_DIR}/net/filechannel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/services/filetransferservice.h
    ${CMAKE_CURRENT_LIST_DIR}/services/filetransferservice.cpp
    ${CMAKE_CURRENT_LIST_DIR}/services/filetransferworker.h
    ${CMAKE_CURRENT_LIST_DIR}/services/filetransferworker.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../Common/partialfile.h
)
target_include_directories(ClientTransport PUBLIC ${CMAKE_CURRENT_LIST_DIR}/../Common)
target_link_libraries(ClientTransport PUBLIC Qt6::Gui Qt6::Network)
