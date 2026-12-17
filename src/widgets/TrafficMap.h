#pragma once

#include "services/PacketService.h"

#include <QElapsedTimer>
#include <QHash>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <array>

class QButtonGroup;
class QPainter;
class QPainterPath;
class QPushButton;

// The captured packets between the addresses that sent them. The busiest
// address is in the middle. Nothing is drawn that is not in the list: a dot
// leaves at the moment its packet was captured. Only the time it takes to fly
// is chosen for the eye, because a capture does not contain it.
//
// Live, packets fly as they arrive. A finished capture can be played like a
// video; everything on screen then counts only the packets up to that moment.
class TrafficMap : public QWidget
{
    Q_OBJECT

public:
    enum Group { Web, Dns, Tcp, Udp, Icmp, Other, GroupCount };
    enum Speed { Real, Four, Sixteen, Fit };

    struct Tally
    {
        int packets = 0;
        qint64 bytes = 0;
        std::array<int, GroupCount> groupPackets{};
        std::array<qint64, GroupCount> groupBytes{};
        double first = 0, last = 0; // seconds since 1970
    };
    struct Node
    {
        QStringList addresses; // one, or all that "N others" stands for
        bool others = false;
        bool centre = false;
        QString name; // only when the packets tie exactly one name to the address
        Tally tally;
        QPointF position; // in stage()
        double radius = 0;
    };

    explicit TrafficMap(QWidget *parent = nullptr);

    void setPackets(const QList<PacketSummary> &packets); // finished: shows all of it
    void beginLive();
    void addPackets(const QList<PacketSummary> &packets); // live
    bool isLive() const { return m_live; }

    void play();
    void pause();
    bool isPlaying() const { return m_playing; }
    void setSpeed(Speed speed);
    void setMoment(double seconds); // since the first packet
    double moment() const;
    double duration() const; // of the capture
    double playTime() const; // how long playing it takes at this speed
    QString speedNote() const { return m_speedNote; }

    void setFocusGroup(int group); // -1: all
    int focusGroup() const { return m_focus; }

    // What is on screen at this moment.
    QList<Node> nodes() const;
    const Tally &total() const { return m_total; }
    int withoutAddress() const { return m_withoutAddress; }
    int flying() const;       // packets in the air
    int flyingDots() const;   // drawn for them; packets close together share one
    bool isMoving() const { return m_frames.isActive(); }

    QWidget *stage() const;
    QPushButton *playButton() const { return m_playButton; }
    static Group groupOf(const QString &protocol);

    static constexpr int kMostNodes = 14;
    static constexpr int kMostDots = 150;

signals:
    void addressChosen(const QString &address);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    class Stage;
    class Chip;
    class Scrubber;
    class Words;

    struct Name
    {
        int address;
        QString text;
        bool asked; // a request sent to it by this name; otherwise from a DNS answer
    };
    struct Item
    {
        double time;
        int from, to; // address numbers, -1: the packet has none
        Group group;
        int bytes;
        QList<Name> names;
    };
    struct Place
    {
        QList<int> addresses;
        bool others = false;
        QPointF from, at, to; // gliding
        Tally now;
        double appeared = -1; // play time of its first packet
    };
    struct Edge
    {
        int a, b; // places, a <= b
        Tally now;
        qint64 allBytes = 0;
    };
    struct Flight
    {
        int edge;
        bool forward; // from a to b
        Group group;
        double age; // seconds since it left
        int packets;
        qint64 bytes;
    };

    int addressNumber(const QString &address);
    Item makeItem(const PacketSummary &packet);
    void choosePlaces(bool glide);
    void noteAppearances();
    void arrange();
    void schedule(); // capture time to play time
    void findMerging();
    void count(int item);
    void recount();
    void advance(double position);
    double endPosition() const;
    double livePosition() const { return m_liveClock.isValid() ? double(m_liveClock.elapsed()) / 1000.0 : 0; }
    bool canMove() const;
    bool wantsFrames() const;
    void startFrames();
    void tick();
    void updateControls();
    void updateTexts();
    QList<Flight> flights() const;

    QString nameOf(int address) const;
    QString placeName(const Place &place) const;
    double radiusFor(qint64 bytes) const;
    double radiusOf(int place) const;
    QPainterPath edgePath(const Edge &edge, int side) const;
    int placeAt(const QPointF &point) const;
    int edgeAt(const QPointF &point) const;
    QString placeTip(int place) const;
    QString edgeTip(int edge) const;
    void paintStage(QPainter &p) const;
    void paintEdges(QPainter &p) const;
    double groupStrength(int group) const;
    double edgeStrength(const Edge &edge) const;
    void paintFlight(QPainter &p, const Flight &flight, double alpha) const;
    void paintPlace(QPainter &p, int place) const;

    QList<Item> m_items;       // in order of time
    QList<double> m_playAt;    // when each one leaves, in seconds of playing
    QStringList m_addresses;
    QHash<QString, int> m_numbers;
    QList<Tally> m_all;        // per address, the whole list
    qint64 m_mostBytes = 1;    // of one address
    std::array<int, GroupCount> m_groupTotals{};
    QList<int> m_placeOf;      // per address, -1: no packet of its own
    QList<Place> m_places;     // the first one is the centre
    QList<Edge> m_edges;
    QHash<int, int> m_edgeOf;  // place a * 64 + place b
    int m_withoutAddress = 0;
    int m_labelWidth = 0;

    // At this moment.
    double m_position = 0;     // seconds of playing
    int m_counted = 0;         // the first so many items have left
    Tally m_total;
    QHash<int, QStringList> m_askedNames, m_answeredNames; // per address

    bool m_live = false;
    bool m_playing = false;
    Speed m_speed = Fit;
    QString m_speedNote;
    double m_mergeSeconds = 0.04;
    int m_focus = -1;
    int m_hover = -1;
    QElapsedTimer m_liveClock, m_frameClock;
    QTimer m_frames;
    QPointer<QWidget> m_window;
    mutable QPixmap m_still; // everything but the dots
    mutable bool m_stillOld = true;

    Stage *m_stage = nullptr;
    Scrubber *m_scrubber = nullptr;
    std::array<Chip *, GroupCount> m_chips{};
    QPushButton *m_playButton = nullptr;
    QWidget *m_speeds = nullptr;
    QButtonGroup *m_speedGroup = nullptr;
    Words *m_words = nullptr;
};
