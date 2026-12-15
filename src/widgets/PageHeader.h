#pragma once

#include <QWidget>

class QBoxLayout;
class QHBoxLayout;
class QLabel;
class QPushButton;

// The header every page starts with: title, one-line description, an optional
// SIMULATED tag, and an optional meta strip on the right (key over value).
class PageHeader : public QWidget
{
    Q_OBJECT

public:
    PageHeader(const QString &title, const QString &description, QWidget *parent = nullptr);

    QString title() const;

    // Adds a key/value pair to the meta strip; returns the value label so the
    // page can update it later.
    QLabel *addMeta(const QString &key, const QString &value, const QString &toolTip = {});

    // Adds a button at the right end of the header (after the meta strip).
    QPushButton *addAction(const QString &text, const QString &toolTip = {});

    // Adds a quiet on/off button with an icon, e.g. for an inspector.
    QPushButton *addToggle(const QString &text, const QString &iconName, const QString &toolTip = {});

    // Marks the page as showing simulated (not real) data.
    void setSimulated(bool simulated);
    bool isSimulated() const;

    // When the title and the meta strip do not fit side by side, the strip
    // moves below the title, so a header never forces the window wider.
    bool isStacked() const;
    QSize minimumSizeHint() const override;

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QBoxLayout *m_outer = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_simulatedTag = nullptr;
    QHBoxLayout *m_metaRow = nullptr;
};
