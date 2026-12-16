#pragma once

#include <QFrame>

class QGridLayout;
class QLabel;
class QVariantAnimation;
class StatusStamp;

// A thin indeterminate progress rule: a short segment that travels across a
// hairline while work is running. It only animates while visible and active.
class ProgressRule : public QWidget
{
    Q_OBJECT

public:
    explicit ProgressRule(QWidget *parent = nullptr);

    void setActive(bool active);
    bool isActive() const { return m_active; }

    QSize sizeHint() const override { return {200, 3}; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void syncAnimation();

    QVariantAnimation *m_animation = nullptr;
    qreal m_phase = 0.0;
    bool m_active = false;
};

// The one widget for "there is nothing real to show here, and here is why":
//   Empty       - nothing has been collected yet
//   Loading     - a command is running (shows the progress rule)
//   Error       - a command failed (detail shows the real error, verbatim)
//   Unavailable - cannot run here (missing tool, permission, interface)
//   Planned     - the feature is not built yet (lists the commands it will run)
class StatePanel : public QFrame
{
    Q_OBJECT

public:
    enum class Kind { Empty, Loading, Error, Unavailable, Planned };
    Q_ENUM(Kind)

    explicit StatePanel(Kind kind, QWidget *parent = nullptr);

    void setKind(Kind kind);
    // While loading, grey rows stand where a list or table will appear.
    void setLoadsRows(bool rows) { m_hasShape = rows; }
    Kind kind() const { return m_kind; }

    void setTitle(const QString &title);
    QString title() const;
    void setBody(const QString &body);

    // Verbatim text (error output, reason). Monospace and selectable.
    void setDetail(const QString &detail);
    QString detail() const;

    void setCommandsHeading(const QString &heading);
    void addCommand(const QString &command, const QString &purpose);
    void clearCommands();
    int commandCount() const { return m_commandCount; }

private:
    Kind m_kind;
    StatusStamp *m_stamp = nullptr;
    class Skeleton *m_skeleton = nullptr;
    bool m_hasShape = false;
    ProgressRule *m_progress = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_body = nullptr;
    QLabel *m_detail = nullptr;
    QLabel *m_commandsHeading = nullptr;
    QWidget *m_commands = nullptr;
    QGridLayout *m_commandGrid = nullptr;
    int m_commandCount = 0;
};
