#pragma once

#include "assistant/Explainer.h"

#include <QAbstractButton>
#include <QFrame>
#include <functional>

class QLabel;
class QPushButton;
class QScrollArea;
class QTimer;
class QVBoxLayout;

// The round button at the bottom right of every page. Its symbol turns into a
// cross while Assay is open.
class AssayButton : public QAbstractButton
{
    Q_OBJECT

public:
    explicit AssayButton(QWidget *parent = nullptr);
    QSize sizeHint() const override { return {kSize, kSize}; }

    static constexpr int kCircle = 52;
    static constexpr int kSize = kCircle + 16; // room for the shadow

protected:
    void paintEvent(QPaintEvent *event) override;
    bool hitButton(const QPoint &pos) const override; // only the circle
    void focusInEvent(QFocusEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    double m_open = 0;  // 0: speech bubble, 1: cross
    bool m_byKeyboard = false; // the ring is for people who use the keyboard
    double m_press = 0; // the circle gives way a little under the finger
};

// Assay, the assistant: a card above the round button, over the page. It offers the questions
// that fit the open page and answers them from what that page shows.
// It starts no test and changes nothing. Changing pages neither closes it nor
// removes its answers.
class AssayPanel : public QFrame
{
    Q_OBJECT

public:
    // Returns what a page shows now; an empty id means the open page.
    using Source = std::function<PageContext(const QString &pageId)>;

    explicit AssayPanel(Source source, QWidget *parent = nullptr);

    void refreshQuestions(); // after the page or its selection changed
    void ask(const AssayQuestion &question);
    void clear();

    const QList<AssayAnswer> &answers() const { return m_answers; }
    QList<QPushButton *> questionButtons() const { return m_buttons; }
    QPushButton *clearButton() const { return m_clear; }
    static QString plainText(const AssayAnswer &answer); // what Copy puts on the clipboard

    // Grows out of the button and shrinks back into it. `origin` is the middle
    // of the button, in the coordinates of the parent.
    void setOpen(bool open, const QPoint &origin);
    bool isOpen() const { return m_open; }
    void place(const QRect &card); // the visible card, without its shadow
    QRect card() const { return m_home.adjusted(kShadow, kShadow, -kShadow, -kShadow); }

    static constexpr int kWidth = 380;
    static constexpr int kHeight = 620;
    static constexpr int kShadow = 18;

signals:
    void closeRequested();

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QWidget *makeEntry(const AssayAnswer &answer);

    Source m_source;
    bool m_open = false;
    QRect m_home;                       // where it belongs, with shadow
    class AssayZoom *m_zoom = nullptr;  // its picture, while it opens or closes
    QList<AssayAnswer> m_answers;
    QString m_offered; // the questions now on the buttons
    QLabel *m_about = nullptr;
    QLabel *m_hello = nullptr;
    QPushButton *m_clear = nullptr;
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_entries = nullptr;
    QVBoxLayout *m_questions = nullptr;
    QList<QPushButton *> m_buttons;
    QTimer *m_watch = nullptr;
};
