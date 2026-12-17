#include "chatcomposer.h"
#include "ui/common/theme.h"

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QGridLayout>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QTextEdit>
#include <QToolButton>

ChatComposer::ChatComposer(QTextEdit *input, QPushButton *send, QPushButton *emoji,
                           QPushButton *image, QPushButton *file)
    : QObject(input), m_input(input), m_emoji(emoji)
{
    input->installEventFilter(this);
    connect(send, &QPushButton::clicked, this, &ChatComposer::submit);
    connect(emoji, &QPushButton::clicked, this, &ChatComposer::toggleEmojiPanel);
    connect(image, &QPushButton::clicked, this, &ChatComposer::chooseImage);
    connect(file, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(m_input, tr("选择文件"));
        if (!path.isEmpty())
            emit fileSelected(path);
    });
    for (auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto *shortcut = new QShortcut(QKeySequence(Qt::CTRL | key), input);
        connect(shortcut, &QShortcut::activated, this, &ChatComposer::submit);
    }

    // 连续输入时限制通知频率，停止输入时间从最后一次编辑开始计算。
    m_idle.setSingleShot(true);
    m_throttle.setSingleShot(true);
    connect(&m_idle, &QTimer::timeout, this, [this] { emit typingChanged(false); });
    connect(input, &QTextEdit::textChanged, this, [this] {
        if (m_input->toPlainText().isEmpty())
            return;
        m_idle.start(1800);
        if (!m_throttle.isActive()) {
            m_throttle.start(1500);
            emit typingChanged(true);
        }
    });
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, &ChatComposer::applyTheme);
}

void ChatComposer::reset()
{
    m_idle.stop();
    m_throttle.stop();
    m_input->clear();
    if (m_emoji_panel)
        m_emoji_panel->hide();
}

void ChatComposer::submit()
{
    const auto text = m_input->toPlainText().trimmed();
    if (text.isEmpty())
        return;
    if (m_send && !m_send(text))
        return;
    emit textSubmitted(text);
    m_input->clear();
}

void ChatComposer::chooseImage()
{
    const QString path = QFileDialog::getOpenFileName(
        m_input, QStringLiteral("选择图片"), QString(),
        QStringLiteral("图片 (*.png *.jpg *.jpeg *.bmp *.gif)"));
    if (path.isEmpty())
        return;

    QImage img(path);
    if (img.isNull())
    {
        QMessageBox::warning(m_input, QStringLiteral("发送图片"), QStringLiteral("这个文件读不出来"));
        return;
    }

    emit imageSubmitted(img, path);
}

