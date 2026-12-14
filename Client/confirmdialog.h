#ifndef CONFIRMDIALOG_H
#define CONFIRMDIALOG_H

#include <QDialog>
#include <QString>

class QLabel;
class QPushButton;
class QFrame;
class QGraphicsDropShadowEffect;
class QResizeEvent;
class WindowTitleBar;

// 与邀请好友窗口一致的圆角阴影确认窗口。
class ConfirmDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ConfirmDialog(const QString &title, const QString &message,
                           const QString &confirmText, QWidget *parent = nullptr);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void applyTheme();

    WindowTitleBar *m_title_bar = nullptr;
    QFrame *m_card = nullptr;
    QGraphicsDropShadowEffect *m_shadow = nullptr;
    QLabel *m_message = nullptr;
    QPushButton *m_cancel = nullptr;
    QPushButton *m_confirm = nullptr;
};

#endif // CONFIRMDIALOG_H
