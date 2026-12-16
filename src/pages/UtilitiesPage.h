#pragma once

#include "services/UtilitiesService.h"

#include <QWidget>

class DiffModel;
class SubnetPanel;
class QCalendarWidget;
class QCheckBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableView;
class QTabWidget;
class QTimer;

// Utilities (Phase 12): calendar and clock (Qt), system information and file
// comparison (Unix commands in Ubuntu).
class UtilitiesPage : public QWidget
{
    Q_OBJECT

public:
    explicit UtilitiesPage(UtilitiesService *service, QWidget *parent = nullptr);

    void showTime(const QDateTime &now);
    void showSystemInfo(const SystemInfo &info);
    void showSystemInfoFailure(const ScriptResult &result);
    void showComparison(const FileComparison &comparison);
    void showCompareFailure(const ScriptResult &result);

    QTabWidget *tabs() const { return m_tabs; }
    SubnetPanel *subnet() const { return m_subnet; }
    QCalendarWidget *calendar() const { return m_calendar; }
    QLineEdit *fileA() const { return m_fileA; }
    QLineEdit *fileB() const { return m_fileB; }
    QPushButton *compareButton() const { return m_compare; }
    QCheckBox *onlyDifferences() const { return m_only; }
    QTableView *diffTable() const { return m_table; }
    DiffModel *diffModel() const { return m_model; }
    QString timeText() const;
    QString systemValue(const QString &key) const; // the text shown next to a caption
    QString systemStatus() const;
    QString compareStatus() const;
    const std::optional<SystemInfo> &systemInfo() const { return m_info; }

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QWidget *buildCalendarTab();
    QWidget *buildSystemTab();
    QWidget *buildCompareTab();
    void tick();
    void refreshSystem();
    void compare();
    void setCompareStatus(const QString &text, bool isProblem);

    UtilitiesService *m_service;
    QTabWidget *m_tabs = nullptr;
    SubnetPanel *m_subnet = nullptr;

    QCalendarWidget *m_calendar = nullptr;
    QLabel *m_time = nullptr;
    QLabel *m_date = nullptr;
    QLabel *m_zone = nullptr;
    QTimer *m_clock = nullptr;
    QDate m_today;

    QGridLayout *m_systemGrid = nullptr;
    std::optional<SystemInfo> m_info;
    QLabel *m_systemStatus = nullptr;
    QPushButton *m_refresh = nullptr;
    bool m_systemAsked = false;

    QLineEdit *m_fileA = nullptr;
    QLineEdit *m_fileB = nullptr;
    QPushButton *m_compare = nullptr;
    QPushButton *m_next = nullptr;
    QCheckBox *m_only = nullptr;
    QLabel *m_compareStatus = nullptr;
    QTableView *m_table = nullptr;
    DiffModel *m_model = nullptr;
};
