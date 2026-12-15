#include "invitefriendsdialog.h"
#include "avatar.h"
#include "theme.h"
#include "windowtitlebar.h"

#include <QCheckBox>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

namespace {

// 方形 CheckBox，按状态绘制灰色 / 绿色 / 已有成员浅绿色。
class InviteCheckBox : public QCheckBox
{
public:
    explicit InviteCheckBox(QWidget *parent = nullptr)
        : QCheckBox(parent)
    {
        setFixedSize(22, 22);
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        const QColor unchecked = property("uncheckedColor").value<QColor>();
        const QColor border = property("borderColor").value<QColor>();
        const QColor checked = property("checkedColor").value<QColor>();
        const QColor mark = property("checkColor").value<QColor>();

        const QColor bg = isChecked() ? checked : unchecked;
        p.setPen(QPen(isChecked() ? checked : border, 1.2));
        p.setBrush(bg);
        p.drawRoundedRect(r, 4, 4);

        if (isChecked())
        {
            QPainterPath path;
            path.moveTo(r.left() + r.width() * 0.24, r.top() + r.height() * 0.52);
            path.lineTo(r.left() + r.width() * 0.43, r.top() + r.height() * 0.70);
            path.lineTo(r.left() + r.width() * 0.77, r.top() + r.height() * 0.31);
            p.setPen(QPen(mark, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
        }
    }
};

}

InviteFriendsDialog::InviteFriendsDialog(const QList<Protocol::FriendInfo> &candidates,
                                         const QSet<qint64> &memberIds, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("inviteFriendsDialog"));
    setWindowFlag(Qt::FramelessWindowHint, true);
    setWindowModality(Qt::WindowModal);
    setWindowTitle(QStringLiteral("邀请好友进群"));
    setWindowIcon(QIcon(QStringLiteral(":/app.ico")));
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedSize(440 + 32, 580 + 32);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 16, 16, 16);
    outer->setSpacing(0);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("inviteCard"));
    m_card->setAttribute(Qt::WA_StyledBackground, true);
    m_shadow = new QGraphicsDropShadowEffect(m_card);
    m_shadow->setBlurRadius(24);
    m_shadow->setOffset(0, 4);
    m_shadow->setColor(QColor(0, 0, 0, 110));
    m_card->setGraphicsEffect(m_shadow);
    outer->addWidget(m_card);

    m_title_bar = new WindowTitleBar(QStringLiteral("邀请好友进群"), m_card);
    m_title_bar->setMaximizeVisible(false);
    m_title_bar->setDark(AppTheme::instance().isDark());
    m_title_bar->setStyleSheet(QStringLiteral(
        "QWidget#windowTitleBar { background:transparent; border:none; }"));
    m_title_bar->setGeometry(1, 1, 440 - 2, 36);
    m_title_bar->raise();
    connect(m_title_bar, &WindowTitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_title_bar, &WindowTitleBar::closeRequested, this, &QDialog::reject);
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode mode)
    {
        m_title_bar->setDark(mode == AppTheme::Mode::Dark);
        applyTheme();
    });

    auto *root = new QVBoxLayout(m_card);
    root->setContentsMargins(18, 50, 18, 16);
    root->setSpacing(10);

    m_search = new QLineEdit(m_card);
    m_search->setPlaceholderText(QStringLiteral("搜索昵称或账号"));
    m_search->setClearButtonEnabled(true);
    root->addWidget(m_search);

    m_scroll = new QScrollArea(m_card);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("inviteListContent"));
    auto *list_layout = new QVBoxLayout(content);
    list_layout->setContentsMargins(0, 0, 0, 0);
    list_layout->setSpacing(6);

    for (const Protocol::FriendInfo &f : candidates)
    {
        const QString shown = f.remark.isEmpty()
                                  ? (f.nickname.isEmpty() ? f.account : f.nickname)
                                  : f.remark;

        auto *row = new QFrame(content);
        row->setObjectName(QStringLiteral("inviteFriendRow"));
        row->setAttribute(Qt::WA_StyledBackground, true);
        auto *row_layout = new QHBoxLayout(row);
        row_layout->setContentsMargins(12, 9, 12, 9);
        row_layout->setSpacing(10);

        auto *avatar = new QLabel(row);
        avatar->setFixedSize(40, 40);
        avatar->setAlignment(Qt::AlignCenter);
        avatar->setPixmap(Avatar::pixmap(f.avatar, 40, shown));
        row_layout->addWidget(avatar);

        auto *text_box = new QVBoxLayout;
        text_box->setSpacing(1);
        auto *name = new QLabel(shown, row);
        name->setObjectName(QStringLiteral("inviteFriendName"));
        auto *account = new QLabel(QStringLiteral("账号：%1").arg(f.account), row);
        account->setObjectName(QStringLiteral("inviteFriendAccount"));
        text_box->addWidget(name);
        text_box->addWidget(account);
        row_layout->addLayout(text_box, 1);

        auto *check = new InviteCheckBox(row);
        const bool already_member = memberIds.contains(f.id);
        check->setChecked(already_member);
        check->setEnabled(!already_member);
        row_layout->addWidget(check);

        FriendRow fr;
        fr.row = row;
        fr.check = check;
        fr.friendId = f.id;
        fr.alreadyMember = already_member;
        fr.searchText = (shown + QLatin1Char(' ') + f.account).toLower();
        m_rows.append(fr);
        list_layout->addWidget(row);

        connect(check, &QCheckBox::toggled, this, [this]() { updateSelection(); });

        // 整行都可点击选中，避免只点右侧小方框才会勾选、误以为“邀请”按钮没反应。
        row->installEventFilter(this);
        avatar->installEventFilter(this);
        name->installEventFilter(this);
        account->installEventFilter(this);
    }
    list_layout->addStretch(1);
    m_scroll->setWidget(content);
    root->addWidget(m_scroll, 1);

    m_empty = new QLabel(QStringLiteral("没有找到匹配的好友"), m_card);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setObjectName(QStringLiteral("inviteEmpty"));
    m_empty->hide();
    root->addWidget(m_empty);

    auto *footer = new QHBoxLayout;
    m_count = new QLabel(QStringLiteral("已选择 0 人"), m_card);
    m_count->setObjectName(QStringLiteral("inviteCount"));
    footer->addWidget(m_count);
    footer->addStretch(1);
    m_cancel = new QPushButton(QStringLiteral("取消"), m_card);
    m_invite = new QPushButton(QStringLiteral("邀请"), m_card);
    m_cancel->setFixedSize(78, 34);
    m_invite->setFixedSize(96, 34);
    footer->addWidget(m_cancel);
    footer->addWidget(m_invite);
    root->addLayout(footer);

    m_invite->setEnabled(false);
    connect(m_search, &QLineEdit::textChanged, this, &InviteFriendsDialog::applyFilter);
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_invite, &QPushButton::clicked, this, &QDialog::accept);

    applyTheme();

    if (parentWidget())
    {
        const QRect g = parentWidget()->window()->frameGeometry();
        move(g.center() - rect().center());
    }
    m_search->setFocus();
}

