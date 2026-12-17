#pragma once

#include "topology/Simulator.h"

#include <QWidget>
#include <functional>

class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTabBar;
class QStackedWidget;

namespace Topo {

// The bottom of the network editor: what the last simulated packet did, the problems
// found in the settings, and a running log.
class ExecutionPanel : public QWidget
{
    Q_OBJECT

public:
    enum Tab { Steps, Problems, Output };

    explicit ExecutionPanel(QWidget *parent = nullptr);

    // The network is only read during the call. fromName and target as the user chose them.
    void setResult(const Network &network, const PingResult &result, const QString &fromName, const QString &target);
    // The network changed, so the old result says nothing; or it is another one altogether.
    void clearResult(bool otherNetwork = false);
    void setCurrentStep(int index);             // while it plays; no signal
    void setProblems(const Network &network, const QList<Problem> &problems, bool hidden); // hidden: during a challenge

    // The line under the tabs. Empty hides it. Also goes into the log.
    void setMessage(const QString &text, bool isProblem);
    QString message() const;
    bool messageIsProblem() const;
    void log(const QString &text); // one line with the clock time in the output tab

    void recolour(); // after the appearance has changed
    void showTab(Tab tab);
    Tab currentTab() const;
    // Only the row with the tabs and the message stays.
    void setCollapsed(bool collapsed);
    bool isCollapsed() const { return m_collapsed; }
    int collapsedHeight() const;

    QListWidget *stepList() const { return m_steps; }       // one item per step, text "1.  ..."
    QListWidget *problemList() const { return m_problems; } // text "Error   ...", "Check   ...", "Note   ..."
    QPlainTextEdit *output() const { return m_output; }

signals:
    void stepChosen(int index);   // by hand
    void problemChosen(int device);
    void collapseToggled(bool collapsed);

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void arrange(); // what is visible now, after a change of tab, result or size
    void elideMessage();

    std::function<void()> m_writeSummary;
    QTabBar *m_tabs = nullptr;
    QStackedWidget *m_stack = nullptr;
    QListWidget *m_steps = nullptr, *m_problems = nullptr;
    QPlainTextEdit *m_output = nullptr;
    QWidget *m_row = nullptr;
    QLabel *m_message = nullptr; // shows as much of m_text as fits
    QLabel *m_summary = nullptr, *m_emptySteps = nullptr;
    QWidget *m_columns = nullptr;
    QPushButton *m_collapse = nullptr, *m_clear = nullptr, *m_copy = nullptr;
    QString m_text, m_lastLogged, m_resultText;
    bool m_problem = false;
    bool m_collapsed = false;
};

} // namespace Topo
