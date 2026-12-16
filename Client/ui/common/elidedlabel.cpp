#include "elidedlabel.h"

#include <QEnterEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QHideEvent>
#include <QResizeEvent>

namespace
{
QString singleLine(const QString &text)
{
    QString value = text;
    value.replace(QLatin1Char('\n'), QLatin1Char(' '));
    value.replace(QLatin1Char('\r'), QLatin1Char(' '));
    return value;
}

constexpr int kScrollGapLength = 3;
}   // namespace

ElidedLabel::ElidedLabel(QWidget *parent)
    : QLabel(parent)
{
    setTextFormat(Qt::PlainText);
    setWordWrap(false);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    setAttribute(Qt::WA_Hover, true);

    m_scrollTimer.setInterval(100);
    connect(&m_scrollTimer, &QTimer::timeout, this, [this]()
    {
        if (!m_scrolling)
            return;
        const int cycle_length = singleLine(m_fullText).size() + kScrollGapLength;
        if (cycle_length <= kScrollGapLength)
        {
            stopScrolling();
            updateElided();
            return;
        }
        m_scrollPos = (m_scrollPos + 1) % cycle_length;
        updateScrollingText();
    });
}

ElidedLabel::ElidedLabel(const QString &text, QWidget *parent)
    : ElidedLabel(parent)
{
    setText(text);
}

void ElidedLabel::setFullText(const QString &text)
{
    stopScrolling();
    m_fullText = text;
    updateElided();
    updateGeometry();
    update();
}

void ElidedLabel::setText(const QString &text)
{
    setFullText(text);
}

void ElidedLabel::setHoverScrollEnabled(bool enabled)
{
    if (m_hoverScrollEnabled == enabled)
        return;
    m_hoverScrollEnabled = enabled;
    if (!enabled)
        stopScrolling();
    updateElided();
    updateGeometry();
}

void ElidedLabel::stopScrolling()
{
    m_scrolling = false;
    m_scrollPos = 0;
    m_scrollTimer.stop();
}

QString ElidedLabel::fittedPrefix(const QString &text, int width) const
{
    if (width <= 0)
        return QString();
    if (fontMetrics().horizontalAdvance(text) <= width)
        return text;

    int low = 0;
    int high = text.size();
    while (low < high)
    {
        const int mid = low + (high - low + 1) / 2;
        if (fontMetrics().horizontalAdvance(text.left(mid)) <= width)
            low = mid;
        else
            high = mid - 1;
    }

    // 不要把 UTF-16 代理对从中间切开
    if (low > 0 && low < text.size()
        && text.at(low - 1).isHighSurrogate()
        && text.at(low).isLowSurrogate())
    {
        --low;
    }
    return text.left(low);
}

void ElidedLabel::updateScrollingText()
{
    const QString raw = singleLine(m_fullText);
    const int available = contentsRect().width();
    if (available <= 0)
    {
        if (QLabel::text() != raw)
            QLabel::setText(raw);
        return;
    }

    const QString gap = QStringLiteral("   ");
    const QString cycle = raw + gap;
    if (m_scrollPos < 0 || m_scrollPos >= cycle.size())
        m_scrollPos = 0;

    const QString candidate = cycle.mid(m_scrollPos) + cycle + cycle;
    const QString shown = fittedPrefix(candidate, available);
    if (QLabel::text() != shown)
        QLabel::setText(shown);
}

void ElidedLabel::updateElided()
{
    const QString raw = singleLine(m_fullText);
    const int available = contentsRect().width();
    if (available <= 0)
    {
        stopScrolling();
        if (QLabel::text() != raw)
            QLabel::setText(raw);
        return;
    }

    if (m_scrolling)
    {
        if (fontMetrics().horizontalAdvance(raw) <= available)
        {
            stopScrolling();
        }
        else
        {
            updateScrollingText();
            return;
        }
    }

    // 不再用省略号截断；在未悬停/不可滚动时展示当前宽度能放下的最大前缀。
    const QString shown = fittedPrefix(raw, available);
    if (QLabel::text() != shown)
        QLabel::setText(shown);
}

QSize ElidedLabel::sizeHint() const
{
    const QFontMetrics fm(font());
    return QSize(fm.horizontalAdvance(singleLine(m_fullText)), fm.height());
}

QSize ElidedLabel::minimumSizeHint() const
{
    return QSize(0, QFontMetrics(font()).height());
}

void ElidedLabel::resizeEvent(QResizeEvent *event)
{
    QLabel::resizeEvent(event);
    updateElided();
}

void ElidedLabel::changeEvent(QEvent *event)
{
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
    {
        updateElided();
        updateGeometry();
    }
}

void ElidedLabel::enterEvent(QEnterEvent *event)
{
    QLabel::enterEvent(event);
    if (!m_hoverScrollEnabled || m_scrolling)
        return;

    const QString raw = singleLine(m_fullText);
    const int available = contentsRect().width();
    if (available <= 0 || fontMetrics().horizontalAdvance(raw) <= available)
        return;

    m_scrolling = true;
    m_scrollPos = 0;
    m_scrollTimer.start();
    updateScrollingText();
}

void ElidedLabel::leaveEvent(QEvent *event)
{
    if (m_scrolling)
    {
        stopScrolling();
        updateElided();
    }
    QLabel::leaveEvent(event);
}

void ElidedLabel::hideEvent(QHideEvent *event)
{
    stopScrolling();
    updateElided();
    QLabel::hideEvent(event);
}
