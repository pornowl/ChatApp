#include "fileicon.h"

#include <QPainter>
#include <QPainterPath>
#include <QFont>

// 构造函数
FileIcon::FileIcon(FileType type, QWidget *parent)
    : QWidget(parent),
    m_type(type)
{
    setFixedSize(56, 64);
}

// 修改文件类型
void FileIcon::setFileType(FileType type)
{
    if (m_type == type)
        return;

    m_type = type;
    update();
}

// 获取文件类型
FileType FileIcon::fileType() const
{
    return m_type;
}

// 获取文件类型对应的颜色
QColor FileIcon::getTypeColor() const
{
    switch (m_type)
    {
    case FileType::PDF:
        return QColor("#E74C3C");

    case FileType::Word:
        return QColor("#2878D0");

    case FileType::Excel:
        return QColor("#21A366");

    case FileType::Archive:
        return QColor("#E5A000");

    case FileType::Image:
        return QColor("#9B59B6");

    case FileType::Video:
        return QColor("#6366F1");

    default:
        return QColor("#8492A6");
    }
}

// 获取文件类型对应的文字
QString FileIcon::getTypeText() const
{
    switch (m_type)
    {
    case FileType::PDF:
        return "PDF";

    case FileType::Word:
        return "DOC";

    case FileType::Excel:
        return "XLS";

    case FileType::Archive:
        return "ZIP";

    case FileType::Image:
        return "IMG";

    case FileType::Video:
        return "VIDEO";

    default:
        return "FILE";
    }
}

// 绘制图标
void FileIcon::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // 1. 绘制文件主体
    QPainterPath filePath;

    filePath.moveTo(12, 5);
    filePath.lineTo(34, 5);
    filePath.lineTo(48, 19);
    filePath.lineTo(48, 59);
    filePath.lineTo(12, 59);
    filePath.closeSubpath();

    painter.setPen(QPen(QColor("#64748B"), 1.8));
    painter.setBrush(QColor("#FFFFFF"));
    painter.drawPath(filePath);

    // 2. 绘制右上角折页
    QPainterPath foldPath;

    foldPath.moveTo(34, 5);
    foldPath.lineTo(34, 19);
    foldPath.lineTo(48, 19);
    foldPath.closeSubpath();

    painter.setPen(QPen(QColor("#64748B"), 1.5));
    painter.setBrush(QColor("#DBEAFE"));
    painter.drawPath(foldPath);

    // 3. 绘制文件内部横线
    painter.setPen(QPen(QColor("#94A3B8"),
                        1.8,
                        Qt::SolidLine,
                        Qt::RoundCap));

    painter.drawLine(20, 27, 40, 27);
    painter.drawLine(20, 33, 40, 33);

    // 4. 绘制底部文件类型标识
    QRectF badgeRect(15, 42, 30, 13);

    painter.setPen(Qt::NoPen);
    painter.setBrush(getTypeColor());

    painter.drawRoundedRect(badgeRect, 2, 2);

    // 5. 绘制文件类型文字
    painter.setPen(Qt::white);

    QFont font = painter.font();
    font.setPixelSize(8);
    font.setBold(true);

    painter.setFont(font);

    painter.drawText(badgeRect,
                     Qt::AlignCenter,
                     getTypeText());
}
