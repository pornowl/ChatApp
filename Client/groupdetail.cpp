#include "groupdetail.h"
#include "avatar.h"

#include <QFrame>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
// 名字太长时省成“前 5 个字…”，完整内容放 tooltip
QString elideName(const QString &name, int max_chars = 5)
{
    if (name.size() <= max_chars)
        return name;
    return name.left(max_chars) + QStringLiteral("…");
}

QString memberShownName(const Protocol::GroupMemberInfo &m)
{
    if (!m.group_nickname.isEmpty())
        return m.group_nickname;
    if (!m.nickname.isEmpty())
        return m.nickname;
    return m.account;
}

// 群主头像右下角盖一个“主”字小徽章
QPixmap memberPixmap(const Protocol::GroupMemberInfo &m, int size)
{
    QPixmap pm = Avatar::pixmap(m.avatar, size, memberShownName(m));

    if (!m.is_owner)
        return pm;

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const int badge = qMax(12, size / 3);
    const QRectF rect(size - badge, size - badge, badge, badge);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0xf5, 0xa6, 0x23));
    painter.drawEllipse(rect);

    QFont f = painter.font();
    f.setPixelSize(qMax(8, badge - 3));
    f.setBold(true);
    painter.setFont(f);
    painter.setPen(Qt::white);
    painter.drawText(rect, Qt::AlignCenter, QStringLiteral("主"));

    return pm;
}

// 成员格最后一个“+”邀请入口
QPixmap plusPixmap(int size)
{
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal inset = 2.0;
    painter.setPen(QPen(QColor(0xcc, 0xcc, 0xcc), 1, Qt::DashLine));
    painter.setBrush(QColor(0xfa, 0xfa, 0xfa));
    painter.drawRoundedRect(QRectF(inset, inset, size - inset * 2, size - inset * 2), 10, 10);

    painter.setPen(QPen(QColor(0x99, 0x99, 0x99), 2, Qt::SolidLine, Qt::RoundCap));
    const qreal c = size / 2.0;
    const qreal len = size / 6.0;
    painter.drawLine(QPointF(c - len, c), QPointF(c + len, c));
    painter.drawLine(QPointF(c, c - len), QPointF(c, c + len));

    return pm;
}
}   // namespace

// ---------------------------------------------------------------- EditableRow

EditableRow::EditableRow(const QString &title, QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(QStringLiteral(
        "EditableRow { background:#ffffff; }"
        "EditableRow:hover { background:#f7f7f7; }"));
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---- 展示态：标题 + 值 + 箭头 ----
    m_display = new QWidget(this);
    m_display->setFixedHeight(46);
    // 让点击穿透到 EditableRow 自己，整行都能点开
    m_display->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto *display_layout = new QHBoxLayout(m_display);
    display_layout->setContentsMargins(14, 0, 12, 0);
    display_layout->setSpacing(8);

    m_title = new QLabel(title, m_display);
    m_title->setStyleSheet(QStringLiteral("color:#333333; font-size:13px;"));

    m_value = new QLabel(m_display);
    m_value->setStyleSheet(QStringLiteral("color:#999999; font-size:13px;"));
    m_value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_value->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_arrow = new QLabel(QStringLiteral("›"), m_display);
    m_arrow->setStyleSheet(QStringLiteral("color:#c0c0c0; font-size:16px;"));

    display_layout->addWidget(m_title);
    display_layout->addWidget(m_value, 1);
    display_layout->addWidget(m_arrow);
    root->addWidget(m_display);

    // ---- 编辑态：标题 + 保存/取消，下面是输入框和行内提示 ----
    m_editor = new QWidget(this);
    auto *editor_layout = new QVBoxLayout(m_editor);
    editor_layout->setContentsMargins(14, 10, 12, 10);
    editor_layout->setSpacing(8);

    auto *editor_top = new QHBoxLayout;
    editor_top->setSpacing(6);

    auto *editor_title = new QLabel(title, m_editor);
    editor_title->setStyleSheet(QStringLiteral("color:#333333; font-size:13px;"));

    m_cancel = new QPushButton(QStringLiteral("取消"), m_editor);
    m_cancel->setCursor(Qt::PointingHandCursor);
    m_cancel->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; background:#f2f2f2; color:#555555;"
        "              border-radius:5px; padding:4px 12px; font-size:12px; }"
        "QPushButton:hover { background:#e7e7e7; }"));

    m_save = new QPushButton(QStringLiteral("保存"), m_editor);
    m_save->setCursor(Qt::PointingHandCursor);
    m_save->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; background:#07c160; color:#ffffff;"
        "              border-radius:5px; padding:4px 12px; font-size:12px; }"
        "QPushButton:hover { background:#06ad56; }"));

    editor_top->addWidget(editor_title);
    editor_top->addStretch(1);
    editor_top->addWidget(m_cancel);
    editor_top->addWidget(m_save);

    m_edit = new QLineEdit(m_editor);
    m_edit->setMaxLength(20);
    m_edit->setPlaceholderText(QStringLiteral("最多 20 个字"));
    m_edit->setStyleSheet(QStringLiteral(
        "QLineEdit { border:1px solid #d9d9d9; border-radius:6px; padding:6px 8px;"
        "            font-size:13px; background:#ffffff; }"
        "QLineEdit:focus { border-color:#5b8def; }"));

    m_message = new QLabel(m_editor);
    m_message->setWordWrap(true);
    m_message->setVisible(false);

    editor_layout->addLayout(editor_top);
    editor_layout->addWidget(m_edit);
    editor_layout->addWidget(m_message);

    m_editor->setVisible(false);
    root->addWidget(m_editor);

    connect(m_save, &QPushButton::clicked, this, [this]()
    {
        emit submitted(m_edit->text());
    });
    connect(m_cancel, &QPushButton::clicked, this, &EditableRow::endEdit);
    connect(m_edit, &QLineEdit::returnPressed, this, [this]()
    {
        emit submitted(m_edit->text());
    });
    connect(m_edit, &QLineEdit::textEdited, this, &EditableRow::clearMessage);

    m_edit->installEventFilter(this);
}

