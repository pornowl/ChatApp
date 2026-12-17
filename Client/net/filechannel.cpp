#include "filechannel.h"

#include <utility>

using Type = Protocol::MessageType;

FileChannel::FileChannel(ChatClient *chat, QObject *parent)
    : QObject(parent), m_chat(chat)
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, &FileChannel::reset);
    connect(chat, &ChatClient::messageReceived, this, &FileChannel::acceptTicket);
    connect(chat, &QSslSocket::disconnected, this, &FileChannel::reset);
    connect(chat, &ChatClient::sessionRestored, this, &FileChannel::retryAvailable);
    connect(chat, &QObject::destroyed, this, &FileChannel::reset);
}

QString FileChannel::send(Type type, const QJsonObject &data)
{
    if (!Protocol::isFileRequest(type) || !m_chat || !m_chat->isEncrypted())
        return {};
    if (ready())
        return m_file->sendMessage(type, data);
    if (type == Type::File_upload_chunk)
        return {};
    if (m_state == State::Idle)
    {
        m_request = m_chat->sendMessage(Type::File_channel_ticket, {});
        if (m_request.isEmpty())
            return {};
        m_state = State::Ticket;
        m_timeout.start(15000);
    }
    const auto request = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_pending.append({type, request, data});
    return request;
}

void FileChannel::acceptTicket(const Protocol::MessageData &message)
{
    if (m_state != State::Ticket || message.type != Type::File_channel_ticket
        || message.request_id != m_request)
        return;
    if (message.data.value("ticket").toString().isEmpty() || message.data.value("uid").toInteger() <= 0)
        return reset();

    m_state = State::Connecting;
    m_file = new ChatClient(this);
    connect(m_file, &QSslSocket::disconnected, this, &FileChannel::reset);
    connect(m_file, &QSslSocket::errorOccurred, this, &FileChannel::reset);
    connect(m_file, &ChatClient::messageReceived, this, &FileChannel::receive);
    connect(m_file, &QSslSocket::encrypted, this, [this, grant = message.data] {
        if (m_state != State::Connecting)
            return;
        m_state = State::Binding;
        m_request = m_file->sendMessage(Type::File_channel_bind, grant);
        if (m_request.isEmpty())
            reset();
    });
    m_file->connectToEndpoint(m_chat->serverHost(), m_chat->serverPort());
}

void FileChannel::receive(const Protocol::MessageData &message)
{
    if (m_state == State::Binding)
    {
        if (message.type != Type::File_channel_bind || message.request_id != m_request
            || !message.data.value("ok").toBool())
            return reset();

        m_timeout.stop();
        m_request.clear();
        m_state = State::Ready;
        m_file->setTransferReadPaused(m_paused);
        const auto pending = std::exchange(m_pending, {});
        for (const auto &job : pending)
        {
            if (!ready() || m_file->sendMessage(job.type, job.data, job.request_id).isEmpty())
                return reset();
        }
        return;
    }

    if (ready() && (message.type == Type::File_upload_begin_result || message.type == Type::File_upload_result
                    || message.type == Type::File_download_chunk || message.type == Type::Operation_result))
        emit messageReceived(message);
}

qint64 FileChannel::pendingBytes() const
{
    return ready() ? m_file->bytesToWrite() + m_file->encryptedBytesToWrite() : 0;
}

void FileChannel::setReadPaused(bool paused)
{
    m_paused = paused;
    if (ready())
        m_file->setTransferReadPaused(paused);
}

void FileChannel::reset()
{
    m_state = State::Idle;
    m_timeout.stop();
    m_pending.clear();
    m_request.clear();
    if (auto *socket = std::exchange(m_file, nullptr))
    {
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
    if (m_chat && m_chat->sessionReady())
    {
        QTimer::singleShot(500, this, [this] {
            if (m_chat && m_chat->sessionReady())
                emit retryAvailable();
        });
    }
    emit interrupted();
}
