#ifndef FILEMESSAGEWIDGET_H
#define FILEMESSAGEWIDGET_H

#include <QWidget>
#include <QString>
#include "icons/fileicon.h"

class QLabel;
class DownloadIcon;

// 文件消息气泡内容：左侧 FileIcon/DownloadIcon，右侧文件名 + 文件大小。
class FileMessageWidget : public QWidget
{
    Q_OBJECT

public:
    explicit FileMessageWidget(bool is_self, QWidget *parent = nullptr);

    void setFile(const QString &file_id, const QString &file_name, qint64 size, bool is_self);
    void setDownloaded();
    bool isDownloaded() const { return m_downloaded; }
    QString fileId() const { return m_file_id; }
    void applyTheme();

signals:
    void downloadRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *m_icon_host = nullptr;
    FileIcon *m_icon = nullptr;
    DownloadIcon *m_download = nullptr;
    QLabel *m_name = nullptr;
    QLabel *m_size = nullptr;
    QString m_file_id;
    bool m_is_self = false;
    bool m_downloaded = false;
    bool m_downloading = false;
};

#endif // FILEMESSAGEWIDGET_H