void EditableRow::setValue(const QString &value)
{
    m_fullValue = value;
    m_value->setToolTip(value);
    updateValueElide();
}

QString EditableRow::value() const
{
    return m_fullValue;
}

void EditableRow::beginEdit(const QString &initial)
{
    m_editing = true;
    m_edit->setText(initial);
    m_edit->selectAll();
    clearMessage();

    m_display->setVisible(false);
    m_editor->setVisible(true);
    setCursor(Qt::ArrowCursor);
    updateGeometry();
    m_edit->setFocus();
}

void EditableRow::endEdit()
{
    if (!m_editing)
        return;

    m_editing = false;
    m_editor->setVisible(false);
    m_display->setVisible(true);
    clearMessage();
    setCursor(Qt::PointingHandCursor);
    updateGeometry();
    updateValueElide();
}

void EditableRow::setError(const QString &message)
{
    setMessage(message, QStringLiteral("#d93025"));
}

void EditableRow::setHint(const QString &message)
{
    setMessage(message, QStringLiteral("#999999"));
}

void EditableRow::clearMessage()
{
    m_message->clear();
    m_message->setVisible(false);
    updateGeometry();
}

void EditableRow::setMessage(const QString &message, const QString &color)
{
    m_message->setText(message);
    m_message->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(color));
    m_message->setVisible(!message.isEmpty());
    updateGeometry();
}

// 值太长时按可用宽度省略，完整内容留在 tooltip 里
void EditableRow::updateValueElide()
{
    const int available = qMax(40, m_value->width() - 4);
    m_value->setText(m_value->fontMetrics().elidedText(m_fullValue, Qt::ElideRight, available));
}

void EditableRow::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && !m_editing)
        emit editRequested();
    QWidget::mouseReleaseEvent(event);
}

void EditableRow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateValueElide();
}

bool EditableRow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit && event->type() == QEvent::KeyPress)
    {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape)
        {
            endEdit();
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}

// ---------------------------------------------------------------- GroupDetailWidget

