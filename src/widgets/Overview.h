#pragma once

#include "core/Measurement.h"
#include "services/MonitorService.h"
#include "services/NetworkService.h"
#include "services/SpeedTestService.h"

#include <QFrame>
#include <QWidget>
#include <optional>

class QGridLayout;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QTableWidget;
class QVBoxLayout;
class SpeedView;
class PathView;
class TrafficChart;

// What the overview shows. Everything in it was measured; a part that was not
// measured is empty and says so, and is never shown as a zero.
struct OverviewData
{
    Measurement reach, latency, loss; // Dashboard rows 04-06
    bool online = false; // the last ping was answered
    bool webOnly = false; // it was not, but a web request at that time was
    QString target;      // what the ping was sent to

    Measurement external; // address seen from the internet
    Measurement address, gateway, dns; // Dashboard rows 01-03

    QList<TrafficSample> traffic; // of eth0
    QList<HostStats> hosts;
    std::optional<SpeedTestResult> speed; // the last finished test
    QString speedError;                   // why a newer one did not work
};

// A framed part of the overview: title, and room for a link.
class Panel : public QFrame
{
    Q_OBJECT

public:
    explicit Panel(const QString &title, QWidget *parent = nullptr);

    QHBoxLayout *titleRow() const { return m_titleRow; }
    QVBoxLayout *body() const { return m_body; }
    QPushButton *addLink(const QString &text);

private:
    QHBoxLayout *m_titleRow = nullptr;
    QVBoxLayout *m_body = nullptr;
};

// The Dashboard's first view. Four things and no more: the connection, live
// traffic, the watched hosts and the last speed test. Anything that has a page
// of its own stays there.
class Overview : public QWidget
{
    Q_OBJECT

public:
    explicit Overview(QWidget *parent = nullptr);

    void setData(const OverviewData &data);
    void setStatus(MeasurementState state, const QString &title, const QString &detail);

    int columns() const { return m_columns; } // 2 side by side, or 1 in a narrow window
    // The parts in words, for tests and screen readers.
    QString words(const QString &part) const;
    QPushButton *refreshButton() const { return m_refresh; }
    QPushButton *detailsButton() const { return m_details; }
    QTableWidget *hostTable() const { return m_hosts; }

signals:
    void pageRequested(const QString &pageId);
    void refreshRequested();
    void detailsRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void arrange(int columns);
    void showHosts(const QList<HostStats> &hosts);

    QGridLayout *m_grid = nullptr;
    int m_columns = 0;
    MeasurementState m_state = MeasurementState::NotTested;
    QLabel *m_symbol = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_detail = nullptr;
    QPushButton *m_details = nullptr;
    QPushButton *m_refresh = nullptr;
    TrafficChart *m_chart = nullptr;
    QLabel *m_down = nullptr;
    QLabel *m_up = nullptr;
    QTableWidget *m_hosts = nullptr;
    QWidget *m_noHosts = nullptr;
    SpeedView *m_speed = nullptr;
    PathView *m_path = nullptr;
    Panel *m_trafficPanel = nullptr;
    Panel *m_hostPanel = nullptr;
    Panel *m_speedPanel = nullptr;
    Panel *m_pathPanel = nullptr;
};
