#pragma once

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;

// Appearance, animations, ping target and Ubuntu distribution. The first two
// change at once, so they can be judged; Cancel brings the previous ones back.
class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget *parent = nullptr);

    QComboBox *appearanceBox() const { return m_appearance; }
    QComboBox *animationsBox() const { return m_animations; }
    QLineEdit *targetEdit() const { return m_target; }
    QLineEdit *distroEdit() const { return m_distro; }
    QString problemText() const;

    void accept() override;
    void reject() override;

signals:
    void pingTargetChanged();

private:
    int m_before = 0;
    int m_animationsBefore = 0;
    QComboBox *m_animations = nullptr;
    QComboBox *m_appearance = nullptr;
    QLineEdit *m_target = nullptr;
    QLineEdit *m_distro = nullptr;
    QLabel *m_problem = nullptr;
};
