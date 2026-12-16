#ifndef CONFIRMDIALOG_H
#define CONFIRMDIALOG_H

#include "ui/common/appdialog.h"
#include <QString>

class QLabel;
class QPushButton;

// 与邀请好友窗口一致的圆角阴影确认窗口。
class ConfirmDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit ConfirmDialog(const QString &title, const QString &message,
                           const QString &confirmText, QWidget *parent = nullptr);

private:
    void applyContentTheme() override;

    QLabel *m_message = nullptr;
};

#endif // CONFIRMDIALOG_H
