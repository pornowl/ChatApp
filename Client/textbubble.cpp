#include "textbubble.h"
#include "ui_textbubble.h"
#include "avatar.h"
#include "theme.h"

#include <QImage>
#include <QPixmap>
#include <QDialog>
#include <QScreen>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QVBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
QString humanSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / 1024.0 / 1024.0, 'f', 1));
}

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

    m_text = new QLabel(this);
    m_text->setObjectName(QStringLiteral("labelText"));
    m_text->setWordWrap(true);  // 自动换行
    m_text->setTextInteractionFlags(Qt::TextSelectableByMouse); // 能选中复制
    m_text->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    m_text->setStyleSheet("background:#eef1f5; border-radius:8px; padding:8px 10px; color:#222;");

    // 图片消息用这个 label 显示（默认隐藏）
    m_image = new QLabel(this);
    m_image->setObjectName(QStringLiteral("labelImage"));
    m_image->setStyleSheet("border-radius:8px;");
    m_image->setVisible(false);
    m_image->setCursor(Qt::PointingHandCursor);
    m_image->setToolTip(QStringLiteral("点击查看大图"));
    m_image->installEventFilter(this);

    // 文件消息（kind=2）用这个 label
    m_file = new QLabel(this);
    m_file->setObjectName(QStringLiteral("labelFile"));
    m_file->setStyleSheet("background:#eef1f5; border-radius:8px; padding:8px 12px; color:#222;");
    m_file->setCursor(Qt::PointingHandCursor);
    m_file->setToolTip(QStringLiteral("点击下载"));
    m_file->setVisible(false);
    m_file->installEventFilter(this);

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
        "background:%1; border-radius:8px; padding:8px 10px; color:%2;")
        .arg(t.css(m_is_self ? t.bubbleSelf() : t.bubbleOther()),
             t.css(t.bubbleText())));
    m_file->setStyleSheet(QStringLiteral(
        "background:%1; border-radius:8px; padding:8px 12px; color:%2;")
        .arg(t.css(m_is_self ? t.bubbleSelf() : t.bubbleOther()),
             t.css(t.bubbleText())));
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
        m_file->setText(QStringLiteral("📄  %1\n%2").arg(m_fileName, humanSize(size)));
        m_file->setVisible(true);
        m_file->setMaximumWidth(maxw);
    }
    else if (kind == 1)
    {
        showImage(text, maxw);
    }
    else
    {
        m_text->setText(text);
        m_text->setMaximumWidth(maxw);      // 关键：不设的话长文本会把滚动区撑宽
    }

    m_name->setText(from);
    m_name->setAlignment(is_self ? Qt::AlignRight : Qt::AlignLeft);
    m_time->setAlignment(is_self ? Qt::AlignRight : Qt::AlignLeft);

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
        m_text->setText(QStringLiteral("[图片]"));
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

    if (watched == m_file && event->type() == QEvent::MouseButtonRelease)
    {
        emit fileClicked(m_fileId, m_fileName);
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

void TextBubble::setStatus(const QString &status)
{
    m_status = status;
    refreshTimeLabel();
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
