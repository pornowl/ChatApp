#pragma once

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <memory>

// 仅由文件线程使用。续传进度来自磁盘中已有的完整分片，不能以网络发送进度为准。
class PartialFile
{
public:
    static constexpr int ChunkBytes = 400 * 1024;
    static constexpr qint64 MaxBytes = 50LL * 1024 * 1024;

    static QString digest(QFile &file)
    {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!file.seek(0) || !hash.addData(&file) || file.error() != QFile::NoError)
            return {};
        return QString::fromLatin1(hash.result().toHex());
    }

    static bool validDigest(const QString &value)
    {
        return value.size() == 64 && QByteArray::fromHex(value.toLatin1()).toHex() == value.toLatin1();
    }

    bool open(const QString &target, const QString &identity, qint64 limit = MaxBytes)
    {
        m_target = target;
        const auto folder = QFileInfo(target).absolutePath() + "/.mychat-parts";
        if (!QDir().mkpath(folder))
            return false;
        const auto key = QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex();
        const auto path = folder + "/" + QString::fromLatin1(key) + ".part";
        m_lock = std::make_unique<QLockFile>(path + ".lock");
        if (!m_lock->tryLock(0))
            return false;
        m_file.setFileName(path);
        if (!m_file.open(QIODevice::ReadWrite))
            return false;
        const auto offset = qMin(m_file.size(), limit - 1) / ChunkBytes * ChunkBytes;
        return m_file.resize(offset) && m_file.seek(offset);
    }

    bool restart() { return m_file.resize(0) && m_file.seek(0); }
    qint64 position() const { return m_file.pos(); }

    bool append(const QByteArray &bytes)
    {
        return m_file.write(bytes) == bytes.size() && m_file.flush();
    }

    bool commit(const QString &expected)
    {
        if (!validDigest(expected) || digest(m_file) != expected)
        {
            discard();
            return false;
        }
        m_file.close();
        return m_file.rename(m_target);
    }

    void discard()
    {
        if (m_file.isOpen())
            m_file.remove();
    }

    static void prune(const QString &directory)
    {
        QDir parts(directory + "/.mychat-parts");
        const auto cutoff = QDateTime::currentDateTimeUtc().addDays(-7);
        for (const auto &entry : parts.entryInfoList({"*.part"}, QDir::Files | QDir::NoSymLinks))
        {
            if (entry.lastModified() >= cutoff)
                continue;
            QLockFile lock(entry.absoluteFilePath() + ".lock");
            if (lock.tryLock(0))
                QFile::remove(entry.absoluteFilePath());
        }
    }

private:
    QString m_target;
    std::unique_ptr<QLockFile> m_lock;
    QFile m_file;
};