QList<qint64> InviteFriendsDialog::selectedIds() const
{
    QList<qint64> ids;
    for (const FriendRow &row : m_rows)
    {
        if (!row.alreadyMember && row.check && row.check->isChecked())
            ids.append(row.friendId);
    }
    return ids;
}

bool InviteFriendsDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress)
    {
        if (auto *mouse = dynamic_cast<QMouseEvent *>(event);
            mouse && mouse->button() == Qt::LeftButton)
        {
            if (auto *widget = qobject_cast<QWidget *>(watched))
            {
                for (const FriendRow &fr : m_rows)
                {
                    if (!fr.row)
                        continue;
                    if (widget != fr.row && !fr.row->isAncestorOf(widget))
                        continue;

                    // 复选框自己处理点击；已有成员不能选中。
                    if (fr.check && fr.check->isEnabled())
                    {
                        fr.check->toggle();
                        return true;
                    }
                    return false;
                }
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

void InviteFriendsDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    if (m_title_bar && m_card)
        m_title_bar->setGeometry(1, 1, m_card->width() - 2, 36);
}

void InviteFriendsDialog::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString primary = t.css(t.textPrimary());
    const QString secondary = t.css(t.textSecondary());

    setStyleSheet(QStringLiteral(
        "QDialog#inviteFriendsDialog { background:transparent; }"));
    if (m_card)
        m_card->setStyleSheet(QStringLiteral(
            "QFrame#inviteCard { background:%1; border:1px solid %2; border-radius:14px; }")
            .arg(t.css(t.windowBg()), t.css(t.borderColor())));
    if (m_shadow)
        m_shadow->setColor(QColor(0, 0, 0, t.isDark() ? 170 : 110));
    if (m_title_bar)
        m_title_bar->setStyleSheet(QStringLiteral(
            "QWidget#windowTitleBar { background:transparent; border:none; }"));
    if (m_search)
        m_search->setStyleSheet(QStringLiteral(
            "QLineEdit { background:%1; color:%2; border:1px solid %3; border-radius:8px;"
            " padding:7px 10px; }"
            "QLineEdit:focus { border-color:%4; }")
            .arg(t.css(t.cardBg()), primary, t.css(t.borderColor()), t.css(t.accent())));
    if (m_scroll)
    {
        m_scroll->setStyleSheet(QStringLiteral(
            "QScrollArea { background:transparent; border:none; }"));
        m_scroll->viewport()->setStyleSheet(QStringLiteral("background:transparent;"));
        m_scroll->verticalScrollBar()->setStyleSheet(t.scrollBarStyle());
        if (auto *content = m_scroll->widget())
            content->setStyleSheet(QStringLiteral("background:transparent;"));
    }

    const QColor existingGreen = t.isDark() ? QColor(0x7F, 0xB0, 0x82)
                                             : QColor(0xA7, 0xD6, 0xA3);
    const QColor existingMark = t.isDark() ? QColor(0x17, 0x33, 0x1B)
                                            : QColor(0x1E, 0x66, 0x2E);
    const QColor newGreen = t.isDark() ? QColor(0x3F, 0xB9, 0x50)
                                       : QColor(0x2F, 0xB3, 0x66);
    const QColor unchecked = t.isDark() ? QColor(0x3A, 0x3D, 0x44)
                                         : QColor(0xD4, 0xD8, 0xDF);
    const QColor border = t.isDark() ? QColor(0x63, 0x68, 0x72)
                                      : QColor(0xB8, 0xBE, 0xC7);

    for (const FriendRow &fr : m_rows)
    {
        if (!fr.row)
            continue;
        fr.row->setStyleSheet(QStringLiteral(
            "QFrame#inviteFriendRow { background:%1; border:1px solid %2; border-radius:10px; }"
            "QFrame#inviteFriendRow:hover { background:%3; }")
            .arg(t.css(t.cardBg()), t.css(t.borderColor()), t.css(t.hoverBg())));
        if (auto *name = fr.row->findChild<QLabel *>(QStringLiteral("inviteFriendName")))
            name->setStyleSheet(QStringLiteral("color:%1; font-size:13px; font-weight:600;")
                                    .arg(primary));
        if (auto *account = fr.row->findChild<QLabel *>(QStringLiteral("inviteFriendAccount")))
            account->setStyleSheet(QStringLiteral("color:%1; font-size:11px;").arg(secondary));
        if (fr.check)
        {
            fr.check->setProperty("checkedColor", fr.alreadyMember ? existingGreen : newGreen);
            fr.check->setProperty("checkColor", fr.alreadyMember ? existingMark : QColor(Qt::white));
            fr.check->setProperty("uncheckedColor", unchecked);
            fr.check->setProperty("borderColor", border);
            fr.check->update();
        }
    }
    if (m_count)
        m_count->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(secondary));
    if (m_empty)
        m_empty->setStyleSheet(QStringLiteral("color:%1; font-size:13px;").arg(secondary));
    if (m_cancel)
        m_cancel->setStyleSheet(QStringLiteral(
            "QPushButton { border:1px solid %1; border-radius:6px; background:%2; color:%3; }")
            .arg(t.css(t.borderColor()), t.css(t.panelBg()), primary));
    if (m_invite)
        m_invite->setStyleSheet(QStringLiteral(
            "QPushButton { border:none; border-radius:6px; background:%1; color:white;"
            " font-weight:600; }"
            "QPushButton:hover { background:%2; }"
            "QPushButton:disabled { background:%3; color:%4; }")
            .arg(t.css(t.accent()), t.css(t.accent().lighter(115)),
                 t.css(t.hoverBg()), t.css(t.mutedText())));
}

void InviteFriendsDialog::applyFilter(const QString &keyword)
{
    const QString key = keyword.trimmed().toLower();
    int visible = 0;
    for (const FriendRow &fr : m_rows)
    {
        const bool match = key.isEmpty() || fr.searchText.contains(key);
        if (fr.row)
            fr.row->setVisible(match);
        if (match)
            ++visible;
    }
    if (m_empty)
        m_empty->setVisible(visible == 0);
}

void InviteFriendsDialog::updateSelection()
{
    int count = 0;
    for (const FriendRow &fr : m_rows)
        if (!fr.alreadyMember && fr.check && fr.check->isChecked())
            ++count;
    if (m_count)
        m_count->setText(QStringLiteral("已选择 %1 人").arg(count));
    if (m_invite)
    {
        m_invite->setText(count > 0 ? QStringLiteral("邀请 (%1)").arg(count)
                                    : QStringLiteral("邀请"));
        m_invite->setEnabled(count > 0);
    }
}
