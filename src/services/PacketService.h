#pragma once

#include "core/WslRunner.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <optional>

struct CaptureInterface
{
    QString name;
    QString description;
};

struct PacketSummary
{
    int number = 0;
    double timeEpoch = 0;
    QString source, destination;
    std::optional<int> sourcePort, destinationPort;
    QString protocol;
    int length = 0;
    QString tcpFlags; // "SYN, ACK"; empty when not TCP
    QString name;     // DNS name, HTTP request or TLS server name; empty when none
    QString info;     // TShark's own one-line description

    static PacketSummary fromJson(const QJsonObject &o);
};

struct PacketList
{
    QList<PacketSummary> packets;
    bool truncated = false; // more packets match than were listed
    QString displayFilter;
    int filePackets = 0;    // in the whole file
    std::optional<double> durationSeconds;
    QStringList sources;
    QStringList notes;      // e.g. "the file was cut short"

    static std::optional<PacketList> fromEnvelope(const QJsonObject &envelope, QString *error);
};

// One line of the decoded protocol tree.
struct PacketField
{
    QString text;
    QList<PacketField> children;

    // Parses TShark's PDML (XML). Empty if there is no packet in it.
    static QList<PacketField> fromPdml(const QString &pdml);
};

struct CaptureSummary
{
    QString windowsFile;
    QString interfaceName;
    int packets = 0;
    int dropped = 0;
    double seconds = 0;
    QString reason; // "time limit", "packet limit" or "stopped"
};

// Packet capture and analysis with dumpcap, tshark and capinfos in Ubuntu.
class PacketService : public QObject
{
    Q_OBJECT

public:
    explicit PacketService(WslRunner *runner, QObject *parent = nullptr);

    void listInterfaces();

    // Saves to a new file in capturesDir(). Returns a problem, or empty.
    QString startCapture(const QString &interfaceName, int seconds, int maxPackets, const QString &captureFilter);
    void stopCapture(); // keeps what was captured
    bool isCapturing() const { return m_captureId != 0; }

    // A few real requests from Ubuntu, so that a capture has something to show.
    void sendTestTraffic(const QString &interfaceName);

    void openFile(const QString &windowsFile, const QString &displayFilter = {});
    void loadDetails(int frame);
    QString currentFile() const { return m_file; }

    static QString capturesDir(); // "Assay captures" in the user's Documents
    void setCapturesDir(const QString &dir) { m_capturesDir = dir; }
    static QString wiresharkPath(); // Windows Wireshark, or empty when not installed

    static constexpr int kMaxRows = 2000;

signals:
    void interfacesListed(const QList<CaptureInterface> &interfaces);
    void interfacesFailed(const ScriptResult &result);
    void captureStarted();
    void packetsCaptured(const QList<PacketSummary> &packets); // new ones, while capturing; at most kMaxRows in all
    void captureProgress(int packets, qint64 fileBytes, qint64 elapsedMs);
    void captureFinished(const CaptureSummary &summary);
    void captureFailed(const ScriptResult &result);
    void testTrafficDone(int sent, int answered); // answered 0: the requests still passed the interface
    void testTrafficFailed(const ScriptResult &result);
    void loading();
    void packetsLoaded(const PacketList &list);
    void loadFailed(const ScriptResult &result);
    void detailsLoaded(int frame, const QList<PacketField> &tree, const QString &hex);
    void detailsFailed(const ScriptResult &result);

private:
    void handleCaptureLine(const QJsonObject &line);
    void sendLivePackets();

    WslRunner *m_runner;
    QString m_capturesDir = capturesDir();
    QString m_file;
    QString m_captureFile;
    QString m_liveFile; // where dumpcap is writing, inside Ubuntu; empty when not capturing
    QList<PacketSummary> m_live; // decoded but not yet sent to the page
    quint64 m_captureId = 0;
    bool m_captureDone = false;
    quint64 m_openGeneration = 0;
    quint64 m_detailGeneration = 0;
};
