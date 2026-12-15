#pragma once

#include "core/Measurement.h"
#include "services/MonitorService.h"
#include "services/NetworkService.h"

#include <QWidget>
#include <optional>

class QGridLayout;

// What the overview draws. Everything in it was measured; a part that was not
// measured is empty and is drawn as "not tested", never as a zero.
struct OverviewData
{
    Measurement address, gateway, dns, reach, latency, loss; // Dashboard rows 01-06
    bool online = false; // the last ping was answered
    QString target;      // what the ping was sent to
    int hops = 0;        // routers seen by the last traceroute to the same target

    QList<TrafficSample> traffic; // of eth0

    QList<HostStats> hosts;

    struct Port
    {
        int number = 0;
        bool tcp = false, udp = false;
    };
    Measurement sockets; // state and time of the port list
    QList<Port> ports;   // listening, by number

    Measurement download, upload; // Dashboard rows 07-08

    struct Test
    {
        MeasurementState state = MeasurementState::Ok;
        QString what;
        QString result;
    };
    QList<Test> tests; // newest first

    QList<std::pair<QString, MeasurementState>> report; // sections of the report
};

// One part of the overview: a heading and a drawing. Click or Enter opens the
// page the figures come from.
class OverviewBlock : public QWidget
{
    Q_OBJECT

public:
    OverviewBlock(const QString &title, const QString &pageId, QWidget *parent = nullptr);

    void setData(const OverviewData &data);
    // The drawing in words, for screen readers and tests.
    virtual QString description() const = 0;
    QString pageId() const { return m_pageId; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void pageRequested(const QString &pageId);

protected:
    virtual int bodyHeight() const = 0;
    virtual void paintBody(QPainter &p, const QRectF &area) = 0;

    void paintEvent(QPaintEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

    static void paintNothing(QPainter &p, const QRectF &area, const QString &text);

    OverviewData m_data;

private:
    QString m_title;
    QString m_pageId;
    bool m_hover = false;
};

// The whole overview: the network path across the top, the other parts below.
class Overview : public QWidget
{
    Q_OBJECT

public:
    explicit Overview(QWidget *parent = nullptr);

    void setData(const OverviewData &data);
    OverviewBlock *block(const QString &pageId) const;
    int columns() const { return m_columns; }

signals:
    void pageRequested(const QString &pageId);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void arrange(int columns);

    QGridLayout *m_grid = nullptr;
    QList<OverviewBlock *> m_blocks;
    int m_columns = 0;
};