bool ChatComposer::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_input && event->type() == QEvent::KeyPress)
    {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->matches(QKeySequence::Paste))
        {
            const QMimeData *data = QGuiApplication::clipboard()->mimeData();
            if (data && data->hasImage())
            {
                const QImage img = qvariant_cast<QImage>(data->imageData());
                if (!img.isNull())
                {
                    emit imageSubmitted(img, {});
                    return true;
                }
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

void ChatComposer::toggleEmojiPanel()
{
    if (!m_emoji_panel)
        buildEmojiPanel();

    if (m_emoji_panel->isVisible())
    {
        m_emoji_panel->hide();
        return;
    }

    m_emoji_panel->adjustSize();
    const QPoint anchor = m_emoji->mapToGlobal(QPoint(0, -m_emoji_panel->height() - 6));
    m_emoji_panel->move(anchor);
    m_emoji_panel->show();
}

void ChatComposer::buildEmojiPanel()
{
    static const QStringList emojis = {
        QStringLiteral("😀"), QStringLiteral("😃"), QStringLiteral("😄"), QStringLiteral("😁"),
        QStringLiteral("😆"), QStringLiteral("😅"), QStringLiteral("😂"), QStringLiteral("🤣"),
        QStringLiteral("😊"), QStringLiteral("😇"), QStringLiteral("🙂"), QStringLiteral("🙃"),
        QStringLiteral("😉"), QStringLiteral("😍"), QStringLiteral("🥰"), QStringLiteral("😘"),
        QStringLiteral("😜"), QStringLiteral("😝"), QStringLiteral("🤪"), QStringLiteral("🤨"),
        QStringLiteral("😎"), QStringLiteral("🥳"), QStringLiteral("😏"), QStringLiteral("😒"),
        QStringLiteral("😞"), QStringLiteral("😔"), QStringLiteral("😟"), QStringLiteral("😕"),
        QStringLiteral("🙁"), QStringLiteral("😣"), QStringLiteral("😖"), QStringLiteral("😫"),
        QStringLiteral("😩"), QStringLiteral("🥺"), QStringLiteral("😢"), QStringLiteral("😭"),
        QStringLiteral("😤"), QStringLiteral("😠"), QStringLiteral("😡"), QStringLiteral("🤯"),
        QStringLiteral("😳"), QStringLiteral("😱"), QStringLiteral("😨"), QStringLiteral("😰"),
        QStringLiteral("🤔"), QStringLiteral("🤭"), QStringLiteral("🤫"), QStringLiteral("🤥"),
        QStringLiteral("😴"), QStringLiteral("🤤"), QStringLiteral("😷"), QStringLiteral("🤒"),
        QStringLiteral("👍"), QStringLiteral("👎"), QStringLiteral("👌"), QStringLiteral("✌️"),
        QStringLiteral("🙌"), QStringLiteral("🙏"), QStringLiteral("💪"), QStringLiteral("👋"),
        QStringLiteral("❤️"), QStringLiteral("💔"), QStringLiteral("💯"), QStringLiteral("🔥"),
        QStringLiteral("🐶"), QStringLiteral("🎉"), QStringLiteral("🎁"), QStringLiteral("🌹"),
        QStringLiteral("🍺"), QStringLiteral("☕"), QStringLiteral("🍚"), QStringLiteral("🌙"),
        QStringLiteral("🐱"), QStringLiteral("🐷"), QStringLiteral("🐔"),
    };

    m_emoji_panel = new QWidget(m_input, Qt::Popup);
    m_emoji_panel->setObjectName(QStringLiteral("emojiPanel"));
    m_emoji_panel->setFixedSize(236, 210);

    auto *panel_layout = new QVBoxLayout(m_emoji_panel);
    panel_layout->setContentsMargins(1, 1, 1, 1);
    panel_layout->setSpacing(0);

    auto *scroll = new QScrollArea(m_emoji_panel);
    scroll->setObjectName(QStringLiteral("emojiScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setAlignment(Qt::AlignTop);
    panel_layout->addWidget(scroll);

    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("emojiContent"));
    auto *grid = new QGridLayout(content);
    grid->setContentsMargins(6, 6, 6, 6);
    grid->setSpacing(2);
    grid->setAlignment(Qt::AlignTop);
    grid->setSizeConstraint(QLayout::SetMinAndMaxSize);

    QFont emoji_font(QStringLiteral("Segoe UI Emoji"));
    emoji_font.setPointSize(12);

    constexpr int kColumns = 7;
    int index = 0;
    for (const QString &e : emojis)
    {
        auto *btn = new QToolButton(content);
        btn->setText(e);
        btn->setFont(emoji_font);
        btn->setAutoRaise(true);
        btn->setFixedSize(28, 28);

        connect(btn, &QToolButton::clicked, this, [this, e]()
        {
            QTextCursor cursor = m_input->textCursor();
            cursor.insertText(e);
            m_input->setTextCursor(cursor);
        });

        grid->addWidget(btn, index / kColumns, index % kColumns);
        ++index;
    }

    scroll->setWidget(content);
    applyTheme();
}

void ChatComposer::applyTheme()
{
    const auto &t = AppTheme::instance();
    if (m_emoji_panel)
    {
        m_emoji_panel->setStyleSheet(QStringLiteral(
            "QWidget#emojiPanel { background:%1; border:1px solid %2; border-radius:8px; }"
            "QScrollArea#emojiScroll { border:none; background:transparent; }"
            "QWidget#emojiContent { background:transparent; }"
            "QToolButton { border:none; background:transparent; }"
            "QToolButton:hover { background:%3; border-radius:5px; }"
            "QScrollBar:vertical { background:transparent; width:7px; margin:2px; }"
            "QScrollBar::handle:vertical { background:%4; border-radius:3px; min-height:24px; }"
            "QScrollBar::handle:vertical:hover { background:%5; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }")
            .arg(t.css(t.panelBg()), t.css(t.borderColor()), t.css(t.hoverBg()),
                 t.css(t.textSecondary().lighter(135)),
                 t.css(t.textSecondary())));
    }
}
