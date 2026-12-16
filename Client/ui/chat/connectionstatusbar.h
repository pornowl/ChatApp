#pragma once

#include <QLabel>
#include <QTimer>

class ConnectionStatusBar : public QLabel
{
    Q_OBJECT
public:
    explicit ConnectionStatusBar(QWidget *parent);
    void connectionLost();
    void sessionRestored();
    void sessionExpired(const QString &reason);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void present(const QString &text, const QString &color);
    QTimer m_hideTimer;
};
