#include "textbubble.h"
#include "ui_textbubble.h"
#include "avatar.h"
#include "filemessagewidget.h"
#include "theme.h"

#include <QImage>
#include <QPixmap>
#include <QGraphicsDropShadowEffect>
#include <QDialog>
#include <QScreen>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QVBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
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
    m_avatar->setStyleSheet("background:#cfd8e3; border-radius:18px; color:#445;");

    m_col = new QVBoxLayout;
    m_col->setSpacing(2);
    m_col->setContentsMargins(0, 0, 0, 0);

    m_name = new QLabel(this);
    m_name->setObjectName(QStringLiteral("labelName"));
    m_name->setStyleSheet("color:#888; font-size:11px");

    m_text = new BubbleTextEdit(this);
    m_text->setObjectName(QStringLiteral("labelText"));

    // 图片消息用这个 label 显示（默认隐藏）
    m_image = new QLabel(this);
    m_image->setObjectName(QStringLiteral("labelImage"));
    m_image->setStyleSheet("border-radius:8px;");
    m_image->setVisible(false);
    m_image->setCursor(Qt::PointingHandCursor);
    m_image->setToolTip(QStringLiteral("点击查看大图"));
    m_image->installEventFilter(this);

    // 文件消息（kind=2）：FileIcon + 文件名 / 大小 / 类型
    m_file = new FileMessageWidget(false, this);
    m_file->setVisible(false);
    connect(m_file, &FileMessageWidget::downloadRequested, this, [this]()
    {
        emit fileClicked(m_fileId, m_fileName);
    });

    // 时间：之前在 setMessage() 里直接用了，但从来没 new 过，一调用就是空指针崩溃
    m_time = new QLabel(this);
    m_time->setObjectName(QStringLiteral("labelTime"));
    m_time->setStyleSheet("color:#9aa0a6; font-size:11px;");
    m_time->setVisible(false);   // 没有时间就不占位

    m_col->addWidget(m_name);
    m_col->addWidget(m_image);
    m_col->addWidget(m_file);
    m_col->addWidget(m_text);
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
    m_avatar->setStyleSheet(QStringLiteral(
        "background:%1; border-radius:18px; color:%2;")
        .arg(t.css(t.hoverBg()), t.css(t.textSecondary())));
    m_name->setStyleSheet(QStringLiteral("color:%1; font-size:11px;")
                              .arg(t.css(t.textSecondary())));
    m_text->setStyleSheet(QStringLiteral(
        "QTextEdit#labelText { background:%1; border:none; border-radius:8px; color:%2; padding:0px; }")
        .arg(t.css(m_is_self ? t.bubbleSelf() : t.bubbleOther()),
             t.css(t.bubbleText())));
    if (m_file)
        m_file->applyTheme();
    m_image->setStyleSheet(QStringLiteral("border-radius:8px;"));
    m_time->setStyleSheet(QStringLiteral("color:%1; font-size:11px;")
                              .arg(t.css(t.mutedText())));
}

void TextBubble::setMessage(const QString &from, const QString &text,
                            const QDateTime &time, bool is_self, int maxw, int kind)
{
    m_is_self = is_self;
    if (kind == 2)
    {
        m_text->setVisible(false);

        const QJsonObject meta = QJsonDocument::fromJson(text.toUtf8()).object();
        m_fileId = meta.value(QStringLiteral("id")).toString();
        m_fileName = meta.value(QStringLiteral("name")).toString();

        const qint64 size = static_cast<qint64>(meta.value(QStringLiteral("size")).toDouble());
        m_file->setFile(m_fileId, m_fileName, size, is_self);
        m_file->setVisible(true);
        setMaxContentWidth(maxw);
    }
    else if (kind == 1)
    {
        showImage(text, maxw);
    }
    else
    {
        m_text->setPlainText(text);
        setMaxContentWidth(maxw);      // 关键：不设的话长文本会把滚动区撑宽
    }

    m_name->setText(from);
    m_name->setAlignment(is_self ? Qt::AlignRight : Qt::AlignLeft);
    m_time->setAlignment(is_self ? Qt::AlignRight : Qt::AlignLeft);
    // 气泡正文靠发言者一侧，宽度保持为正文自身宽度；时间/状态标签另占一行。
    m_col->setAlignment(m_text, is_self ? Qt::AlignRight : Qt::AlignLeft);

    if (time.isValid())
    {
        m_timeText = time.toString("HH:mm");
        m_time->setVisible(true);
    }
    else
    {
        m_timeText.clear();
    }
    refreshTimeLabel();

    if (is_self)
    {
        // 一行代码镜像整行：头像跑到右边、气泡右对齐
        m_row->setDirection(QBoxLayout::RightToLeft);
        m_avatar->setText(QStringLiteral("我"));
    }
    else
    {
        m_row->setDirection(QBoxLayout::LeftToRight);
        m_avatar->setText(from.isEmpty() ? QStringLiteral("?") : from.left(1));
    }
    applyTheme();
}

void TextBubble::showImage(const QString &base64, int maxw)
{
    m_text->setVisible(false);

    QImage img;
    img.loadFromData(QByteArray::fromBase64(base64.toLatin1()));

    if (img.isNull())
    {
        m_image->setVisible(false);
        m_text->setPlainText(QStringLiteral("[图片]"));
        m_text->setMaximumWidth(maxw);
        m_text->setVisible(true);
        return;
    }

    const int w = qBound(80, qMin(maxw, 240), 240);
    m_fullImage = img;
    const QPixmap pm = QPixmap::fromImage(
        img.scaled(w, w * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation));

    m_image->setPixmap(pm);
    m_image->setVisible(true);
}

bool TextBubble::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_image && event->type() == QEvent::MouseButtonRelease)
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
    if (img.isNull())
        return;

    m_image->setPixmap(QPixmap::fromImage(
        img.scaled(240, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    m_fullImage = img;
    m_image->setVisible(true);

    if (m_file)
        m_file->setVisible(false);
    m_text->setVisible(false);
}

void TextBubble::flashHighlight()
{
    // 刚重建出来的气泡还没完成 show，isVisible() 会返回 false；
    // 这里按“有没有被显式隐藏”挑当前真正承载消息内容的控件
    QWidget *target = nullptr;
    if (m_text && !m_text->isHidden())
        target = m_text;
    else if (m_image && !m_image->isHidden())
        target = m_image;
    else if (m_file && !m_file->isHidden())
        target = m_file;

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
    QTimer::singleShot(1400, this, [this, target, generation]()
    {
        if (generation == m_flashGeneration && target)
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
    if (m_file)
        m_file->setDownloaded();
}

void TextBubble::setMaxContentWidth(int maxw)
{
    if (maxw <= 0)
        return;

    m_maxContentWidth = maxw;
    if (m_text)
    {
        m_text->setMinimumWidth(0);
        m_text->setMaximumWidth(maxw);
        m_text->updateGeometry();
    }
    if (m_file)
    {
        m_file->setMinimumWidth(0);
        m_file->setMaximumWidth(maxw);
        m_file->updateGeometry();
    }
    if (m_col)
        m_col->invalidate();
    if (m_row)
        m_row->invalidate();
    updateGeometry();
}

void TextBubble::setAvatar(const QString &name, const QString &fallback_text)
{
    if (!m_avatar)
        return;

    m_avatar->setText(QString());
    m_avatar->setPixmap(Avatar::pixmap(name, m_avatar->width(), fallback_text));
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
