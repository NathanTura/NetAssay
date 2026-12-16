#pragma once

#include "core/Measurement.h"
#include "services/NetworkService.h"
#include "services/SpeedTestService.h"

#include <QWidget>
#include <optional>

class ActivityList;
class PathView;
class QFrame;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QSplitter;
class QVBoxLayout;
class SpeedView;
class TrafficChart;
class WebsiteCheck;

// What the overview shows. Everything in it was measured; a part that was not
// measured is empty and says so, and is never shown as a zero.
struct OverviewData
{
    Measurement reach, latency, loss; // Dashboard rows 04-06
    bool online = false;  // the last ping was answered
    bool webOnly = false; // it was not, but a web request at that time was
    QString target;       // what the ping was sent to

    Measurement external;              // address seen from the internet
    Measurement address, gateway, dns; // Dashboard rows 01-03

    QList<TrafficSample> traffic;           // of eth0
    std::optional<InterfaceStats> counters; // of eth0, since Ubuntu started
    QString trafficProblem;                 // why there are no new readings

    std::optional<SpeedTestResult> speed; // the last finished test
    QString speedError;                   // why a newer one did not work

    // Something that happened: a test result, or a host that went away or came back.
    struct Event
    {
        QDateTime time;
        MeasurementState state = MeasurementState::Ok;
        QString sentence;
    };
    QList<Event> events; // newest first
};

// A part of the overview: a heading with room for a link, and its content.
// It has no frame of its own; space and hairlines separate the parts.
class Section : public QWidget
{
    Q_OBJECT

public:
    explicit Section(const QString &title, QWidget *parent = nullptr);

    void setTitle(const QString &title);
    QHBoxLayout *titleRow() const { return m_titleRow; }
    QVBoxLayout *body() const { return m_body; }
    QPushButton *addLink(const QString &text);

private:
    QLabel *m_title = nullptr;
    QHBoxLayout *m_titleRow = nullptr;
    QVBoxLayout *m_body = nullptr;
};

// The Dashboard's first view. On top the connection; below it, taking all the
// height there is, the network activity; beside it one continuous surface with
// the website check, the last speed test and what happened recently. In a
// narrow window that surface moves underneath.
class Overview : public QWidget
{
    Q_OBJECT

public:
    explicit Overview(QWidget *parent = nullptr);

    void setData(const OverviewData &data);
    void setStatus(MeasurementState state, const QString &title, const QString &detail);

    bool isStacked() const;            // the side surface is underneath
    // The parts in words, for tests and screen readers.
    QString words(const QString &part) const;
    QPushButton *refreshButton() const { return m_refresh; }
    QPushButton *detailsButton() const { return m_details; }
    WebsiteCheck *websiteCheck() const { return m_check; }

    // Side by side the parts need more width than one above the other. Reporting
    // that would keep the page from ever becoming narrow enough to change over.
    QSize minimumSizeHint() const override { return {540, QWidget::minimumSizeHint().height()}; }

    // Below this width the side surface goes under the rest.
    static constexpr int kStackBelowWidth = 880;

signals:
    void pageRequested(const QString &pageId);
    void refreshRequested();
    void detailsRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void arrange();

    MeasurementState m_state = MeasurementState::NotTested;

    QLabel *m_symbol = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_detail = nullptr;
    QPushButton *m_details = nullptr;
    QPushButton *m_refresh = nullptr;
    PathView *m_path = nullptr;
    QSplitter *m_split = nullptr;

    TrafficChart *m_traffic = nullptr;
    QLabel *m_received = nullptr;
    QLabel *m_sent = nullptr;
    QLabel *m_counters = nullptr;

    QFrame *m_side = nullptr;
    WebsiteCheck *m_check = nullptr;
    SpeedView *m_speed = nullptr;
    ActivityList *m_activity = nullptr;
};
