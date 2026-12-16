#include "filemessagewidget.h"
#include "icons/downloadicon.h"
#include "ui/common/theme.h"

#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace {

FileType fileTypeForName(const QString &name)
{
    const QString suffix = QFileInfo(name).suffix().toLower();
    if (suffix == QStringLiteral("pdf"))
        return FileType::PDF;
    if (suffix == QStringLiteral("doc") || suffix == QStringLiteral("docx"))
        return FileType::Word;
    if (suffix == QStringLiteral("xls") || suffix == QStringLiteral("xlsx"))
        return FileType::Excel;
    if (suffix == QStringLiteral("zip") || suffix == QStringLiteral("rar")
        || suffix == QStringLiteral("7z") || suffix == QStringLiteral("tar")
        || suffix == QStringLiteral("gz"))
        return FileType::Archive;
    if (suffix == QStringLiteral("png") || suffix == QStringLiteral("jpg")
        || suffix == QStringLiteral("jpeg") || suffix == QStringLiteral("bmp")
        || suffix == QStringLiteral("gif") || suffix == QStringLiteral("webp"))
        return FileType::Image;
    if (suffix == QStringLiteral("mp4") || suffix == QStringLiteral("avi")
        || suffix == QStringLiteral("mov") || suffix == QStringLiteral("mkv")
        || suffix == QStringLiteral("wmv") || suffix == QStringLiteral("flv"))
        return FileType::Video;
    return FileType::Generic;
}

QString humanSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / 1024.0 / 1024.0, 'f', 1));
}

QString displayFileName(const QString &name)
{
    // 文件名最多展示 20 个字符，超出部分用省略号替代。
    if (name.size() <= 20)
        return name;
    return name.left(20) + QStringLiteral("...");
}

}

FileMessageWidget::FileMessageWidget(bool is_self, QWidget *parent)
    : QWidget(parent), m_is_self(is_self)
{
    setObjectName(QStringLiteral("fileMessageWidget"));
    setAttribute(Qt::WA_StyledBackground, true);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 6, 10, 6);
    layout->setSpacing(10);

    // FileIcon 和 DownloadIcon 放在同一个 icon 容器中：悬停/下载时只隐藏 FileIcon，
    // DownloadIcon 仍然保留在容器内供点击。
    m_icon_host = new QWidget(this);
    m_icon_host->setObjectName(QStringLiteral("fileIconHost"));
    m_icon_host->setFixedSize(56, 64);
    m_icon_host->setStyleSheet(QStringLiteral("background:transparent;"));

    m_icon = new FileIcon(FileType::Generic, m_icon_host);
    m_icon->setGeometry(0, 0, 56, 64);

    m_download = new DownloadIcon(m_icon_host);
    m_download->setGeometry((56 - 36) / 2, (64 - 36) / 2, 36, 36);
    m_download->raise();
    m_download->hide();
    m_download->installEventFilter(this);
    connect(m_download, &QPushButton::clicked, this, [this]()
    {
        if (m_downloaded || m_is_self)
            return;
        m_downloading = true;
        m_icon->hide();
        emit downloadRequested();
    });
    layout->addWidget(m_icon_host, 0, Qt::AlignVCenter);

    auto *text_layout = new QVBoxLayout;
    text_layout->setContentsMargins(0, 0, 0, 0);
    text_layout->setSpacing(3);
    text_layout->addStretch(1);
    m_name = new QLabel(this);
    m_name->setObjectName(QStringLiteral("fileNameLabel"));
    m_name->setWordWrap(false);
    m_name->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_size = new QLabel(this);
    m_size->setObjectName(QStringLiteral("fileSizeLabel"));
    text_layout->addWidget(m_name);
    text_layout->addWidget(m_size);
    text_layout->addStretch(1);
    layout->addLayout(text_layout, 1);

    applyTheme();
}

bool FileMessageWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_download)
    {
        if (!m_is_self && !m_downloaded && !m_downloading)
        {
            if (event->type() == QEvent::Enter)
                m_icon->hide();
            else if (event->type() == QEvent::Leave)
                m_icon->show();
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FileMessageWidget::setFile(const QString &file_id, const QString &file_name,
                                qint64 size, bool is_self)
{
    m_file_id = file_id;
    m_is_self = is_self;
    m_downloaded = false;
    m_downloading = false;
    m_icon->show();
    m_icon->setFileType(fileTypeForName(file_name));
    m_name->setText(file_name.isEmpty() ? QStringLiteral("未命名文件")
                                         : displayFileName(file_name));
    m_size->setText(humanSize(size));
    m_download->setVisible(!is_self);
}

void FileMessageWidget::setDownloaded()
{
    m_downloaded = true;
    m_downloading = false;
    if (m_download)
        m_download->hide();
    if (m_icon)
        m_icon->show();
}

void FileMessageWidget::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString bg = t.css(m_is_self ? t.bubbleSelf() : t.bubbleOther());
    const QString text = t.css(t.bubbleText());
    const QString secondary = t.css(t.textSecondary());

    setStyleSheet(QStringLiteral(
        "QWidget#fileMessageWidget { background:%1; border-radius:8px; }")
        .arg(bg));
    if (m_name)
        m_name->setStyleSheet(QStringLiteral("background:transparent; color:%1; font-size:13px;")
                                  .arg(text));
    if (m_size)
        m_size->setStyleSheet(QStringLiteral("background:transparent; color:%1; font-size:11px;")
                                  .arg(secondary));
}
