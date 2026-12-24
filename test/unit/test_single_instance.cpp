#include "ipc/SingleInstance.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest/QtTest>

#include <atomic>

using namespace relay::ipc;

class TestSingleInstance : public QObject {
    Q_OBJECT

private slots:
    void serverReceivesCommandsAndBlocksSecondServer() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString scope = dir.filePath(QStringLiteral("config.json"));

        SingleInstance primary(scope);
        QVERIFY(primary.startServer());

        QSignalSpy spy(&primary, &SingleInstance::commandReceived);

        std::atomic<bool> secondStartSucceeded{true};
        std::atomic<bool> pingOk{false};
        std::atomic<bool> toggleOk{false};
        std::atomic<bool> done{false};
        QString pingReply;
        QString toggleReply;

        QThread *clientThread = QThread::create([&]() {
            SingleInstance secondary(scope);
            secondStartSucceeded.store(secondary.startServer());
            pingOk.store(secondary.sendCommand(QStringLiteral("PING"), &pingReply));
            toggleOk.store(secondary.sendCommand(QStringLiteral("TOGGLE_PAUSE"), &toggleReply));
            done.store(true);
        });
        clientThread->start();

        QTRY_VERIFY_WITH_TIMEOUT(done.load(), 3000);
        clientThread->wait();
        delete clientThread;

        QVERIFY(!secondStartSucceeded.load());
        QVERIFY(pingOk.load());
        QCOMPARE(pingReply, QStringLiteral("PONG"));
        QVERIFY(toggleOk.load());
        QCOMPARE(toggleReply, QStringLiteral("OK"));
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.takeFirst().at(0).toString(), QStringLiteral("TOGGLE_PAUSE"));
    }
};

QTEST_MAIN(TestSingleInstance)
#include "test_single_instance.moc"
