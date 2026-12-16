#include "searchpopup.h"
#include "chatitem.h"
#include "transientscrollbar.h"
#include "ui/common/theme.h"

#include <QEvent>
#include <QGraphicsDropShadowEffect>
#include <QLabel>
#include <QLineEdit>

namespace {
enum Role { RoleId = Qt::UserRole, RoleType, RoleName, RoleLocalId };
}

SearchPopup::SearchPopup(QWidget *window, QLineEdit *edit, QWidget *column)
    : QListWidget(window), m_edit(edit), m_column(column)
{
    edit->setClearButtonEnabled(true);
    setObjectName(QStringLiteral("listSearch"));
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setUniformItemSizes(true);
    setFocusPolicy(Qt::NoFocus);
    hide();

    // 结果浮层阴影：光晕会画到列表矩形之外，所以给窗口底部预留一点空间
    auto *search_shadow = new QGraphicsDropShadowEffect(this);
    search_shadow->setBlurRadius(20);
    search_shadow->setOffset(0, 4);
    search_shadow->setColor(QColor(0, 0, 0, 70));
    setGraphicsEffect(search_shadow);
    new TransientScrollBar(this);
    connect(edit, &QLineEdit::textChanged, this, &SearchPopup::search);
    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (!item || item->data(RoleId).toLongLong() <= 0)
            return;
        const int type = item->data(RoleType).toInt();
        const qint64 id = item->data(RoleId).toLongLong();
        const QString name = item->data(RoleName).toString();
        const qint64 local_id = item->data(RoleLocalId).toLongLong();
        dismiss();
        m_edit->clear();
        emit selected(type, id, name, local_id);
    });
    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, &SearchPopup::applyTheme);
    window->installEventFilter(this);
    m_edit->installEventFilter(this);
    m_column->installEventFilter(this);
}

void SearchPopup::applyTheme()
{
    const auto &t = AppTheme::instance();
    const bool dark = t.isDark();
    m_edit->setStyleSheet(dark
        ? QStringLiteral("QLineEdit { background-color:#2b2d31; color:#e6e7ea;"
                         " border:1px solid #4a4d55; border-radius:6px; padding:4px 8px; }")
        : QStringLiteral("QLineEdit { background-color:#ffffff; color:#222222;"
                         " border:1px solid #d9dde5; border-radius:6px; padding:4px 8px; }"));
    QPalette p = m_edit->palette();
    p.setColor(QPalette::Base, dark ? QColor(0x2b, 0x2d, 0x31) : QColor(Qt::white));
    p.setColor(QPalette::Text, dark ? QColor(0xe6, 0xe7, 0xea) : QColor(0x22, 0x22, 0x22));
    m_edit->setPalette(p);
    m_edit->setAutoFillBackground(true);
    // 浅灰色底 + 阴影，让结果浮层从主窗口白色背景里区分出来
    const QColor search_bg = t.isDark() ? QColor(0x33, 0x35, 0x3b)
                                        : QColor(0xee, 0xf0, 0xf3);
    setStyleSheet(QStringLiteral(
        "QListWidget#listSearch { background:%1; border:none; outline:0; }"
        "QLabel#labelSearchEmpty { color:%2; font-size:12px; }")
        .arg(t.css(search_bg), t.css(t.textSecondary())));
    viewport()->setStyleSheet(
        QStringLiteral("background:%1;").arg(t.css(search_bg)));

    if (auto *shadow = qobject_cast<QGraphicsDropShadowEffect *>(graphicsEffect()))
        shadow->setColor(QColor(0, 0, 0, t.isDark() ? 150 : 70));
}

void SearchPopup::search()
{
    const auto keyword = m_edit->text().trimmed();
    if (keyword.isEmpty())
        dismiss();
    else
        emit searchRequested(keyword);
}

void SearchPopup::present(const QList<SearchPresenter::Result> &results)
{
    clear();

    if (results.isEmpty())
    {
        // 无结果时的占位项
        auto *item = new QListWidgetItem;
        item->setFlags(Qt::NoItemFlags);
        item->setSizeHint(QSize(0, 64));

        auto *empty = new QLabel(QStringLiteral("查找结果为空"), this);
        empty->setObjectName(QStringLiteral("labelSearchEmpty"));
        empty->setAlignment(Qt::AlignCenter);
        empty->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        addItem(item);
        setItemWidget(item, empty);
    }
    else
    {
        // 每条搜索结果都重新构造一个 QListWidgetItem，
        // 并用 chatitem.ui 新建一个 ChatItem 作为它的列表项控件（不使用会话列表里的旧控件）
        for (const auto &r : results)
        {
            auto *item = new QListWidgetItem;
            item->setData(RoleId, r.peer_id);
            item->setData(RoleType, r.peer_type);
            item->setData(RoleName, r.name);
            item->setData(RoleLocalId, r.local_id);
            item->setSizeHint(QSize(0, 64));

            auto *widget = new ChatItem;
            widget->updateInfo(r.name, r.summary, r.time);
            widget->setAvatar(r.avatar, r.name);
            widget->setAttribute(Qt::WA_TransparentForMouseEvents, true);

            addItem(item);
            setItemWidget(item, widget);
        }
    }

    reposition();
    show();
    raise();
}

void SearchPopup::dismiss()
{
    hide();
    clear();
}

void SearchPopup::reposition()
{
    // 宽度固定为左侧列表列宽，高度按列表项总高增长；但不能越过主窗口下边界
    const QPoint anchor = m_edit->mapTo(parentWidget(),
                                                QPoint(0, m_edit->height() + 4));
    int width = m_column->width();
    if (width <= 0)
        width = 220;

    int content_height = 0;
    for (int i = 0; i < count(); ++i)
    {
        const QListWidgetItem *item = this->item(i);
        content_height += item->sizeHint().height();
    }

    // 下方给阴影留出空间，避免光晕被主窗口下边界裁掉
    const int max_height = qMax(0, parentWidget()->height() - anchor.y() - 20);
    const int list_height = qMin(content_height, max_height);
    // 整体右移 15px：避免浮层左边缘与下方会话项重合
    const int list_x = anchor.x() + 15;
    setFixedWidth(width);
    setFixedHeight(list_height);
    move(list_x, anchor.y());
}

bool SearchPopup::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit && event->type() == QEvent::FocusIn && isHidden())
        search();
    if (isVisible()) {
        if ((watched == m_column || watched == m_edit || watched == parentWidget())
            && (event->type() == QEvent::Resize || event->type() == QEvent::Move))
            reposition();
    }
    return QListWidget::eventFilter(watched, event);
}

void SearchPopup::dismissIfOutside(QWidget *clicked)
{
    // 全局事件过滤器先收到 QWindow 事件，等实际的 QWidget 点击再判断。
    if (!isVisible() || !clicked || clicked == this || isAncestorOf(clicked)
        || clicked == m_edit || m_edit->isAncestorOf(clicked))
        return;
    dismiss();
    m_edit->clear();
}
