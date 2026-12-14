#ifndef USERPROFILEPOPUP_H
#define USERPROFILEPOPUP_H

#include <QWidget>
#include <QString>
#include <QPixmap>

class QLineEdit;
class QTextEdit;
class QScrollArea;
class QFrame;
class UserBaseInfoWidget;
class EditIcon;

// 无边框资料卡：布局移植自 practice/Widget，增加个性签名。
class UserProfilePopup : public QWidget
{
    Q_OBJECT

public:
    explicit UserProfilePopup(QWidget *parent = nullptr);
    ~UserProfilePopup() override;

    void setProfile(const QString &nickname, const QString &account,
                    const QString &signature, const QString &avatar);
    void showAt(QWidget *anchor);

signals:
    void profileChanged(const QString &nickname, const QString &account,
                        const QString &signature, const QString &avatar);

protected:
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QString avatarValue() const;
    void emitProfile();
    void applyTheme();
    void commitSignature();

    UserBaseInfoWidget *m_base = nullptr;
    QFrame *m_card = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_content = nullptr;
    QTextEdit *m_signatureText = nullptr;
    EditIcon *m_signatureEdit = nullptr;
    QFrame *m_line = nullptr;
    QString m_avatarOriginal;
    QPixmap m_avatarCustom;
    bool m_avatarChanged = false;
    QString m_lastSignature;
};

#endif // USERPROFILEPOPUP_H
