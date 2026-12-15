#pragma once

#include "ui/Theme.h"

#include <QLabel>

// A measured value in the monospaced face, next to a caption in the normal one.
// That face sits higher in its line, so the text is moved down by two pixels.
// The extra height has to be part of every size the label reports; a minimum
// height alone is ignored by layouts with wrapping text.
class MonoLabel : public QLabel
{
public:
    explicit MonoLabel(QWidget *parent = nullptr)
        : QLabel(parent)
    {
        setFont(Theme::monoFont(13));
        setContentsMargins(0, 2, 0, 0);
        setTextInteractionFlags(Qt::TextSelectableByMouse);
    }
    QSize sizeHint() const override { return QLabel::sizeHint() + QSize(0, kExtra); }
    QSize minimumSizeHint() const override { return QLabel::minimumSizeHint() + QSize(0, kExtra); }
    int heightForWidth(int width) const override
    {
        const int h = QLabel::heightForWidth(width);
        return h < 0 ? h : h + kExtra;
    }

private:
    static constexpr int kExtra = 3;
};