GroupDetailWidget::GroupDetailWidget(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("groupDetail"));
    setStyleSheet(QStringLiteral("QWidget#groupDetail { background:#f2f2f2; }"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // 顶栏：返回 + 标题
    auto *header = new QWidget(this);
    header->setFixedHeight(44);
    header->setStyleSheet(QStringLiteral(
        "background:#ffffff; border-bottom:1px solid #e6e6e6;"));

    auto *header_layout = new QHBoxLayout(header);
    header_layout->setContentsMargins(6, 0, 6, 0);
    header_layout->setSpacing(6);

    auto *back = new QToolButton(header);
    back->setText(QStringLiteral("‹ 返回"));
    back->setCursor(Qt::PointingHandCursor);
    back->setStyleSheet(QStringLiteral(
        "QToolButton { border:none; background:transparent; color:#576b95;"
        "              font-size:13px; padding:4px 6px; }"
        "QToolButton:hover { color:#1a3d8f; }"));
    connect(back, &QToolButton::clicked, this, &GroupDetailWidget::backRequested);

    m_title = new QLabel(QStringLiteral("群聊详情"), header);
    m_title->setAlignment(Qt::AlignCenter);
    m_title->setMinimumWidth(0);
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_title->setStyleSheet(QStringLiteral("color:#222222; font-size:15px; font-weight:600;"));

    auto *right_placeholder = new QWidget(header);
    right_placeholder->setFixedWidth(56);   // 和返回按钮等宽，标题才真正居中

    header_layout->addWidget(back);
    header_layout->addWidget(m_title, 1);
    header_layout->addWidget(right_placeholder);
    root->addWidget(header);

    // 内容区（窗口小时可以滚）
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background:#f2f2f2; }"));

    auto *content = new QWidget;
    content->setStyleSheet(QStringLiteral("background:#f2f2f2;"));
    auto *content_layout = new QVBoxLayout(content);
    content_layout->setContentsMargins(12, 12, 12, 12);
    content_layout->setSpacing(12);

    // 行内提示条：邀请结果、保存结果都显示在这里，不弹窗
    m_banner = new QLabel(content);
    m_banner->setWordWrap(true);
    m_banner->setVisible(false);
    content_layout->addWidget(m_banner);

    // 成员卡片
    auto *member_card = new QWidget(content);
    member_card->setStyleSheet(QStringLiteral("background:#ffffff; border-radius:8px;"));
    auto *member_layout = new QVBoxLayout(member_card);
    member_layout->setContentsMargins(12, 10, 12, 12);
    member_layout->setSpacing(4);

    auto *member_top = new QHBoxLayout;
    m_count = new QLabel(QStringLiteral("群成员"), member_card);
    m_count->setStyleSheet(QStringLiteral("color:#333333; font-size:13px; font-weight:600;"));

    auto *hint = new QLabel(QStringLiteral("点击头像查看资料"), member_card);
    hint->setStyleSheet(QStringLiteral("color:#b0b0b0; font-size:11px;"));

    member_top->addWidget(m_count);
    member_top->addStretch(1);
    member_top->addWidget(hint);
    member_layout->addLayout(member_top);

    m_grid = new QListWidget(member_card);
    m_grid->setViewMode(QListView::IconMode);
    m_grid->setResizeMode(QListView::Adjust);
    m_grid->setMovement(QListView::Static);
    m_grid->setFlow(QListView::LeftToRight);
    m_grid->setWrapping(true);
    m_grid->setIconSize(QSize(48, 48));
    m_grid->setGridSize(QSize(76, 90));
    m_grid->setSpacing(0);
    m_grid->setUniformItemSizes(true);
    m_grid->setSelectionMode(QAbstractItemView::SingleSelection);
    m_grid->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_grid->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_grid->setFrameShape(QFrame::NoFrame);
    m_grid->setWordWrap(true);
    m_grid->setStyleSheet(QStringLiteral(
        "QListWidget { background:transparent; }"
        "QListWidget::item { border-radius:8px; padding:6px 2px; color:#333333; }"
        "QListWidget::item:hover { background:#f5f5f5; }"
        "QListWidget::item:selected { background:#eef3ff; color:#333333; }"));

    QFont grid_font = m_grid->font();
    grid_font.setPointSize(8);
    m_grid->setFont(grid_font);

    connect(m_grid, &QListWidget::itemClicked, this, [this](QListWidgetItem *item)
    {
        if (!item)
            return;

        const qint64 uid = item->data(Qt::UserRole).toLongLong();
        if (uid == 0)
            emit inviteRequested();
        else
            emit memberClicked(uid);
    });

    member_layout->addWidget(m_grid);
    content_layout->addWidget(member_card);

    // 设置项卡片：群昵称 / 我在本群的昵称
    auto *rows_card = new QWidget(content);
    rows_card->setStyleSheet(QStringLiteral("background:#ffffff; border-radius:8px;"));
    auto *rows_layout = new QVBoxLayout(rows_card);
    rows_layout->setContentsMargins(0, 0, 0, 0);
    rows_layout->setSpacing(0);

    m_name_row = new EditableRow(QStringLiteral("群昵称"), rows_card);
    m_nick_row = new EditableRow(QStringLiteral("我在本群的昵称"), rows_card);
    m_name_row->setObjectName(QStringLiteral("groupNameRow"));
    m_nick_row->setObjectName(QStringLiteral("myNicknameRow"));
    m_nick_row->setValue(QStringLiteral("未设置"));

    auto *separator = new QFrame(rows_card);
    separator->setFixedHeight(1);
    separator->setStyleSheet(QStringLiteral("background:#eeeeee; border:none;"));

    rows_layout->addWidget(m_name_row);
    rows_layout->addWidget(separator);
    rows_layout->addWidget(m_nick_row);
    content_layout->addWidget(rows_card);

    content_layout->addStretch(1);

    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    // 底部：退出群聊（红色危险操作，二次确认由 MainWindow 负责）
    auto *bottom = new QWidget(this);
    bottom->setStyleSheet(QStringLiteral("background:#ffffff; border-top:1px solid #e6e6e6;"));
    auto *bottom_layout = new QHBoxLayout(bottom);
    bottom_layout->setContentsMargins(12, 8, 12, 8);
    m_leave_button = new QPushButton(QStringLiteral("退出群聊"), bottom);
    m_leave_button->setCursor(Qt::PointingHandCursor);
    m_leave_button->setFixedHeight(40);
    m_leave_button->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; border-radius:6px; background:#fff1f0;"
        "              color:#d93025; font-size:14px; font-weight:600; }"
        "QPushButton:hover { background:#ffe3e0; }"
        "QPushButton:disabled { background:#f5f5f5; color:#bbbbbb; }"));
    connect(m_leave_button, &QPushButton::clicked, this, &GroupDetailWidget::leaveRequested);
    bottom_layout->addWidget(m_leave_button);
    root->addWidget(bottom);

    connect(m_name_row, &EditableRow::editRequested, this, &GroupDetailWidget::beginGroupNameEdit);
    connect(m_name_row, &EditableRow::submitted, this, &GroupDetailWidget::groupNameSubmitted);
    connect(m_nick_row, &EditableRow::editRequested, this, &GroupDetailWidget::beginMyNicknameEdit);
    connect(m_nick_row, &EditableRow::submitted, this, &GroupDetailWidget::myNicknameSubmitted);

    rebuildGrid();
}

