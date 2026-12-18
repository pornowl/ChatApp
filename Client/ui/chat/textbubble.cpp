#include "textbubble.h"
#include "ui_textbubble.h"
#include "ui/profile/avatar.h"
#include "filemessagewidget.h"
#include "ui/common/theme.h"

#include <QImage>
#include <QPixmap>
#include <QPixmapCache>
#include <QCryptographicHash>
#include <QGraphicsDropShadowEffect>
#include <QDialog>
#include <QScreen>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QVBoxLayout>
#include <QResizeEvent>
#include <QTextDocument>
#include <QTextEdit>
#include <QTextOption>
#include <QTimer>
#include <QWheelEvent>
#include <QtMath>

namespace
{
// 文本气泡正文：QTextEdit 支持在任意字符处换行，避免超长英文/URL
// 把整个聊天内容区撑宽。高度由当前宽度下的文档高度决定。
class BubbleTextEdit : public QTextEdit
{
public:
    explicit BubbleTextEdit(QWidget *parent = nullptr) : QTextEdit(parent)
    {
        setReadOnly(true);
        setAcceptRichText(false);
        setFrameShape(QFrame::NoFrame);
        setLineWrapMode(QTextEdit::WidgetWidth);
        setWordWrapMode(QTextOption::WrapAnywhere);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        document()->setDocumentMargin(8);
        // 气泡只按正文宽度占位，不要被下方的时间/状态标签拉宽
        setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        setContentsMargins(0, 0, 0, 0);
        setMinimumWidth(0);
        setFocusPolicy(Qt::NoFocus);
        viewport()->setStyleSheet(QStringLiteral("background:transparent;"));
        connect(document(), &QTextDocument::contentsChanged, this, [this]() { updateHeight(); });
    }

    void updateHeight()
    {
        const int padding = contentsMargins().top() + contentsMargins().bottom();
        const int h = qMax(20, qCeil(document()->size().height()) + padding);
        if (height() != h)
            setFixedHeight(h);
    }

    QSize sizeHint() const override
    {
        const int margins_x = contentsMargins().left() + contentsMargins().right();
        const int margins_y = contentsMargins().top() + contentsMargins().bottom();
        QTextDocument *probe = document()->clone();
        probe->setTextWidth(-1);
        int w = qMax(20, qCeil(probe->idealWidth())) + margins_x;
        w = qMin(w, maximumWidth());
        probe->setTextWidth(qMax(1, w - margins_x));
        const int h = qMax(20, qCeil(probe->size().height()) + margins_y);
        delete probe;
        return QSize(w, h);
    }

    QSize minimumSizeHint() const override
    {
        return QSize(0, 20);
    }

    bool hasHeightForWidth() const override { return false; }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QTextEdit::resizeEvent(event);
        updateHeight();
    }

    // 只读文本仍然允许鼠标拖动选择/复制，但滚轮交还给聊天滚动区。
    void wheelEvent(QWheelEvent *event) override
    {
        event->ignore();
    }
};

// 看大图的窗口：点一下或按 Esc 就关
class ImageDialog : public QDialog
{
public:
    using QDialog::QDialog;

protected:
    void mousePressEvent(QMouseEvent *) override { accept(); }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Escape)
            accept();
        else
            QDialog::keyPressEvent(e);
    }
};
}   // namespace

TextBubble::TextBubble(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TextBubble)
{
    ui->setupUi(this);

    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

    m_row = new QHBoxLayout(this);
    m_row->setContentsMargins(8, 4, 8, 4);
    m_row->setSpacing(8);

    m_avatar = new QLabel(this);
    m_avatar->setObjectName(QStringLiteral("labelAvatar"));
    m_avatar->setFixedSize(36, 36);
    m_avatar->setAlignment(Qt::AlignCenter);
    m_avatar->setStyleSheet(QStringLiteral("background:transparent; border:none;"));

    m_col = new QVBoxLayout;
    m_col->setSpacing(2);
    m_col->setContentsMargins(0, 0, 0, 0);

    m_name = new QLabel(this);
    m_name->setObjectName(QStringLiteral("labelName"));
    m_name->setTextFormat(Qt::PlainText);

    m_time = new QLabel(this);
    m_time->setObjectName(QStringLiteral("labelTime"));
    m_time->setTextFormat(Qt::PlainText);
    m_time->setVisible(false);   // 没有时间就不占位

    m_col->addWidget(m_name);
    m_col->addWidget(m_time);
    m_col->addStretch(1);

    m_row->addWidget(m_avatar);
    m_row->addLayout(m_col);
    m_row->addStretch(1);

    applyTheme();
    connect(&AppTheme::instance(), &AppTheme::modeChanged, this, [this](AppTheme::Mode)
    {
        applyTheme();
    });
}

