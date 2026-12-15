// Unit tests: Windows -> WSL path conversion and backend folder discovery.

#include <QFileInfo>
#include <QtTest>

#include "core/BackendConfig.h"

class TestWslPaths : public QObject
{
    Q_OBJECT

private slots:
    void convertsWindowsPaths_data()
    {
        QTest::addColumn<QString>("windows");
        QTest::addColumn<QString>("wsl");
        QTest::newRow("backslashes") << "C:\\Users\\user\\Desktop\\NetmanQT\\backend\\x.sh"
                                     << "/mnt/c/Users/user/Desktop/NetmanQT/backend/x.sh";
        QTest::newRow("forward slashes") << "C:/Users/user/x.sh" << "/mnt/c/Users/user/x.sh";
        QTest::newRow("lower-case drive letter") << "D:/Data/a b.sh" << "/mnt/d/Data/a b.sh";
        QTest::newRow("dot segments cleaned") << "C:/a/./b/../c.sh" << "/mnt/c/a/c.sh";
        QTest::newRow("drive root") << "E:" << "/mnt/e/";
        QTest::newRow("wsl.localhost share") << "\\\\wsl.localhost\\Ubuntu\\home\\user\\x.sh"
                                             << "/home/user/x.sh";
        QTest::newRow("wsl$ share") << "//wsl$/Ubuntu/tmp/x.sh" << "/tmp/x.sh";
        QTest::newRow("network share is refused") << "\\\\server\\share\\x.sh" << "";
        QTest::newRow("relative path is refused") << "backend/x.sh" << "";
    }

    void convertsWindowsPaths()
    {
        QFETCH(QString, windows);
        QFETCH(QString, wsl);
        QCOMPARE(WslPath::fromWindows(windows), wsl);
    }

    void locatesBackendFolder()
    {
        const QString dir = BackendConfig::locateBackendDir();
        QVERIFY2(!dir.isEmpty(), "backend folder with lib/common.sh not found");
        QVERIFY(QFileInfo::exists(dir + QStringLiteral("/lib/common.sh")));
        QVERIFY(QFileInfo::exists(dir + QStringLiteral("/system/env_check.sh")));
    }

    void environmentVariableWins()
    {
        const QString real = BackendConfig::locateBackendDir();
        qputenv("NETMAN_BACKEND_DIR", "C:/definitely/not/here");
        QCOMPARE(BackendConfig::locateBackendDir(), real); // invalid override is ignored
        qputenv("NETMAN_BACKEND_DIR", real.toUtf8());
        QCOMPARE(BackendConfig::locateBackendDir(), real);
        qunsetenv("NETMAN_BACKEND_DIR");
    }

    void defaultsNeverUseTheWslDefaultDistro()
    {
        // The WSL default distro on the development machine is docker-desktop;
        // the app must always name its distro explicitly.
        QCOMPARE(BackendConfig::defaults().distro, QStringLiteral("Ubuntu"));
    }
};

QTEST_GUILESS_MAIN(TestWslPaths)
#include "tst_wslpaths.moc"
