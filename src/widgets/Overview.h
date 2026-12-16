#pragma once

#include "core/Measurement.h"
#include "services/NetworkService.h"

#include <QHash>
#include <QWidget>
#include <optional>

class ActivityList;
class PathView;
class QFrame;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QSplitter;
class QTimer;
class QVBoxLayout;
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

// The Dashboard's first view. The connection comes first and largest: internet,
// gateway, this PC. Below it the network activity, and beside that one surface
// with the website check and what happened recently. In a narrow window that
// surface moves underneath.
class Overview : public QWidget
{
    Q_OBJECT

public:
    explicit Overview(QWidget *parent = nullptr);

    void setData(const OverviewData &data);
    void setPinging(bool on); // a ping is on its way right now

    // Where the user put the dividers: the share of the first part, by name.
    // A divider that is missing here has its normal place.
    QHash<QString, double> shares() const { return m_shares; }
    void setShares(const QHash<QString, double> &shares);
    void setStatus(MeasurementState state, const QString &title, const QString &detail);

    bool isStacked() const;            // the side surface is underneath
    // The parts in words, for tests and screen readers. "caption" is what stands on
    // the line right now, "movement" what moves there (out, back, lost, fill, still),
    // "flow" whether packets keep passing.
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
    void sharesChanged(); // a divider was dragged

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void arrange();
    QString shareOf(const QSplitter *s) const;
    void applyShare(QSplitter *s);

    MeasurementState m_state = MeasurementState::NotTested;

    QLabel *m_symbol = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_detail = nullptr;
    QPushButton *m_details = nullptr;
    QPushButton *m_refresh = nullptr;
    PathView *m_path = nullptr;
    QSplitter *m_rows = nullptr;     // connection | the rest
    QSplitter *m_split = nullptr;    // network activity | side surface
    QSplitter *m_sideRows = nullptr; // website check | recent activity
    QHash<QString, double> m_shares;
    QTimer *m_moved = nullptr;
    bool m_justReset = false; // a double-click, and the button is still down

    TrafficChart *m_traffic = nullptr;
    QLabel *m_received = nullptr;
    QLabel *m_sent = nullptr;
    QLabel *m_counters = nullptr;

    QFrame *m_side = nullptr;
    WebsiteCheck *m_check = nullptr;
    ActivityList *m_activity = nullptr;
};
