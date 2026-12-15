#pragma once

#include <QDialog>
#include <functional>

class QLineEdit;
class QListWidget;

// Ctrl+K: type a few letters to open a page or start something. When the text
// is an address or a host name, it offers to ping, trace or look it up.
class QuickJump : public QDialog
{
    Q_OBJECT

public:
    struct Entry
    {
        QString text;
        QString hint;
        std::function<void()> run;
    };
    // Entries for a typed host; empty when the text is no host.
    using HostEntries = std::function<QList<Entry>(const QString &host)>;

    QuickJump(QList<Entry> entries, HostEntries forHost, QWidget *parent = nullptr);

    QLineEdit *input() const { return m_input; }
    QListWidget *list() const { return m_list; }
    void runCurrent();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void update(const QString &text);

    QList<Entry> m_entries;
    HostEntries m_forHost;
    QList<Entry> m_shown;
    QLineEdit *m_input = nullptr;
    QListWidget *m_list = nullptr;
};
