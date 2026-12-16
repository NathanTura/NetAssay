#pragma once

#include "services/Report.h"

#include <QWidget>

class BackendContext;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QCheckBox;
class QTimer;

// Reports (Phase 13): shows what this session measured and saves it as TXT,
// JSON or HTML.
class ReportsPage : public QWidget
{
    Q_OBJECT

public:
    enum class Format { Text, Json, Html, Pdf };

    explicit ReportsPage(BackendContext *backend, QWidget *parent = nullptr);

    void showReport(const Report &report);
    // Writes the report on screen. Returns a problem, or empty.
    QString saveTo(const QString &file, Format format) const;

    QString previewText() const;
    const Report &report() const { return m_report; }
    QString statusText() const;

protected:
    void showEvent(QShowEvent *event) override;

private:
    void rebuild();
    void collect(); // runs the quick measurements again
    bool save(Format format); // true when a file was written

    BackendContext *m_backend;
    Report m_report;
    QString m_savedFile;
    QPushButton *m_collect = nullptr;
    QCheckBox *m_hide = nullptr;
    QPushButton *m_open = nullptr;
    QList<QPushButton *> m_saveButtons;
    QLabel *m_status = nullptr;
    QPlainTextEdit *m_preview = nullptr;
    QTimer *m_update = nullptr;
};
