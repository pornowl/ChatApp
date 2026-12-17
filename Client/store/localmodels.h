#pragma once

#include <QList>
#include <QString>

// 本地的一条消息
struct LocalMessage
{
    qint64  local_id = 0;
    qint64  server_id = 0;      // 0 = 自己发的、还没拿到服务端 id
    bool    is_self = false;
    QString body;
    qint64  ts = 0;
    QString request_id;         // 自己发的消息：用来认领服务端回执
    int     state = 0;          // 0=发送中 1=已发送 2=已送达 3=已读
    QString sender_name;        // 群消息里显示"谁发的"
    qint64  sender_id = 0;      // 群消息发送者 user_id
    QString sender_avatar;      // 群消息发送者头像
    int     kind = 0;           // 0=文本 1=图片（body 是 base64） 2=文件
    QString file_id;            // 文件消息对应的服务端文件 id
    bool    file_downloaded = false;
    QString file_path;          // 下载到 Download 目录后的完整路径
};

// 本地聊天记录搜索结果（一条命中的消息）
struct LocalSearchResult
{
    qint64  local_id = 0;
    int     peer_type = 0;      // 0 = 好友，1 = 群聊
    qint64  peer_id = 0;
    QString body;
    qint64  ts = 0;
    int     kind = 0;
    QString peer_name;          // conversations 里记录的会话名，仅作兜底
};

// 本地的一条会话（用于启动时重建 listChats）
struct LocalConversation
{
    int     peer_type = 0;      // 0 = 好友（和 MainWindow::ContactType 对应）
    qint64  peer_id = 0;
    QString peer_name;
    QString last_text;
    qint64  last_time = 0;
    int unread_count = 0;
    qint64 last_read_local_id = 0; // 本会话已读入站消息中最大的本地 ID
};