void GroupDetailWidget::setGroup(qint64 group_id, qint64 my_id)
{
    m_group_id = group_id;
    m_my_id = my_id;
    m_owner_id = 0;
    m_group_name.clear();
    m_member_count = 0;
    m_my_nickname.clear();
    m_members.clear();

    m_name_row->endEdit();
    m_nick_row->endEdit();
    clearStatus();

    m_title->setText(QStringLiteral("群聊详情"));
    m_title->setToolTip(QString());
    m_count->setText(QStringLiteral("群成员"));
    m_name_row->setValue(QString());
    m_nick_row->setValue(QStringLiteral("未设置"));

    rebuildGrid();
    updateGridHeight();
    updateTitleElide();
}

void GroupDetailWidget::setGroupInfo(const QString &name, qint64 owner_id, int member_count)
{
    m_group_name = name;
    m_owner_id = owner_id;

    m_name_row->setValue(name);

    if (member_count > 0)
        m_member_count = member_count;

    m_count->setText(m_member_count > 0
                         ? QStringLiteral("群成员 (%1)").arg(m_member_count)
                         : QStringLiteral("群成员"));

    updateTitleElide();
}

void GroupDetailWidget::setMembers(const QList<Protocol::GroupMemberInfo> &members)
{
    m_members = members;
    m_member_count = members.size();

    m_count->setText(QStringLiteral("群成员 (%1)").arg(m_member_count));
    rebuildGrid();
    updateGridHeight();
}

void GroupDetailWidget::setMyNickname(const QString &nickname)
{
    m_my_nickname = nickname;
    m_nick_row->setValue(nickname.isEmpty() ? QStringLiteral("未设置") : nickname);
}

void GroupDetailWidget::beginGroupNameEdit()
{
    m_nick_row->endEdit();          // 同时只开一个编辑框
    m_name_row->beginEdit(m_group_name);
}

