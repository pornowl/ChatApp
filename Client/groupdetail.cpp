#include "groupdetail.h"
#include "avatar.h"
#include "theme.h"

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
#include <QScrollBar>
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

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (m.online)
    {
        const int dot = qMax(8, size / 5);
        const QRectF online_rect(size - dot - 2, 2, dot, dot);
        painter.setPen(QPen(Qt::white, 1));
        painter.setBrush(QColor(0x2e, 0x7d, 0x32));
        painter.drawEllipse(online_rect);
    }

    if (!m.is_owner)
        return pm;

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
    m_display->setAttribute(Qt::WA_StyledBackground, true);
    m_display->setStyleSheet(QStringLiteral("background:transparent;"));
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
    m_editor->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *editor_layout = new QVBoxLayout(m_editor);
    editor_layout->setContentsMargins(14, 10, 12, 10);
    editor_layout->setSpacing(8);

    auto *editor_top = new QHBoxLayout;
    editor_top->setSpacing(6);

    auto *editor_title = new QLabel(title, m_editor);
    editor_title->setObjectName(QStringLiteral("editableEditorTitle"));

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
    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });
}

void EditableRow::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString bg = m_transparentBackground ? QStringLiteral("transparent")
                                               : t.css(t.cardBg());
    const QString hover = m_transparentBackground ? QStringLiteral("transparent")
                                                  : t.css(t.hoverBg());
    setStyleSheet(QStringLiteral(
        "EditableRow { background:%1; }"
        "EditableRow:hover { background:%2; }")
        .arg(bg, hover));
    m_title->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
                              .arg(t.css(t.textPrimary())));
    m_value->setStyleSheet(QStringLiteral("color:%1; font-size:13px;")
                              .arg(t.css(t.textSecondary())));
    m_arrow->setStyleSheet(QStringLiteral("color:%1; font-size:16px;")
                              .arg(t.css(t.mutedText())));
    m_cancel->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; background:%1; color:%2; padding:5px 12px; border-radius:4px; }"
        "QPushButton:hover { background:%3; }")
        .arg(t.css(t.panelBg()), t.css(t.textSecondary()), t.css(t.hoverBg())));
    m_save->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; background:%1; color:#ffffff; padding:5px 12px; border-radius:4px; }"
        "QPushButton:hover { background:%2; }")
        .arg(t.css(t.accent()), t.css(t.accent().darker(115))));
    m_edit->setStyleSheet(QStringLiteral(
        "QLineEdit { border:1px solid %1; border-radius:6px; padding:6px 8px;"
        " font-size:13px; background:%2; color:%3; }"
        "QLineEdit:focus { border-color:%4; }")
        .arg(t.css(t.borderColor()), t.css(t.panelBg()),
             t.css(t.textPrimary()), t.css(t.accent())));
}

void EditableRow::setValue(const QString &value)
{
    m_fullValue = value;
    m_value->setToolTip(value);
    updateValueElide();
}

