#pragma once

#include "topology/Simulator.h"

#include <QWidget>
#include <functional>

class QLabel;
class QScrollArea;

namespace Topo {

// What the inspector needs from the page. The page owns the network and the undo list.
class InspectorHost
{
public:
    virtual ~InspectorHost() = default;
    virtual const Network &network() const = 0;
    virtual const Simulator &simulator() const = 0;
    virtual bool inChallenge() const = 0; // then mistakes in the settings must not be pointed out
    // Changes the network as one step that Undo takes back. `change` returns a problem
    // (then nothing is kept) or empty. Nothing happens when it changed nothing.
    // The inspector is NOT rebuilt by this; call refresh() when that is needed.
    virtual QString edit(const std::function<QString(Network &)> &change) = 0;
};

// The right side of the network editor: settings of the selected device or cable,
// or an overview of the drawing when nothing is selected.
class TopologyInspector : public QWidget
{
    Q_OBJECT

public:
    explicit TopologyInspector(InspectorHost *host, QWidget *parent = nullptr);
    ~TopologyInspector() override;

    void show(const QList<int> &devices, int link); // what is selected now; rebuilds
    void refresh();                                  // the same selection again
    void focusName();                                // puts the cursor in the device name, all selected

    QWidget *content() const { return m_content; } // the fields shown now (never old ones)

signals:
    void deleteRequested();
    void deviceChosen(int id); // a device named in the panel was clicked
    void linkChosen(int id);
    void collapseRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    struct Parts; // what one build of the fields shares

    void dropContent();
    void setHeader(const Device *device, const QString &title, const QString &kind);
    void fillDevice(Parts &parts, const Device &device);
    void fillLink(Parts &parts, const Link &link);
    void fillSeveral(Parts &parts);
    void fillOverview(Parts &parts);
    void portRow(Parts &parts, int device, int port, bool withSentence);
    void addDelete(Parts &parts, const QString &text);
    QString edit(const std::function<QString(Network &)> &change); // and brings the read-only lines up to date
    void updateLive();
    void updateNarrow();

    InspectorHost *m_host;
    QWidget *m_symbol = nullptr;
    QLabel *m_title = nullptr, *m_kind = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_content = nullptr;
    QList<std::function<void()>> m_live; // lines that follow a change without a rebuild
    QList<int> m_devices;
    int m_link = 0;
    bool m_narrow = false;
};

} // namespace Topo
