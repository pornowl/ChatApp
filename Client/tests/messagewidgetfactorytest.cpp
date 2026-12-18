#include <QtTest>
#include <QTextEdit>
#include "factories/messagewidgetfactory.h"
#include "textbubble.h"
#include "filemessagewidget.h"

namespace Factory = MessageWidgetFactory;

class MessageWidgetFactoryTest : public QObject
{
    Q_OBJECT

    static QByteArray png()
    {
        QImage image(4, 3, QImage::Format_RGB32);
        image.fill(Qt::red);
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return buffer.data();
    }

private slots:
    void textAndSender()
    {
        QWidget parent;
        Factory::Options options;
        options.sender = "Alice";
        options.senderId = 42;
        options.maxWidth = 210;
        options.self = true;
        options.time = QDateTime::currentDateTime();
        options.status = "sent";
        const QString text = "<b>plain text</b>";
        auto *bubble = Factory::create(text, 0, options, &parent);
        QCOMPARE(bubble->parentWidget(), &parent);
        QCOMPARE(bubble->senderId(), 42);
        auto *label = bubble->findChild<QLabel *>("labelText");
        QVERIFY(label);
        QCOMPARE(label->textFormat(), Qt::PlainText);
        QCOMPARE(label->text(), text);
        QCOMPARE(label->maximumWidth(), 210);
        QCOMPARE(Factory::previewText(text, 0), text);
        bool status = false;
        for (auto *label : bubble->findChildren<QLabel *>())
            status |= label->text().contains("sent");
        QVERIFY(status);
    }

    void files_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("asFile");
        QTest::addColumn<bool>("preview");
        QTest::newRow("jpeg") << "x.JPEG" << false << true;
        QTest::newRow("jpg") << "x.jpg" << false << true;
        QTest::newRow("png") << "x.PnG" << false << true;
        QTest::newRow("gif") << "x.gif" << false << true;
        QTest::newRow("webp") << "x.webp" << false << true;
        QTest::newRow("forced") << "x.png" << true << false;
        QTest::newRow("document") << "x.jpg.pdf" << false << false;
    }

    void files()
    {
        QFETCH(QString, name);
        QFETCH(bool, asFile);
        QFETCH(bool, preview);
        const QJsonObject meta{{"name", name}, {"id", "abc"}, {"size", 400}, {"as_file", asFile}};
        const QString body = QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact));
        QWidget parent;
        auto *bubble = Factory::create(body, 2, {}, &parent);
        QCOMPARE(bubble->fileId(), QString("abc"));
        QCOMPARE(bubble->fileName(), name);
        QCOMPARE(bubble->isImageAttachment(), preview);
        auto *file = bubble->findChild<FileMessageWidget *>();
        QVERIFY(file && !file->isHidden());
        QCOMPARE(file->fileId(), QString("abc"));
        const QString expected = preview ? QStringLiteral("[图片]") : QStringLiteral("[文件] ") + name;
        QCOMPARE(Factory::previewText(body, 2), expected);
        QCOMPARE(Factory::storedPreview(body), expected);
        QCOMPARE(Factory::previewText(body, 0), body);
        if (preview)
        {
            bubble->setImageBytes("invalid");
            QVERIFY(!file->isHidden());
            bubble->setImageBytes(png());
            QVERIFY(file->isHidden());
        }
    }

    void base64AndFallback()
    {
        QWidget parent;
        const QString body = QString::fromLatin1(png().toBase64());
        auto *image = Factory::create(body, 1, {}, &parent);
        QVERIFY(!image->findChild<QTextEdit *>());
        QVERIFY(image->findChild<QLabel *>("labelImage"));
        QCOMPARE(Factory::previewText(body, 1), QStringLiteral("[图片]"));
        auto *invalid = Factory::create("!", 1, {}, &parent);
        auto *fallback = invalid->findChild<QLabel *>("labelText");
        QVERIFY(fallback);
        QCOMPARE(fallback->text(), QStringLiteral("[图片]"));
        QVERIFY(!Factory::create("{", 2, {}, &parent)->isImageAttachment());
        QCOMPARE(Factory::storedPreview("{"), QString("{"));
    }
};

QTEST_MAIN(MessageWidgetFactoryTest)
#include "messagewidgetfactorytest.moc"