void EditableRow::setTransparentBackground(bool transparent)
{
    m_transparentBackground = transparent;
    applyTheme();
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

    // 内容区（窗口小时可以滚）
    auto *scroll = new QScrollArea(this);
    m_scroll = scroll;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background:#f2f2f2; }"));

    auto *content = new QWidget;
    m_content = content;
    content->setStyleSheet(QStringLiteral("background:#f2f2f2;"));
    auto *content_layout = new QVBoxLayout(content);
    content_layout->setContentsMargins(12, 12, 12, 24);
    content_layout->setSpacing(12);
    content_layout->setAlignment(Qt::AlignTop);

    // 第一栏：群头像 / 群名称 / 群号
    m_profile_card = new QWidget(content);
    m_profile_card->setObjectName(QStringLiteral("groupProfileRow"));
    m_profile_card->setAttribute(Qt::WA_StyledBackground, true);
    m_profile_card->setFixedHeight(84);
    auto *profile_layout = new QHBoxLayout(m_profile_card);
    profile_layout->setContentsMargins(14, 14, 14, 14);
    profile_layout->setSpacing(0);
    m_avatar = new QLabel(m_profile_card);
    m_avatar->setFixedSize(56, 56);
    m_avatar->setAlignment(Qt::AlignCenter);
    profile_layout->addWidget(m_avatar);
    m_profile_text = new QWidget(m_profile_card);
    m_profile_text->setObjectName(QStringLiteral("groupProfileText"));
    m_profile_text->setAttribute(Qt::WA_StyledBackground, true);
    auto *profile_info = new QVBoxLayout(m_profile_text);
    profile_info->setContentsMargins(12, 0, 0, 0);
    profile_info->setSpacing(4);
    m_group_name_label = new QLabel(m_profile_text);
    m_group_name_label->setWordWrap(true);
    m_group_id_label = new QLabel(m_profile_text);
    profile_info->addStretch(1);
    profile_info->addWidget(m_group_name_label);
    profile_info->addWidget(m_group_id_label);
    profile_info->addStretch(1);
    profile_layout->addWidget(m_profile_text, 1);
    content_layout->addWidget(m_profile_card);

    // 行内提示条：邀请结果、保存结果都显示在这里，不弹窗
    m_banner = new QLabel(content);
    m_banner->setWordWrap(true);
    m_banner->setVisible(false);
    content_layout->addWidget(m_banner);

    // 成员卡片
    auto *member_card = new QWidget(content);
    m_member_card = member_card;
    member_card->setStyleSheet(QStringLiteral("background:#ffffff; border-radius:8px;"));
    auto *member_layout = new QVBoxLayout(member_card);
    member_layout->setContentsMargins(12, 10, 12, 12);
    member_layout->setSpacing(4);

    auto *member_top = new QHBoxLayout;
    m_count = new QLabel(QStringLiteral("群成员"), member_card);
    m_count->setStyleSheet(QStringLiteral("color:#333333; font-size:13px; font-weight:600;"));

    member_top->addWidget(m_count);
    member_top->addStretch(1);
    member_layout->addLayout(member_top);

    m_grid = new QListWidget(member_card);
    m_grid->setViewMode(QListView::IconMode);
    m_grid->setResizeMode(QListView::Adjust);
    m_grid->setMovement(QListView::Static);
    m_grid->setFlow(QListView::LeftToRight);
    m_grid->setWrapping(true);
    m_grid->setIconSize(QSize(48, 48));
    m_grid->setGridSize(QSize(72, 88));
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
    m_rows_card = rows_card;
    rows_card->setStyleSheet(QStringLiteral("background:#ffffff; border-radius:8px;"));
    auto *rows_layout = new QVBoxLayout(rows_card);
    rows_layout->setContentsMargins(0, 0, 0, 0);
    rows_layout->setSpacing(0);

    m_name_row = new EditableRow(QStringLiteral("群备注"), rows_card);
    m_nick_row = new EditableRow(QStringLiteral("本人群昵称"), rows_card);
    m_name_row->setObjectName(QStringLiteral("groupRemarkRow"));
    m_nick_row->setObjectName(QStringLiteral("myNicknameRow"));
    m_nick_row->setValue(QStringLiteral("未设置"));

    auto *separator = new QFrame(rows_card);
    m_separator = separator;
    separator->setFixedHeight(1);
    separator->setStyleSheet(QStringLiteral("background:#eeeeee; border:none;"));

    rows_layout->addWidget(m_name_row);
    rows_layout->addWidget(separator);
    rows_layout->addWidget(m_nick_row);
    content_layout->addWidget(rows_card);

    m_leave_button = new QPushButton(QStringLiteral("退出群聊"), content);
    m_leave_button->setCursor(Qt::PointingHandCursor);
    m_leave_button->setFixedHeight(40);
    m_leave_button->setStyleSheet(QStringLiteral(
        "QPushButton { border:none; border-radius:6px; background:#fff1f0;"
        "              color:#d93025; font-size:14px; font-weight:600; }"
        "QPushButton:hover { background:#ffe3e0; }"
        "QPushButton:disabled { background:#f5f5f5; color:#bbbbbb; }"));
    connect(m_leave_button, &QPushButton::clicked, this, &GroupDetailWidget::leaveRequested);
    content_layout->addWidget(m_leave_button);

    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    connect(m_name_row, &EditableRow::editRequested, this, &GroupDetailWidget::beginGroupNameEdit);
    connect(m_name_row, &EditableRow::submitted, this, &GroupDetailWidget::groupNameSubmitted);
    connect(m_nick_row, &EditableRow::editRequested, this, &GroupDetailWidget::beginMyNicknameEdit);
    connect(m_nick_row, &EditableRow::submitted, this, &GroupDetailWidget::myNicknameSubmitted);

    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });
    rebuildGrid();
}

