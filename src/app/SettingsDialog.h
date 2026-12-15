#pragma once

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;

// Appearance, ping target and Ubuntu distribution. The appearance changes at
// once, so it can be judged; Cancel brings the previous one back.
class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget *parent = nullptr);

    QComboBox *appearanceBox() const { return m_appearance; }
    QLineEdit *targetEdit() const { return m_target; }
    QLineEdit *distroEdit() const { return m_distro; }
    QString problemText() const;

    void accept() override;
    void reject() override;

signals:
    void pingTargetChanged();

private:
    int m_before = 0;
    QComboBox *m_appearance = nullptr;
    QLineEdit *m_target = nullptr;
    QLineEdit *m_distro = nullptr;
    QLabel *m_problem = nullptr;
};
