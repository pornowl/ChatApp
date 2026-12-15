#include "userprofilepopup.h"
#include "baseprofile.h"
#include "accountrules.h"
#include "avatarbutton.h"
#include "icons/editicon.h"
#include "theme.h"
#include "windoweffects.h"

#include <QApplication>
#include <QBuffer>
#include <QDialog>
#include <QFocusEvent>
#include <QFrame>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTextEdit>
#include <QVBoxLayout>

UserProfilePopup::UserProfilePopup(QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("profilePopup"));
    // 与群聊详情浮层一致：独立的无边框工具窗口，由 DWM 提供系统阴影，
    // 外层使用方形窗口边框，内部资料卡片/签名区域保持各自圆角。
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedWidth(200);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(1, 1, 1, 1);
    root->setSpacing(0);

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("profileCard"));
    m_card->setFrameShape(QFrame::NoFrame);
    m_card->setAttribute(Qt::WA_StyledBackground, true);
    auto *card_layout = new QVBoxLayout(m_card);
    card_layout->setContentsMargins(0, 0, 0, 0);
    card_layout->setSpacing(0);
    root->addWidget(m_card);

    m_scroll = new QScrollArea(m_card);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    // 参考群聊详情的做法：内容高度超过窗口时使用滚动条。
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    card_layout->addWidget(m_scroll);

    m_content = new QWidget;
    m_content->setObjectName(QStringLiteral("profilePopupContent"));
    m_content->setAttribute(Qt::WA_StyledBackground, true);
    auto *content_layout = new QVBoxLayout(m_content);
    content_layout->setContentsMargins(0, 0, 0, 0);
    content_layout->setSpacing(0);

    m_base = new BaseProfile(m_content);
    m_base->setEditable(true);
    m_base->setEditMaxLengths(AccountRules::kNicknameMaxLength,
                              AccountRules::kAccountMaxLength);
    content_layout->addWidget(m_base);

    m_line = new QFrame(m_content);
    m_line->setFrameShape(QFrame::HLine);
    m_line->setFixedHeight(1);
    content_layout->addWidget(m_line);

    // 个性签名：上半部分标题 + 编辑图标，下半部分只读/可编辑圆角文本区
    auto *signature_header = new QWidget(m_content);
    auto *signature_header_layout = new QHBoxLayout(signature_header);
    signature_header_layout->setContentsMargins(15, 8, 15, 4);
    signature_header_layout->setSpacing(4);
    auto *signature_label = new QLabel(QStringLiteral("个性签名"), signature_header);
    m_signatureEdit = new EditIcon(signature_header);
    m_signatureEdit->setLabelFont(signature_label->font());
    signature_header_layout->addWidget(signature_label);
    signature_header_layout->addStretch(1);
    signature_header_layout->addWidget(m_signatureEdit, 0, Qt::AlignVCenter);
    content_layout->addWidget(signature_header);

    auto *signature_body = new QWidget(m_content);
    auto *signature_body_layout = new QHBoxLayout(signature_body);
    signature_body_layout->setContentsMargins(15, 0, 15, 10);
    m_signatureText = new QTextEdit(signature_body);
    m_signatureText->setAcceptRichText(false);
    m_signatureText->setReadOnly(true);
    m_signatureText->setFixedHeight(62);
    m_signatureText->setPlaceholderText(QStringLiteral("写点个性签名…"));
    m_signatureText->setContentsMargins(8, 6, 8, 6);
    QFont signature_font = signature_label->font();
    if (signature_font.pixelSize() > 0)
        signature_font.setPixelSize(qMax(8, signature_font.pixelSize() - 1));
    else if (signature_font.pointSizeF() > 0)
        signature_font.setPointSizeF(qMax(7.0, signature_font.pointSizeF() - 1.0));
    m_signatureText->setFont(signature_font);
    m_signatureText->installEventFilter(this);
    signature_body_layout->addWidget(m_signatureText);
    content_layout->addWidget(signature_body);

    m_scroll->setWidget(m_content);

    // QScrollArea 内部的滚动条容器（qt_scrollarea_vcontainer）有自己的
    // 不透明背景，会从圆角卡片里露出来形成直角。这里把它也设为透明。
    for (QScrollBar *bar : {m_scroll->verticalScrollBar(), m_scroll->horizontalScrollBar()})
    {
        QWidget *container = bar ? bar->parentWidget() : nullptr;
        if (!container)
            continue;
        container->setAttribute(Qt::WA_TranslucentBackground, true);
        container->setAutoFillBackground(false);
        container->setStyleSheet(QStringLiteral("background:transparent; border:none;"));
    }

    connect(m_base, &BaseProfile::nicknameChanged, this, [this](const QString &)
    {
        emitProfile();
    });
    connect(m_base, &BaseProfile::accountChanged, this, [this](const QString &)
    {
        emitProfile();
    });
    connect(m_base->avatarButton(), &AvatarButton::avatarChanged, this,
            [this](const QPixmap &pixmap)
    {
        m_avatarCustom = pixmap;
        m_avatarChanged = true;
        emitProfile();
    });
    connect(m_signatureEdit, &EditIcon::clicked, this, [this]()
    {
        m_signatureText->setReadOnly(false);
        m_signatureText->setFocus();
        m_signatureText->moveCursor(QTextCursor::End);
    });
    connect(m_signatureText, &QTextEdit::textChanged, this, [this]()
    {
        QString text = m_signatureText->toPlainText();
        if (text.size() <= 30)
            return;
        const int pos = m_signatureText->textCursor().position();
        QSignalBlocker blocker(m_signatureText);
        m_signatureText->setPlainText(text.left(30));
        m_signatureText->moveCursor(QTextCursor::End);
        Q_UNUSED(pos);
    });

    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });
    qApp->installEventFilter(this);
}

