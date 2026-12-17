#pragma once

#include <QDateTime>
#include <QHash>
#include <QTimer>

class QImage;
class TextBubble;
class QScrollArea;
class QVBoxLayout;

class MessageTimeline : public QObject
{
    Q_OBJECT
public:
    MessageTimeline(QScrollArea *area, QVBoxLayout *layout);
    static constexpr int StateNone = -100;
    // bubbles
    TextBubble *addBubble(const QString &from, const QString &text, bool is_self,
                          const QDateTime &time, int state = StateNone,
                          const QString &avatar = QString(), int kind = 0,
                          qint64 sender_id = 0);
    void clear();
    void followLatest();
    bool followingLatest() const { return m_stick_to_bottom && m_scroll_target_local_id == 0; }
    void scrollToBubble(qint64 localId);
    const QList<TextBubble *> &bubbles() const { return m_bubbles; }
    void indexMessage(TextBubble *bubble, qint64 localId, qint64 serverId, const QString &requestId);
    void showFailure(const QString &request, const QString &reason);
    void showState(qint64 id, int state);
    void showSent(const QString &requestId, qint64 serverId, int state);
    void showDownloadedImage(const QString &id, const QImage &image);
    void markDownloaded(const QString &id);

signals:
    void latestReached();
    void downloadRequested(const QString &id, const QString &name);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    int currentBubbleMaxWidth() const;
    void updateBubbleWidths();
    void applyPendingBubbleScroll();
    QScrollArea *m_area;
    QVBoxLayout *m_layout;
    QTimer m_settle;
    QList<TextBubble *> m_bubbles;
    QHash<QString, TextBubble *> m_bubble_by_request;
    QHash<qint64, TextBubble *> m_bubble_by_msg;
    QHash<qint64, TextBubble *> m_bubble_by_local;
    QMultiHash<QString, TextBubble *> m_image_bubbles;
    QHash<QString, TextBubble *> m_file_bubbles;
    qint64 m_scroll_target_local_id = 0;
    bool m_stick_to_bottom = true;
    bool m_updating_bubble_widths = false;
};
