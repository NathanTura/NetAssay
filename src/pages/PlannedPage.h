#pragma once

#include <QWidget>

struct PageInfo;
class PageHeader;
class StatePanel;

// A feature page that is not built yet. It says so plainly, names the phase
// that builds it, and lists the real commands it will run. It never shows
// placeholder data.
class PlannedPage : public QWidget
{
    Q_OBJECT

public:
    explicit PlannedPage(const PageInfo &info, QWidget *parent = nullptr);

    PageHeader *header() const { return m_header; }
    StatePanel *statePanel() const { return m_state; }

private:
    PageHeader *m_header = nullptr;
    StatePanel *m_state = nullptr;
};