void GroupDetailWidget::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString window = t.css(t.windowBg());
    const QString card = t.css(t.cardBg());
    const QString border = t.css(t.borderColor());

    setStyleSheet(QStringLiteral("QWidget#groupDetail { background:%1; }").arg(window));
    if (m_profile_card)
        m_profile_card->setStyleSheet(QStringLiteral(
            "QWidget#groupProfileRow { background:%1; border:1px solid %2; border-radius:10px; }")
            .arg(card, border));
    if (m_profile_text)
        m_profile_text->setStyleSheet(QStringLiteral("background:%1; border:none;").arg(card));
    if (m_group_name_label)
        m_group_name_label->setStyleSheet(QStringLiteral(
            "background:%1; color:%2; font-size:16px; font-weight:600;")
            .arg(card, t.css(t.textPrimary())));
    if (m_group_id_label)
        m_group_id_label->setStyleSheet(QStringLiteral(
            "background:%1; color:%2; font-size:11px;")
            .arg(card, t.css(t.textSecondary())));
    if (m_scroll)
    {
        m_scroll->setStyleSheet(QStringLiteral("QScrollArea { background:%1; }").arg(window));
        m_scroll->verticalScrollBar()->setStyleSheet(t.scrollBarStyle());
    }
    if (m_grid)
        m_grid->verticalScrollBar()->setStyleSheet(t.scrollBarStyle());
    if (m_content)
        m_content->setStyleSheet(QStringLiteral("background:%1;").arg(window));
    for (QWidget *w : {m_member_card, m_rows_card})
    {
        if (w)
            w->setStyleSheet(QStringLiteral("background:%1; border-radius:8px;").arg(card));
    }
    if (m_count)
        m_count->setStyleSheet(QStringLiteral("color:%1; font-size:13px; font-weight:600;")
                                   .arg(t.css(t.textPrimary())));
    if (m_separator)
        m_separator->setStyleSheet(QStringLiteral("background:%1; border:none;").arg(border));
    if (m_grid)
        m_grid->setStyleSheet(QStringLiteral(
            "QListWidget { background:transparent; }"
            "QListWidget::item { border-radius:8px; padding:6px 2px; color:%1; }"
            "QListWidget::item:hover { background:%2; }"
            "QListWidget::item:selected { background:%3; color:%1; }")
            .arg(t.css(t.textPrimary()), t.css(t.hoverBg()), t.css(t.accent().lighter(180))));
    if (m_leave_button)
        m_leave_button->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; border-radius:6px; background:%1;"
            " color:%2; font-size:14px; font-weight:600; }"
            "QPushButton:hover { background:%3; }"
            "QPushButton:disabled { background:%4; color:%5; }")
            .arg(t.css(t.danger().lighter(180)), t.css(t.danger()),
                 t.css(t.danger().lighter(160)), t.css(t.hoverBg()),
                 t.css(t.mutedText())));
    if (m_name_row)
        m_name_row->applyTheme();
    if (m_nick_row)
        m_nick_row->applyTheme();
}

void GroupDetailWidget::setGroup(qint64 group_id, qint64 my_id){
    m_group_id = group_id;
    m_my_id = my_id;
    m_owner_id = 0;
    m_group_name.clear();
    m_group_remark.clear();
    m_member_count = 0;
    m_my_nickname.clear();
    m_members.clear();

    m_name_row->endEdit();
    m_nick_row->endEdit();
    clearStatus();

    m_count->setText(QStringLiteral("群成员"));
    m_name_row->setValue(QStringLiteral("未设置"));
    m_nick_row->setValue(QStringLiteral("未设置"));
    if (m_group_name_label)
        m_group_name_label->clear();
    if (m_group_id_label)
        m_group_id_label->setText(QStringLiteral("群号：%1").arg(m_group_id));
    if (m_avatar)
        m_avatar->setPixmap(Avatar::pixmap(QString(), 56, QStringLiteral("群")));

    rebuildGrid();
    updateGridHeight();
}