void GroupDetailWidget::endGroupNameEdit()
{
    m_name_row->endEdit();
}

bool GroupDetailWidget::isEditingGroupName() const
{
    return m_name_row->isEditing();
}

void GroupDetailWidget::setGroupNameError(const QString &message)
{
    m_name_row->setError(message);
}

void GroupDetailWidget::setGroupNameHint(const QString &message)
{
    m_name_row->setHint(message);
}

void GroupDetailWidget::beginMyNicknameEdit()
{
    m_name_row->endEdit();
    m_nick_row->beginEdit(m_my_nickname);
}

void GroupDetailWidget::endMyNicknameEdit()
{
    m_nick_row->endEdit();
}

bool GroupDetailWidget::isEditingMyNickname() const
{
    return m_nick_row->isEditing();
}

void GroupDetailWidget::setMyNicknameError(const QString &message)
{
    m_nick_row->setError(message);
}

void GroupDetailWidget::setMyNicknameHint(const QString &message)
{
    m_nick_row->setHint(message);
}

void GroupDetailWidget::showStatus(const QString &text, bool error)
{
    ++m_banner_token;
    const int token = m_banner_token;

    m_banner->setText(text);
    m_banner->setStyleSheet(error
        ? QStringLiteral("QLabel { background:#fdecea; color:#c62828; border-radius:6px;"
                         "         padding:8px 10px; font-size:12px; }")
        : QStringLiteral("QLabel { background:#eaf7ee; color:#1a7f37; border-radius:6px;"
                         "         padding:8px 10px; font-size:12px; }"));
    m_banner->setVisible(!text.isEmpty());

    if (text.isEmpty())
        return;

    // 5 秒后自动消失；期间又来了新提示就只让最新的那条负责关闭
    QTimer::singleShot(5000, this, [this, token]()
    {
        if (token == m_banner_token)
            clearStatus();
    });
}

void GroupDetailWidget::clearStatus()
{
    ++m_banner_token;
    m_banner->clear();
    m_banner->setVisible(false);
}

void GroupDetailWidget::rebuildGrid()
{
    m_grid->clear();

    for (const Protocol::GroupMemberInfo &m : m_members)
    {
        const QString shown = memberShownName(m);

        auto *item = new QListWidgetItem(m_grid);
        item->setData(Qt::UserRole, m.user_id);
        item->setIcon(QIcon(memberPixmap(m, 48)));
        item->setText(elideName(shown));
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        item->setSizeHint(QSize(74, 88));

        QString tip = shown;
        if (m.is_owner)
            tip += QStringLiteral("（群主）");
        tip += QStringLiteral("\n账号：") + m.account;
        if (m.group_nickname != m.nickname && !m.group_nickname.isEmpty())
            tip += QStringLiteral("\n昵称：") + m.nickname;
        item->setToolTip(tip);
    }

    // 成员列表最后一项永远是“+”：拉好友进群
    auto *plus = new QListWidgetItem(m_grid);
    plus->setData(Qt::UserRole, qint64(0));
    plus->setIcon(QIcon(plusPixmap(48)));
    plus->setText(QStringLiteral("邀请"));
    plus->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
    plus->setSizeHint(QSize(74, 88));
    plus->setToolTip(QStringLiteral("邀请好友进群"));

    updateGridHeight();
}

int GroupDetailWidget::columnCount() const
{
    const int width = m_grid->viewport()->width();
    return qMax(1, (width + 2) / 76);
}

void GroupDetailWidget::updateGridHeight()
{
    const int cols = columnCount();
    const int rows = (m_members.size() + 1 + cols - 1) / cols;   // +1 是“+”那格
    const int visible_rows = qBound(1, rows, 3);

    // 超过 3 行就让成员格内部滚动，把页面高度留给下面的昵称栏
    m_grid->setFixedHeight(visible_rows * 90 + 2);
}

void GroupDetailWidget::updateTitleElide()
{
    const QString full = m_group_name.isEmpty() ? QStringLiteral("群聊详情") : m_group_name;
    m_title->setToolTip(m_group_name);

    const int available = qMax(80, m_title->width() - 4);
    m_title->setText(m_title->fontMetrics().elidedText(full, Qt::ElideRight, available));
}

void GroupDetailWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateGridHeight();
    updateTitleElide();
}
