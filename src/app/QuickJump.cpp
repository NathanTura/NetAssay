#include "app/QuickJump.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>

QuickJump::QuickJump(QList<Entry> entries, HostEntries forHost, QWidget *parent)
    : QDialog(parent, Qt::Popup | Qt::FramelessWindowHint)
    , m_entries(std::move(entries))
    , m_forHost(std::move(forHost))
{
    setObjectName(QStringLiteral("appDialog"));
    setAccessibleName(QStringLiteral("Quick jump"));
    resize(460, 330);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(8);
    m_input = new QLineEdit(this);
    m_input->setPlaceholderText(QStringLiteral("Page, action, or a host to test"));
    m_input->setAccessibleName(QStringLiteral("Search"));
    m_input->installEventFilter(this);
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("jumpList"));
    m_list->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(m_input);
    layout->addWidget(m_list, 1);
    connect(m_input, &QLineEdit::textChanged, this, &QuickJump::update);
    connect(m_input, &QLineEdit::returnPressed, this, &QuickJump::runCurrent);
    connect(m_list, &QListWidget::itemClicked, this, &QuickJump::runCurrent);
    update({});
    m_input->setFocus();
}

void QuickJump::update(const QString &text)
{
    const QString wanted = text.trimmed();
    m_shown.clear();
    // Entries that start with the text come first, then those that contain it.
    for (const bool start : {true, false}) {
        for (const Entry &e : m_entries) {
            const bool starts = e.text.startsWith(wanted, Qt::CaseInsensitive);
            if (start ? starts : !starts && e.text.contains(wanted, Qt::CaseInsensitive))
                m_shown << e;
        }
    }
    if (!wanted.isEmpty())
        m_shown << m_forHost(wanted);
    m_list->clear();
    for (const Entry &e : std::as_const(m_shown))
        m_list->addItem(e.hint.isEmpty() ? e.text : QStringLiteral("%1    %2").arg(e.text, e.hint));
    m_list->setCurrentRow(m_shown.isEmpty() ? -1 : 0);
}

void QuickJump::runCurrent()
{
    const int row = m_list->currentRow();
    if (row < 0 || row >= m_shown.size())
        return;
    const auto run = m_shown.at(row).run;
    accept(); // first close, so that the page gets the focus
    run();
}

bool QuickJump::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_input && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if ((key == Qt::Key_Down || key == Qt::Key_Up) && m_list->count() > 0) {
            const int n = m_list->count();
            m_list->setCurrentRow((m_list->currentRow() + (key == Qt::Key_Down ? 1 : n - 1)) % n);
            return true;
        }
    }
    return QDialog::eventFilter(object, event);
}
