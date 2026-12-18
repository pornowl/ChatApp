#include "ui/chat/messagetimeline.h"
#include "ui/chat/textbubble.h"
#include "ui/chat/filemessagewidget.h"
#include "ui/common/theme.h"
#include <QClipboard>
#include <QDialog>
#include <QScrollArea>
#include <QTextEdit>
#include <QtTest>
#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif

namespace {
qint64 privateBytes()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                             sizeof(counters)))
        return counters.PrivateUsage;
#endif
    return -1;
}

void settle()
{
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
}

QString picture()
{
    QImage image(64, 64, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QByteArray bytes;
    QBuffer out(&bytes);
    out.open(QIODevice::WriteOnly);
    image.save(&out, "PNG");
    return QString::fromLatin1(bytes.toBase64());
}
}

class BubbleMemoryTest : public QObject
{
    Q_OBJECT
    QTemporaryDir data;
private slots:
    void initTestCase()
    {
        QVERIFY(data.isValid());
        QCoreApplication::setOrganizationName("BubbleMemoryTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, data.path());
        AppTheme::instance().initialize(qApp);
    }

    void timeline_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("text") << 0;
        QTest::newRow("image") << 1;
        QTest::newRow("file") << 2;
    }

    void timeline()
    {
        QFETCH(int, kind);
        QScrollArea area;
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        area.setWidget(page);
        area.setWidgetResizable(true);
        area.resize(720, 560);
        MessageTimeline timeline(&area, layout);
        area.show();
        const auto image = picture();
        const auto time = QDateTime::currentDateTime();
        settle();
        const auto baseline = privateBytes();
        for (int count : {1, 50, 200}) {
            while (timeline.bubbles().size() < count) {
                const auto id = timeline.bubbles().size() + 1;
                const bool self = id % 2;
                QString body = QStringLiteral("第 %1 条聊天消息 Hello 🙂").arg(id);
                if (kind == 1) body = image;
                if (kind == 2) body = QStringLiteral(R"({"id":"%1","name":"demo.pdf","size":1024})").arg(id);
                auto *bubble = timeline.addBubble(self ? "Alice" : "Bob", body, self, time,
                    self ? 3 : MessageTimeline::StateNone, self ? "01.png" : "02.png", kind, self ? 1 : 2);
                timeline.indexMessage(bubble, id, id, {});
            }
            settle();
            const auto bytes = privateBytes();
            qInfo() << "count" << count << "deltaKiB" << (baseline < 0 || bytes < 0 ? -1 : (bytes-baseline)/1024)
                    << "widgets" << page->findChildren<QWidget *>().size()
                    << "objects" << page->findChildren<QObject *>().size();
            QCOMPARE(page->findChildren<TextBubble *>().size(), count);
        }
        QCOMPARE(page->findChildren<QTextEdit *>().size(), 0);
        QCOMPARE(page->findChildren<QLabel *>("labelImage").size(), kind == 1 ? 200 : 0);
        QCOMPARE(page->findChildren<FileMessageWidget *>().size(), kind == 2 ? 200 : 0);
        QCOMPARE(page->findChildren<QLabel *>("labelText").size(), kind == 0 ? 200 : 0);
        timeline.clear();
        settle();
        QVERIFY(page->findChildren<TextBubble *>().isEmpty());
    }

    void textSelectionAndResize()
    {
        TextBubble bubble;
        bubble.setHeader("Alice", QDateTime::currentDateTime(), true);
        const QString body = QStringLiteral("<b>plain</b> 中文 hello 🙂");
        bubble.setText(body, 480);
        bubble.setStatus("sent");
        bubble.resize(600, 150);
        bubble.show();
        settle();
        QPointer<QLabel> label = bubble.findChild<QLabel *>("labelText");
        QVERIFY(label && label->isVisible());
        QCOMPARE(label->textFormat(), Qt::PlainText);
        QVERIFY(label->textInteractionFlags().testFlag(Qt::TextSelectableByMouse));
        label->setSelection(0, body.size());
        QCOMPARE(label->selectedText(), body);
        if (QGuiApplication::platformName() == "offscreen") {
            QTest::keyClick(label, Qt::Key_C, Qt::ControlModifier);
            QCOMPARE(QGuiApplication::clipboard()->text(), body);
        }
        const auto style = label->styleSheet();
        AppTheme::instance().toggle();
        QVERIFY(style != label->styleSheet());
        AppTheme::instance().toggle();
        auto *time = bubble.findChild<QLabel *>("labelTime");
        QVERIFY(time && time->text().contains("sent"));
        bubble.flashHighlight();
        bubble.setMaxContentWidth(90);
        settle();
        QVERIFY(label.isNull());
        auto *editor = bubble.findChild<QTextEdit *>("labelText");
        QVERIFY(editor && editor->isReadOnly());
        QCOMPARE(editor->toPlainText(), body);
        QCOMPARE(editor->maximumWidth(), 90);
        QVERIFY(editor->document()->size().height() > editor->fontMetrics().height() + 16);
        bubble.setMaxContentWidth(480);
        settle();
        QCOMPARE(bubble.findChild<QTextEdit *>("labelText"), editor);
        QCOMPARE(bubble.findChildren<QTextEdit *>().size(), 1);
    }