void GroupDetailWidget::setGroupInfo(const QString &name, qint64 owner_id, int member_count,
                                     const QString &avatar)
{
    m_group_name = name;
    m_owner_id = owner_id;

    if (m_group_name_label)
    {
        m_group_name_label->setText(name);
        m_group_name_label->setToolTip(name);
    }
    if (m_group_id_label)
        m_group_id_label->setText(QStringLiteral("群号：%1").arg(m_group_id));
    if (m_avatar)
        m_avatar->setPixmap(Avatar::pixmap(avatar, 56, name));

    if (member_count > 0)
        m_member_count = member_count;

    m_count->setText(m_member_count > 0
                         ? QStringLiteral("群成员 (%1)").arg(m_member_count)
                         : QStringLiteral("群成员"));
}

void GroupDetailWidget::setMembers(const QList<Protocol::GroupMemberInfo> &members)
{
    m_members = members;
    m_member_count = members.size();

    m_count->setText(QStringLiteral("群成员 (%1)").arg(m_member_count));
    rebuildGrid();
    updateGridHeight();
}

void GroupDetailWidget::setMemberPresence(qint64 user_id, bool online)
{
    for (Protocol::GroupMemberInfo &m : m_members)
    {
        if (m.user_id != user_id)
            continue;
        m.online = online;
        for (int i = 0; i < m_grid->count(); ++i)
        {
            QListWidgetItem *item = m_grid->item(i);
            if (item && item->data(Qt::UserRole).toLongLong() == user_id)
            {
                item->setIcon(QIcon(memberPixmap(m, 48)));
                break;
            }
        }
        break;
    }
}

void GroupDetailWidget::setMyNickname(const QString &nickname)
{
    m_my_nickname = nickname;
    m_nick_row->setValue(nickname.isEmpty() ? QStringLiteral("未设置") : nickname);
}

void GroupDetailWidget::beginGroupNameEdit()
{
    m_nick_row->endEdit();
    m_name_row->beginEdit(m_group_remark);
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

void GroupDetailWidget::setGroupRemark(const QString &remark)
{
    m_group_remark = remark.trimmed();
    m_name_row->setValue(m_group_remark.isEmpty() ? QStringLiteral("未设置") : m_group_remark);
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
        tip += m.online ? QStringLiteral("\n在线") : QStringLiteral("\n离线");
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
    return qMax(1, (width + 2) / 72);
}

void GroupDetailWidget::updateGridHeight()
{
    const int cols = columnCount();
    const int rows = (m_members.size() + 1 + cols - 1) / cols;   // +1 是“+”那格
    const int visible_rows = qBound(1, rows, 3);

    // 超过 3 行就让成员格内部滚动，把页面高度留给下面的昵称栏
    m_grid->setFixedHeight(visible_rows * 88 + 2);
}

void GroupDetailWidget::updateTitleElide()
{
    // 顶部标题栏已移除，群名在资料卡中显示。
}

void GroupDetailWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateGridHeight();
    updateTitleElide();
}

QSize GroupDetailWidget::sizeHint() const
{
    // 让浮层按完整栏目高度展开，而不是 QScrollArea 的默认高度。
    if (!m_content || !m_content->layout())
        return QWidget::sizeHint();

    QLayout *lay = m_content->layout();
    const QMargins margins = lay->contentsMargins();
    int height = margins.top() + margins.bottom();
    int visible = 0;
    for (int i = 0; i < lay->count(); ++i)
    {
        QWidget *w = lay->itemAt(i)->widget();
        if (!w || w->isHidden())
            continue;
        height += w->sizeHint().height();
        ++visible;
    }
    if (visible > 1)
        height += lay->spacing() * (visible - 1);

    return QSize(m_content->sizeHint().width(), height);
}