UserProfilePopup::~UserProfilePopup()
{
    qApp->removeEventFilter(this);
}

void UserProfilePopup::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    const QString border = t.isDark() ? QStringLiteral("#5a5f68")
                                      : QStringLiteral("#BFC4CC");
    setStyleSheet(QStringLiteral(
        "QWidget#profilePopup { background:%1; border:1px solid %2; }")
        .arg(t.css(t.windowBg()), border));
    WindowEffects::apply(this, t.isDark(), false);
    if (m_card)
        m_card->setStyleSheet(QStringLiteral(
            "QFrame#profileCard { background:transparent; border:none; }"));
    if (m_content)
        m_content->setStyleSheet(QStringLiteral(
            "QWidget#profilePopupContent { background:transparent; }"));
    if (m_line)
        m_line->setStyleSheet(QStringLiteral("background:%1; border:none;")
                                  .arg(t.css(t.borderColor())));
    if (m_signatureText)
    {
        m_signatureText->setStyleSheet(QStringLiteral(
            "QTextEdit { background:%1; color:%2; border:1px solid %3;"
            " border-radius:8px; padding:6px; }"
            "QTextEdit:focus { border-color:%4; }")
            .arg(t.css(t.cardBg()), t.css(t.textPrimary()),
                 t.css(t.borderColor()), t.css(t.accent())));
    }
    if (m_scroll)
    {
        m_scroll->setStyleSheet(QStringLiteral(
            "QScrollArea { background:transparent; border:none; }"));
        m_scroll->viewport()->setStyleSheet(QStringLiteral("background:transparent;"));
        m_scroll->verticalScrollBar()->setStyleSheet(t.scrollBarStyle());
    }
}

void UserProfilePopup::setProfile(const QString &nickname, const QString &account,
                                  const QString &signature, const QString &avatar)
{
    m_avatarOriginal = avatar;
    m_avatarCustom = QPixmap();
    m_avatarChanged = false;
    m_base->setInfo(avatar, nickname, account);
    m_lastSignature = signature.left(30);
    {
        QSignalBlocker blocker(m_signatureText);
        m_signatureText->setPlainText(m_lastSignature);
    }
    m_signatureText->setReadOnly(true);
}

QString UserProfilePopup::avatarValue() const
{
    if (!m_avatarChanged || m_avatarCustom.isNull())
        return m_avatarOriginal;

    const QPixmap pixmap = m_avatarCustom.scaled(128, 128, Qt::KeepAspectRatio,
                                                  Qt::SmoothTransformation);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!pixmap.save(&buffer, "PNG"))
        return m_avatarOriginal;
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
}

void UserProfilePopup::emitProfile()
{
    const QString signature = m_signatureText->toPlainText().trimmed().left(30);
    m_lastSignature = signature;
    emit profileChanged(m_base->nickname(), m_base->account(), signature, avatarValue());
}

void UserProfilePopup::commitSignature()
{
    if (!m_signatureText)
        return;
    m_signatureText->setReadOnly(true);
    if (m_signatureText->toPlainText().trimmed().left(30) != m_lastSignature)
        emitProfile();
}

void UserProfilePopup::hideEvent(QHideEvent *event)
{
    m_base->commitEditing();
    commitSignature();
    QWidget::hideEvent(event);
}

bool UserProfilePopup::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::ApplicationDeactivate && isVisible()
        && !QApplication::activeModalWidget())
    {
        hide();
        return QWidget::eventFilter(watched, event);
    }
    if (event->type() == QEvent::MouseButtonPress && isVisible())
    {
        auto *clicked = qobject_cast<QWidget *>(watched);
        if (clicked && clicked != this && !isAncestorOf(clicked))
        {
            // 文件选择框、裁剪框、提示框都是 QDialog，打开它们时资料卡保持显示；
            // 点击主窗口或其它普通窗口时关闭资料卡。
            if (!qobject_cast<QDialog *>(clicked->window()))
                hide();
        }
    }
    if (watched == m_signatureText && event->type() == QEvent::FocusOut)
        commitSignature();
    return QWidget::eventFilter(watched, event);
}

void UserProfilePopup::showAt(QWidget *anchor)
{
    if (!anchor)
        return;

    m_content->layout()->activate();
    const int desired_card = m_content->sizeHint().height() + 4;
    QWidget *main_window = parentWidget() ? parentWidget()->window() : nullptr;
    const int top = anchor->mapToGlobal(QPoint(0, 0)).y();
    const int main_bottom = main_window
                                ? main_window->mapToGlobal(QPoint(0, main_window->height())).y()
                                : top + 600;
    const int available = qMax(140, main_bottom - top);
    setFixedHeight(qMin(desired_card, available));

    const QPoint top_right = anchor->mapToGlobal(QPoint(anchor->width(), 0));
    move(top_right);
    show();
    raise();
    activateWindow();
}
