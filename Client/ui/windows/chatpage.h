#pragma once

#include <QObject>
#include <QTimer>

namespace Ui { class MainWindow; }
class ChatComposer;
class MessageTimeline;

class ChatPage : public QObject
{
    Q_OBJECT
public:
    explicit ChatPage(Ui::MainWindow *form);
    ChatComposer *composer() const { return m_composer; }
    MessageTimeline *timeline() const { return m_timeline; }
    void open(const QString &name, bool group, bool online);
    void clear();
    bool isCurrent() const;
    bool canReadMessages() const;
    void setName(const QString &name);
    void setOnline(bool online);
    void setTyping(qint64 sender, bool typing, const QString &member = {});
    void applyTheme();

signals:
    void detailsRequested();

private:
    void renderTitle();
    Ui::MainWindow *ui;
    ChatComposer *m_composer;
    MessageTimeline *m_timeline;
    QTimer m_typingTimer;
    qint64 m_typingSender = 0;
    QString m_member;
    QString m_name;
    bool m_group = false;
    bool m_online = false;
};
