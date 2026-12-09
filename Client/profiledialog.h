#ifndef PROFILEDIALOG_H
#define PROFILEDIALOG_H

#include <QDialog>
#include <QString>

class QLineEdit;
class QTextEdit;
class QListWidget;
class QLabel;

// 个人资料编辑：昵称 / 签名 / 头像选择
class ProfileDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ProfileDialog(QWidget *parent = nullptr);

    void setProfile(const QString &nickname, const QString &signature, const QString &avatar);
    QString nickname() const;
    QString signature() const;
    QString avatar() const;

signals:
    void saveRequested();

private:
    QLineEdit *m_nickname = nullptr;
    QTextEdit *m_signature = nullptr;
    QListWidget *m_avatars = nullptr;
    QLabel *m_preview = nullptr;
    QString m_avatar;
};

#endif // PROFILEDIALOG_H
