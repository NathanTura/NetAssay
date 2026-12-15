// Phase 1 probe: can QProcess call a Bash script in Ubuntu WSL with an argument
// list, get JSON back on stdout, and see the real exit code?
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTextStream>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    const QString script = QCoreApplication::arguments().value(1);

    const QStringList args{
        "-d", "Ubuntu", "--exec", "/usr/bin/bash", script,
        "plain", "two words", "x; rm -rf ~", "$(whoami)", "\"quoted\"", "back\\slash"};

    QProcess p;
    QElapsedTimer t;
    t.start();
    p.start("wsl.exe", args);
    if (!p.waitForStarted(5000)) {
        out << "START FAILED: " << p.errorString() << "\n";
        return 1;
    }
    if (!p.waitForFinished(30000)) {
        out << "TIMEOUT\n";
        p.kill();
        return 1;
    }
    const QByteArray so = p.readAllStandardOutput();
    out << "elapsed_ms=" << t.elapsed() << " exitStatus=" << p.exitStatus()
        << " exitCode=" << p.exitCode() << "\n";
    out << "stdout=" << so;
    out << "stderr=" << p.readAllStandardError() << "\n";

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(so, &err);
    out << "json_ok=" << (err.error == QJsonParseError::NoError)
        << " argc=" << doc.object().value("argc").toInt() << "\n";
    return 0;
}