    void wrappedTextAndFallback()
    {
        TextBubble bubble;
        const auto text = QString(400, 'x') + "\nsecond";
        bubble.setText(text, 160);
        bubble.show();
        settle();
        auto *editor = bubble.findChild<QTextEdit *>("labelText");
        QVERIFY(editor && editor->isReadOnly());
        QCOMPARE(editor->toPlainText(), text);
        QCOMPARE(editor->wordWrapMode(), QTextOption::WrapAnywhere);
        bubble.showImage("invalid", 240);
        settle();
        auto *fallback = bubble.findChild<QLabel *>("labelText");
        QVERIFY(fallback);
        QCOMPARE(fallback->text(), QStringLiteral("[图片]"));
        QVERIFY(!bubble.findChild<QTextEdit *>());
    }

    void attachmentToPreview()
    {
        TextBubble bubble;
        bubble.setHeader("Alice", {}, false);
        bubble.setAttachment("abc", "photo.png", 100, true, 320);
        bubble.show();
        settle();
        QPointer<FileMessageWidget> card = bubble.findChild<FileMessageWidget *>();
        QVERIFY(card && card->isVisible());
        QSignalSpy download(&bubble, &TextBubble::fileClicked);
        emit card->downloadRequested();
        QCOMPARE(download.size(), 1);
        QCOMPARE(download.first().at(0).toString(), "abc");
        bubble.setFileDownloaded();
        QVERIFY(card->isDownloaded());
        bubble.setImageBytes("invalid");
        QVERIFY(card && card->isVisible());
        bubble.flashHighlight();
        bubble.setImageBytes(QByteArray::fromBase64(picture().toLatin1()));
        settle();
        QVERIFY(card.isNull());
        auto *preview = bubble.findChild<QLabel *>("labelImage");
        QVERIFY(preview && preview->isVisible());
        QCOMPARE(preview->size(), QSize(240, 240));
        QCOMPARE(preview->pixmap().size(), QSize(64, 64));
        QCOMPARE(bubble.fileId(), "abc");
        QTest::mouseClick(preview, Qt::LeftButton);
        QPointer<QDialog> dialog = bubble.findChild<QDialog *>();
        QVERIFY(dialog && dialog->isVisible());
        dialog->close();
        settle();
        QVERIFY(!dialog);
    }

    void reloadMixedHistory()
    {
        QScrollArea area;
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        area.setWidget(page);
        area.setWidgetResizable(true);
        area.resize(720, 560);
        MessageTimeline timeline(&area, layout);
        area.show();
        const auto time = QDateTime::currentDateTime();
        const auto image = picture();
        qsizetype expected = 0;
        for (int round = 0; round < 5; ++round) {
            for (int i = 0; i < 50; ++i) {
                timeline.addBubble("Bob", "short text", false, time);
                timeline.addBubble("Alice", QString(240, 'X'), true, time);
                timeline.addBubble("Bob", image, false, time, 1, {}, 1);
                timeline.addBubble("Alice", R"({"id":"abc","name":"demo.pdf","size":1024})",
                                   true, time, 1, {}, 2);
            }
            settle();
            QCOMPARE(timeline.bubbles().size(), 200);
            if (!round) expected = page->findChildren<QWidget *>().size();
            QCOMPARE(page->findChildren<QWidget *>().size(), expected);
            timeline.clear();
            settle();
            QVERIFY(page->findChildren<QWidget *>().isEmpty());
        }
    }

    void sharedAvatar()
    {
        TextBubble a, b;
        const QString avatar = "data:image/png;base64," + picture();
        a.setHeader("Alice", {}, false, avatar);
        b.setHeader("Alice", {}, false, avatar);
        auto *left = a.findChild<QLabel *>("labelAvatar");
        auto *right = b.findChild<QLabel *>("labelAvatar");
        QVERIFY(left && right && !left->pixmap().isNull());
        QCOMPARE(left->pixmap().cacheKey(), right->pixmap().cacheKey());
        b.setSenderProfile("Bob", {});
        QVERIFY(left->pixmap().cacheKey() != right->pixmap().cacheKey());
    }
};

QTEST_MAIN(BubbleMemoryTest)
#include "bubblememorytest.moc"
