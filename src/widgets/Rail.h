#pragma once

#include "core/Measurement.h"

#include <QFrame>
#include <QListWidget>
#include <QStyledItemDelegate>

class QLabel;
class QPushButton;

// Item data roles used by the navigation list.
namespace NavRole {
enum : int {
    IsHeader = Qt::UserRole + 1, // bool: group heading, not selectable
    PageIndex,                   // int: index into PageRegistry::pages()
    Simulated,                   // bool: page shows simulated data
    IconName                     // QString: icon in resources/icons
};
}

// The navigation list. Remembers whether focus arrived by keyboard, so the
// focus ring is shown to keyboard users without cluttering mouse use.
class NavList : public QListWidget
{
    Q_OBJECT

public:
    using QListWidget::QListWidget;
    bool hasKeyboardFocus() const { return m_keyboardFocus && hasFocus(); }
    // The mark of the open page travels from this row to the current one.
    void glideFrom(int oldRow);

protected:
    void focusInEvent(QFocusEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    bool m_keyboardFocus = false;
    double m_offset = 0; // of the mark, while it travels
};

// Paints navigation rows: group headings, and pages with icon and name. The
// open page has a tinted ground and a short accent bar, as in Windows itself.
class NavDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    using QStyledItemDelegate::QStyledItemDelegate;

    // Shorter rows when the window is short, so every page fits without scrolling.
    void setCompact(bool compact) { m_compact = compact; }
    bool isCompact() const { return m_compact; }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    bool m_compact = false;
};

// The sidebar: brand, grouped navigation, and the state of the connection to Ubuntu.
class Rail : public QFrame
{
    Q_OBJECT

public:
    explicit Rail(QWidget *parent = nullptr);

    NavList *navList() const { return m_nav; }

    // Adds a group heading row.
    void addGroup(const QString &title);
    // Adds a page row; returns its row number in the list.
    int addPage(const QString &title, int pageIndex, bool simulated, const QString &iconName = {});

    // Selects the row that shows the given page.
    void selectPage(int pageIndex);
    int currentPage() const; // -1 if none

    // The connection at the foot: its state, and the command behind it (tooltip).
    void setBackendStatus(const QString &command, const QString &status,
                          MeasurementState state = MeasurementState::NotTested);

    // Shows or hides the "check again" button and enables it (disabled while a check runs).
    void setCheckAvailable(bool visible, bool enabled);
    QPushButton *checkButton() const { return m_checkButton; }

    // Below this height the navigation rows get shorter.
    static constexpr int kCompactBelowHeight = 640;
    static constexpr int kDefaultWidth = 224;

signals:
    void pageRequested(int pageIndex);
    void checkRequested();
    void settingsRequested();
    void searchRequested(const QRect &from); // global place of the icon

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void paintDot();

    MeasurementState m_state = MeasurementState::NotTested;
    NavList *m_nav = nullptr;
    NavDelegate *m_delegate = nullptr;
    QLabel *m_dot = nullptr;
    QLabel *m_footer = nullptr;
    QPushButton *m_checkButton = nullptr;
};