TextBubble::~TextBubble()
{
    delete ui;
}

void TextBubble::applyTheme()
{
    const AppTheme &t = AppTheme::instance();
    m_name->setStyleSheet(QStringLiteral("color:%1; font-size:11px;")
                              .arg(t.css(t.textSecondary())));
    updateContentStyle();
    m_time->setStyleSheet(QStringLiteral("color:%1; font-size:11px;")
                              .arg(t.css(t.mutedText())));
}

void TextBubble::updateContentStyle()
{
    if (!m_content)
        return;
    if (m_body == Body::File)
        static_cast<FileMessageWidget *>(m_content)->applyTheme();
    else if (m_body == Body::ShortText || m_body == Body::WrappedText)
    {
        const auto &t = AppTheme::instance();
        m_content->setStyleSheet(QStringLiteral(
            "#labelText { background:%1; border:none; border-radius:8px; color:%2; padding:0px; }")
            .arg(t.css(m_is_self ? t.bubbleSelf() : t.bubbleOther()), t.css(t.bubbleText())));
    }
}

void TextBubble::replaceContent(QWidget *content, Body type)
{
    // 始终只保留一种正文。附件预览到达后，旧卡片可能仍在处理点击事件。
    if (m_content)
    {
        m_col->removeWidget(m_content);
        m_content->hide();
        m_content->deleteLater();
        m_fullImage = {};
    }
    m_body = type;
    m_content = content;
    m_col->insertWidget(1, content, 0, m_is_self ? Qt::AlignRight : Qt::AlignLeft);
    updateContentStyle();
    content->show();
}

void TextBubble::setText(const QString &text, int maxw)
{
    // 一行能容纳的短消息无需 QTextEdit 的视口和滚动条。
    if (!text.contains('\n') && !text.contains('\r') && maxw > 0
        && fontMetrics().horizontalAdvance(text) + 16 <= maxw)
    {
        auto *label = new QLabel(this);
        label->setObjectName(QStringLiteral("labelText"));
        label->setTextFormat(Qt::PlainText);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        label->setMargin(8);
        label->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        label->setText(text);
        replaceContent(label, Body::ShortText);
    }
    else
        setWrappedText(text);
    setMaxContentWidth(maxw);
}

void TextBubble::setWrappedText(const QString &text)
{
    auto *editor = new BubbleTextEdit(this);
    editor->setObjectName(QStringLiteral("labelText"));
    editor->setPlainText(text);
    replaceContent(editor, Body::WrappedText);
}

void TextBubble::setAttachment(const QString &id, const QString &name, qint64 size,
                               bool preview_image, int maxw)
{
    m_fileId = id;
    m_fileName = name;
    m_previewImage = preview_image;
    auto *file = new FileMessageWidget(m_is_self, this);
    file->setFile(id, name, size, m_is_self);
    connect(file, &FileMessageWidget::downloadRequested, this, [this]()
    {
        emit fileClicked(m_fileId, m_fileName);
    });
    replaceContent(file, Body::File);
    setMaxContentWidth(maxw);
}

void TextBubble::setHeader(const QString &from, const QDateTime &time, bool is_self,
                           const QString &avatar)
{
    m_is_self = is_self;
    const auto alignment = is_self ? Qt::AlignRight : Qt::AlignLeft;
    m_name->setText(from);
    m_name->setAlignment(alignment);
    m_time->setAlignment(alignment);
    if (m_content)
        m_col->setAlignment(m_content, alignment);

    m_timeText = time.toString("HH:mm");
    refreshTimeLabel();

    m_row->setDirection(is_self ? QBoxLayout::RightToLeft : QBoxLayout::LeftToRight);
    setAvatar(avatar, from);
    updateContentStyle();
}

void TextBubble::showImage(const QString &base64, int maxw)
{
    const auto img = QImage::fromData(QByteArray::fromBase64(base64.toLatin1()));
    if (img.isNull())
    {
        setText(QStringLiteral("[图片]"), maxw);
        return;
    }
    setMaxContentWidth(maxw);
    setImage(img);
}

bool TextBubble::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_content && event->type() == QEvent::MouseButtonRelease)
    {
        showFullImage();
        return true;
    }

    return QWidget::eventFilter(watched, event);
}

