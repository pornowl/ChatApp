#pragma once

#include "presenters/searchpresenter.h"
#include <QListWidget>

class QLineEdit;

class SearchPopup : public QListWidget
{
    Q_OBJECT
public:
    SearchPopup(QWidget *window, QLineEdit *edit, QWidget *column);
    void present(const QList<SearchPresenter::Result> &results);
    void dismiss();
    void dismissIfOutside(QWidget *clicked);

signals:
    void searchRequested(const QString &keyword);
    void selected(int type, qint64 id, const QString &name, qint64 localId);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void search();
    void reposition();
    void applyTheme();

    QLineEdit *m_edit;
    QWidget *m_column;
};
