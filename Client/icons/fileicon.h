
#ifndef FILEICON_H
#define FILEICON_H

#include <QWidget>
#include <QColor>

enum class FileType
{
    Generic,    // 通用文件
    PDF,        // PDF 文件
    Word,       // Word 文档
    Excel,      // Excel 表格
    Archive,    // 压缩文件
    Image,      // 图片
    Video       // 视频
};

class FileIcon : public QWidget
{
    Q_OBJECT

public:
    explicit FileIcon(FileType type = FileType::Generic,
                      QWidget *parent = nullptr);

    // 修改文件类型
    void setFileType(FileType type);

    // 获取文件类型
    FileType fileType() const;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    // 获取文件类型对应的颜色
    QColor getTypeColor() const;

    // 获取文件类型对应的文字
    QString getTypeText() const;

private:
    FileType m_type;
};

#endif // FILEICON_H
