#pragma once

#include "core/Measurement.h"

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
struct ScriptResult;

// "Is this website up?", answered in three steps that each are a real test:
// the name is looked up, the host is pinged, and its page is opened by name.
// The widget only asks and shows; MainWindow runs the tests.
class WebsiteCheck : public QWidget
{
    Q_OBJECT

public:
    enum Step { Name, Ping, Web, StepCount };

    explicit WebsiteCheck(QWidget *parent = nullptr);

    void applyName(const ScriptResult &dns); // ends the check when the name is unknown
    void applyPing(const ScriptResult &ping);
    void applyWeb(const ScriptResult &web);
    bool nameIsKnown() const { return m_states[Name] == MeasurementState::Ok || m_isAddress; }

    QLineEdit *input() const { return m_input; }
    QPushButton *button() const { return m_button; }
    MeasurementState state(Step step) const { return m_states[step]; }
    QString stepText(Step step) const;
    QString verdict() const;

    // "https://example.com/page" -> "example.com": people paste addresses.
    static QString hostIn(const QString &text);

signals:
    void checkRequested(const QString &host, bool isAddress);

private:
    void submit();
    void setStep(Step step, MeasurementState state, const QString &text, const QString &toolTip = {});
    void setVerdict(const QString &text, bool isProblem);
    void finishIfDone();
    void drawSymbols();

    QString m_host;
    bool m_isAddress = false; // nothing to look up
    int m_status = 0;         // HTTP status of the page
    MeasurementState m_states[StepCount]{};
    QLineEdit *m_input = nullptr;
    QPushButton *m_button = nullptr;
    QLabel *m_verdict = nullptr;
    QLabel *m_symbols[StepCount]{};
    QLabel *m_texts[StepCount]{};
};
