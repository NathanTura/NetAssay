#pragma once

#include "assistant/Explainer.h"

#include <QAbstractButton>
#include <QFrame>
#include <QLayout>
#include <functional>

class QLabel;
class QPushButton;
class QScrollArea;
class QTimer;
class QVBoxLayout;

// Assay's round button. A click opens or closes her window, dragging moves her
// to any place in the window. The symbol turns into a cross while she is open.
class AssayButton : public QAbstractButton
{
    Q_OBJECT

public:
    explicit AssayButton(QWidget *parent = nullptr);
    QSize sizeHint() const override { return {kSize, kSize}; }
    QRect circle() const { return geometry().adjusted(kAir, kAir, -kAir, -kAir); } // in the parent

    static constexpr int kCircle = 52;
    static constexpr int kAir = 8; // around it, for the shadow
    static constexpr int kSize = kCircle + 2 * kAir;

signals:
    void dragged(const QPoint &topLeft); // where the circle should go, in the parent
    void dropped();

protected:
    void paintEvent(QPaintEvent *event) override;
    bool hitButton(const QPoint &pos) const override; // only the circle
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    QPoint m_pressedAt;  // global
    QPoint m_circleWas;
    bool m_moving = false;
    double m_open = 0;   // 0: speech bubble, 1: cross
    bool m_byKeyboard = false; // the ring is for people who use the keyboard
    double m_press = 0;  // the circle gives way a little under the finger
};

// Puts buttons beside each other and starts a new row when one does not fit.
class ChipLayout : public QLayout
{
public:
    explicit ChipLayout(int gap)
        : m_gap(gap)
    {
    }
    ~ChipLayout() override;
    void addItem(QLayoutItem *item) override { m_items << item; }
    int count() const override { return int(m_items.size()); }
    QLayoutItem *itemAt(int index) const override { return m_items.value(index); }
    QLayoutItem *takeAt(int index) override { return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(QRect(0, 0, width, 0), false); }
    QSize sizeHint() const override { return minimumSize(); }
    QSize minimumSize() const override;
    void setGeometry(const QRect &rect) override;

private:
    int arrange(const QRect &rect, bool apply) const;

    QList<QLayoutItem *> m_items;
    int m_gap;
};

// Assay, the assistant: a window beside the round button, over the page.
// It offers the questions that fit the open page and answers them from what that
// page shows. It starts no test and changes nothing. Changing pages neither
// closes it nor removes its answers.
class AssayPanel : public QFrame
{
    Q_OBJECT

public:
    // Returns what a page shows now; an empty id means the open page.
    using Source = std::function<PageContext(const QString &pageId)>;

    // Experiments beside the questions, for pages that have some (Topology).
    struct Simulations
    {
        std::function<QList<AssayQuestion>()> offered; // for the open page
        std::function<AssayAnswer(const AssayQuestion &)> run;
        std::function<QString()> heading;
        std::function<QString()> only; // a heading when nothing else may be asked now; else empty
    };

    explicit AssayPanel(Source source, QWidget *parent = nullptr);
    void setSimulations(const Simulations &simulations) { m_simulations = simulations; }

    void refreshQuestions(); // after the page or its selection changed
    void ask(const AssayQuestion &question);
    void say(const AssayAnswer &answer) { add(answer); } // something happened that she comments on
    void clear();

    const QList<AssayAnswer> &answers() const { return m_answers; }
    QList<QPushButton *> questionButtons() const { return m_buttons; }
    QList<QPushButton *> simulationButtons() const { return m_simulationButtons; }
    QPushButton *clearButton() const { return m_clear; }
    static QString plainText(const AssayAnswer &answer); // what Copy puts on the clipboard
    static QString richText(const QString &answer);      // escaped, with paragraphs and the values in bold

    // Grows out of the button and shrinks back into it. `origin` is the middle
    // of the button, in the coordinates of the parent.
    void setOpen(bool open, const QPoint &origin);
    bool isOpen() const { return m_open; }

    // Puts the window beside the circle, on the side with more room, inside `area`.
    // When it has to change sides it glides there.
    void placeBeside(const QRect &circle, const QRect &area);
    QRect card() const { return m_home; } // the visible window, without its shadow

    // The size the user chose by dragging an edge. A small app window gives less.
    QSize wantedSize() const { return m_wanted; }
    void setWantedSize(const QSize &size); // invalid: the normal size
    Qt::Edges freeEdges() const { return m_free; } // the two that can be dragged; the others stay at the button

    static constexpr int kWidth = 380;
    static constexpr int kHeight = 600;
    static constexpr QSize kSmallest{300, 320};
    static constexpr int kShadow = 18;
    static constexpr int kMostAnswers = 60;
    static constexpr int kGap = 10; // to the button

signals:
    void closeRequested();
    void sizeWanted(); // while an edge is dragged: placeBeside() is needed
    void sizeChosen(); // the mouse let go
    void dragStarted(); // by the title
    void dragged(const QPoint &by); // since dragStarted()
    void dropped();

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend class AssayEdge;
    void fitQuestions();
    void putEdges();
    void moveHome();
    void offer(QWidget *host, QList<QPushButton *> &buttons, const QList<AssayQuestion> &questions);
    void add(const AssayAnswer &answer);
    QWidget *makeEntry(const AssayAnswer &answer);

    Source m_source;
    Simulations m_simulations;
    QList<AssayAnswer> m_answers;
    QString m_offered; // the questions now on the buttons

    bool m_open = false;
    QSize m_wanted{kWidth, kHeight};
    QRect m_home;
    QPointF m_late;                    // how far it still lags behind after changing sides
    Qt::Edges m_free = Qt::LeftEdge | Qt::TopEdge;
    QList<class AssayEdge *> m_edges;
    class AssayZoom *m_zoom = nullptr; // its picture, while it opens or closes
    std::optional<QPoint> m_titleHeld;

    QWidget *m_title = nullptr;
    QLabel *m_about = nullptr;
    QWidget *m_hello = nullptr;
    QPushButton *m_clear = nullptr;
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_entries = nullptr;
    QScrollArea *m_askScroll = nullptr; // questions and simulations
    QWidget *m_questions = nullptr;
    QList<QPushButton *> m_buttons;
    QLabel *m_simulationsTitle = nullptr;
    QWidget *m_simulationsHost = nullptr;
    QList<QPushButton *> m_simulationButtons;
    QTimer *m_watch = nullptr;
};
