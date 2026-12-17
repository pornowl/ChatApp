#include "messagetimeline.h"
#include "textbubble.h"
#include "transientscrollbar.h"
#include "factories/messagewidgetfactory.h"

#include <QEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

static QString stateText(int state)
{
    switch (state)
    {
    case -1: return QStringLiteral("发送失败");
        case 0: return QStringLiteral("发送中");
    case 1: return QStringLiteral("已发送");
        case 2: return QStringLiteral("已送达");
        case 3: return QStringLiteral("已读");
    default: break;
    }
    return QString();
}

MessageTimeline::MessageTimeline(QScrollArea *area, QVBoxLayout *layout)
    : QObject(area), m_area(area), m_layout(layout)
{
    layout->addStretch(1);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setFrameShape(QFrame::NoFrame);
    area->viewport()->installEventFilter(this);
    area->installEventFilter(this);
    new TransientScrollBar(area);
    m_settle.setSingleShot(true);
    m_settle.setInterval(120);
    connect(&m_settle, &QTimer::timeout, this, [this] {
        m_scroll_target_local_id = 0;
        const auto *bar = m_area->verticalScrollBar();
        m_stick_to_bottom = bar->value() >= bar->maximum() - 4;
        if (m_stick_to_bottom)
            emit latestReached();
    });
    connect(m_area->verticalScrollBar(), &QScrollBar::rangeChanged,
            this, [this](int, int max)
    {
        if (m_scroll_target_local_id > 0)
            applyPendingBubbleScroll();
        else if (m_stick_to_bottom)
            m_area->verticalScrollBar()->setValue(max);
    });
    connect(m_area->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [this](int value)
    {
        const bool wasFollowing = followingLatest();
        m_stick_to_bottom = value >= m_area->verticalScrollBar()->maximum() - 4;
        if (!wasFollowing && followingLatest())
            emit latestReached();
    });
}

bool MessageTimeline::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize)
        updateBubbleWidths();
    return QObject::eventFilter(watched, event);
}

void MessageTimeline::followLatest()
{
    const bool wasFollowing = followingLatest();
    m_scroll_target_local_id = 0;
    m_settle.stop();
    m_stick_to_bottom = true;
    if (!wasFollowing)
        emit latestReached();
}

int MessageTimeline::currentBubbleMaxWidth() const
{
    // 行布局左右边距 16、头像 36、头像与气泡间距 8、气泡与弹簧间距 8，
    // 再留一点安全余量，保证气泡不会压到头像区域。
    return qMax(120, m_area->viewport()->width() - 72);
}

void MessageTimeline::updateBubbleWidths()
{
    if (m_updating_bubble_widths)
        return;
    m_updating_bubble_widths = true;

    const int maxw = currentBubbleMaxWidth();
    for (auto *bubble : m_bubbles)
        bubble->setMaxContentWidth(maxw);
    m_updating_bubble_widths = false;
}

TextBubble *MessageTimeline::addBubble(const QString &from, const QString &text,
                                  bool is_self, const QDateTime &time, int state,
                                  const QString &avatar, int kind, qint64 sender_id)
{
    const MessageWidgetFactory::Options options{
        from, avatar, sender_id, time, is_self,
        state == StateNone ? QString() : stateText(state), currentBubbleMaxWidth()
    };
    auto *bubble = MessageWidgetFactory::create(text, kind, options, m_layout->parentWidget());
    if (bubble->isImageAttachment())
        m_image_bubbles.insert(bubble->fileId(), bubble);
    if (!is_self && !bubble->fileId().isEmpty())
        m_file_bubbles.insert(bubble->fileId(), bubble);
    m_bubbles.append(bubble);
    connect(bubble, &TextBubble::fileClicked, this, &MessageTimeline::downloadRequested);
    // 插在尾部弹簧之前；滚到底交给 rangeChanged 处理
    m_layout->insertWidget(m_layout->count() - 1, bubble);
    return bubble;
}

void MessageTimeline::showFailure(const QString &request, const QString &reason)
{
    if (auto *bubble = m_bubble_by_request.value(request))
        bubble->setStatus(reason.isEmpty() ? stateText(-1) : reason);
}

void MessageTimeline::showState(qint64 id, int state)
{
    if (auto *bubble = m_bubble_by_msg.value(id))
        bubble->setStatus(stateText(state));
}

void MessageTimeline::indexMessage(TextBubble *bubble, qint64 localId, qint64 serverId,
                                   const QString &requestId)
{
    if (!bubble)
        return;
    if (localId > 0)
        m_bubble_by_local.insert(localId, bubble);
    if (serverId > 0)
        m_bubble_by_msg.insert(serverId, bubble);
    if (!requestId.isEmpty())
        m_bubble_by_request.insert(requestId, bubble);
}

void MessageTimeline::showSent(const QString &requestId, qint64 serverId, int state)
{
    if (auto *bubble = m_bubble_by_request.take(requestId)) {
        bubble->setStatus(stateText(state));
        if (serverId > 0)
            m_bubble_by_msg.insert(serverId, bubble);
    }
}

void MessageTimeline::markDownloaded(const QString &id)
{
    if (auto *bubble = m_file_bubbles.value(id))
        bubble->setFileDownloaded();
}

void MessageTimeline::showDownloadedImage(const QString &id, const QByteArray &bytes)
{
    // 自己发给自己的图片可能同时对应左右两个气泡。
    for (auto *bubble : m_image_bubbles.values(id))
        bubble->setImageBytes(bytes);
}

void MessageTimeline::clear()
{
    followLatest();
    m_bubbles.clear();
    m_bubble_by_request.clear();
    m_bubble_by_msg.clear();
    m_bubble_by_local.clear();
    m_image_bubbles.clear();
    m_file_bubbles.clear();

    while (m_layout->count() > 1)
    {
        QLayoutItem *item = m_layout->takeAt(0);
        if (QWidget *w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
}

void MessageTimeline::scrollToBubble(qint64 local_id)
{
    if (local_id <= 0 || !m_bubble_by_local.contains(local_id))
        return;

    if (TextBubble *bubble = m_bubble_by_local.value(local_id, nullptr))
        bubble->flashHighlight();

    // 不要跟随底部；等本轮布局结算后再定位到目标气泡
    m_scroll_target_local_id = local_id;
    m_stick_to_bottom = false;

    // 立即尝试一次；如果这时滚动范围还没结算完，后面的 rangeChanged 会继续校正
    applyPendingBubbleScroll();
    QTimer::singleShot(0, this, [this, local_id]()
    {
        if (m_scroll_target_local_id == local_id)
            applyPendingBubbleScroll();
    });
}

void MessageTimeline::applyPendingBubbleScroll()
{
    if (m_scroll_target_local_id <= 0)
        return;

    TextBubble *bubble = m_bubble_by_local.value(m_scroll_target_local_id, nullptr);
    if (!bubble)
        return;

    if (QLayout *message_layout = m_area->widget()->layout())
        message_layout->activate();

    QScrollBar *bar = m_area->verticalScrollBar();
    if (bar->maximum() <= 0)
    {
        // 滚动范围还没出来，保持待定位状态，等 rangeChanged 再次触发
        m_settle.start();
        return;
    }

    const int y = bubble->mapTo(m_area->widget(), QPoint(0, 0)).y();
    const int target = qBound(bar->minimum(), y - 8, bar->maximum());
    m_stick_to_bottom = false;
    bar->setValue(target);

    // 布局可能还会触发几次 rangeChanged；等范围稳定一段时间后再清除目标
    m_settle.start();
}