void TextBubble::showFullImage()
{
    if (m_fullImage.isNull())
        return;

    auto *dlg = new ImageDialog(window());
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(QStringLiteral("查看图片"));
    dlg->setStyleSheet(QStringLiteral("background:#1e1e1e;"));

    auto *label = new QLabel(dlg);
    label->setAlignment(Qt::AlignCenter);

    QSize target = m_fullImage.size();
    const QScreen *screen = QGuiApplication::screenAt(mapToGlobal(rect().center()));
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (screen)
        target.scale(screen->availableGeometry().size() * 0.8, Qt::KeepAspectRatio);

    label->setPixmap(QPixmap::fromImage(
        m_fullImage.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation)));

    auto *layout = new QVBoxLayout(dlg);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(label);

    dlg->resize(target);
    dlg->show();
}

void TextBubble::setImageBytes(const QByteArray &raw)
{
    QImage img;
    img.loadFromData(raw);
    setImage(img);
}

void TextBubble::setImage(const QImage &img)
{
    if (img.isNull())
        return;

    auto *image = m_body == Body::Image ? static_cast<QLabel *>(m_content) : nullptr;
    if (!image)
    {
        image = new QLabel(this);
        image->setObjectName(QStringLiteral("labelImage"));
        image->setCursor(Qt::PointingHandCursor);
        image->setToolTip(QStringLiteral("点击查看大图"));
        image->installEventFilter(this);
        replaceContent(image, Body::Image);
    }
    m_fullImage = img;
    const int width = m_maxContentWidth > 0 ? qMin(m_maxContentWidth, 240) : 240;
    // 小图直接共享原图像素，避免为几十像素的图片分配放大后的位图。
    const auto preview = img.width() <= width && img.height() <= width * 2
        ? img : img.scaled(width, width * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    // 保留原来的展示尺寸，小图仅在绘制时放大。
    image->setScaledContents(true);
    image->setFixedSize(img.size().scaled(width, width * 2, Qt::KeepAspectRatio));
    image->setPixmap(QPixmap::fromImage(preview));
}

void TextBubble::flashHighlight()
{
    auto *target = m_content;
    if (!target)
        return;

    QColor glow = AppTheme::instance().accent();
    glow.setAlpha(190);

    auto *effect = new QGraphicsDropShadowEffect(target);
    effect->setBlurRadius(28);
    effect->setOffset(0, 0);
    effect->setColor(glow);
    target->setGraphicsEffect(effect);

    // 连续点击时只让最后一次高亮生效
    const int generation = ++m_flashGeneration;
    QTimer::singleShot(1400, target, [this, target, generation]()
    {
        if (generation == m_flashGeneration)
            target->setGraphicsEffect(nullptr);
    });
}

void TextBubble::setStatus(const QString &status)
{
    m_status = status;
    refreshTimeLabel();
}

void TextBubble::setFileDownloaded()
{
    if (auto *file = qobject_cast<FileMessageWidget *>(m_content))
        file->setDownloaded();
}

void TextBubble::setMaxContentWidth(int maxw)
{
    if (maxw <= 0)
        return;

    m_maxContentWidth = maxw;
    if (m_content && m_body != Body::Image)
    {
        // 窗口缩窄后只升级一次，避免拖动窗口时来回销毁控件。
        if (m_body == Body::ShortText && m_content->sizeHint().width() > maxw)
            setWrappedText(static_cast<QLabel *>(m_content)->text());
        m_content->setMinimumWidth(0);
        m_content->setMaximumWidth(maxw);
        m_content->updateGeometry();
    }
    if (m_col)
        m_col->invalidate();
    if (m_row)
        m_row->invalidate();
    updateGeometry();
}

void TextBubble::setAvatar(const QString &name, const QString &fallback_text)
{
    const auto ratio = m_avatar->devicePixelRatioF();
    const auto size = m_avatar->width();
    // 缓存键不持有用户上传的整段 Base64，尺寸、缩放和缺省字样均参与区分。
    const auto source = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex();
    const auto key = QStringLiteral("bubble-avatar/%1/%2/%3/%4")
                         .arg(size).arg(ratio).arg(QString::fromLatin1(source), fallback_text.left(1));
    QPixmap avatar;
    if (!QPixmapCache::find(key, &avatar))
    {
        avatar = Avatar::pixmap(name, size, fallback_text, ratio);
        QPixmapCache::insert(key, avatar);
    }
    m_avatar->setPixmap(avatar);
}

void TextBubble::setSenderProfile(const QString &name, const QString &avatar)
{
    if (m_name && !name.isEmpty())
        m_name->setText(name);
    setAvatar(avatar, name);
}

void TextBubble::refreshTimeLabel()
{
    QString text = m_timeText;
    if (!m_status.isEmpty())
        text = text.isEmpty() ? m_status : text + QStringLiteral(" · ") + m_status;

    m_time->setText(text);
    m_time->setVisible(!text.isEmpty());
}
