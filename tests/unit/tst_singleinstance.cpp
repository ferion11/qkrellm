// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/singleinstance.h"

#include <QFile>
#include <QObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using qk::app::displayKey;
using qk::app::SingleInstance;

namespace {

class TestSingleInstance final : public QObject
{
    Q_OBJECT

private slots:
    void secondIsRefusedAndActivatesTheFirst()
    {
        const QTemporaryDir dir;
        SingleInstance first(dir.path(), QStringLiteral("k"));
        QCOMPARE(first.state(), SingleInstance::State::Primary);
        QSignalSpy activated(&first, &SingleInstance::activationRequested);

        const SingleInstance second(dir.path(), QStringLiteral("k"));
        QCOMPARE(second.state(), SingleInstance::State::AlreadyRunning);
        QVERIFY(second.activateRunning());
        QVERIFY(second.activateRunning()); // several at once: one activation
        QTRY_COMPARE(activated.count(), 1);
        QVERIFY(second.activateRunning());
        QTRY_COMPARE(activated.count(), 2);
    }

    void anotherDisplayIsIndependent()
    {
        const QTemporaryDir dir;
        const SingleInstance first(dir.path(), QStringLiteral("a"));
        const SingleInstance second(dir.path(), QStringLiteral("b"));
        QCOMPARE(second.state(), SingleInstance::State::Primary);
    }

    void releasedWhenTheFirstEnds()
    {
        const QTemporaryDir dir;
        auto first = std::make_unique<SingleInstance>(dir.path(), QStringLiteral("k"));
        first.reset();
        const SingleInstance next(dir.path(), QStringLiteral("k"));
        QCOMPARE(next.state(), SingleInstance::State::Primary);
    }

    void secondDoesNotTakeTheSocketAway()
    {
        const QTemporaryDir dir;
        SingleInstance first(dir.path(), QStringLiteral("k"));
        QSignalSpy activated(&first, &SingleInstance::activationRequested);
        std::make_unique<SingleInstance>(dir.path(), QStringLiteral("k")).reset();
        const SingleInstance third(dir.path(), QStringLiteral("k"));
        QVERIFY(third.activateRunning());
        QTRY_COMPARE(activated.count(), 1);
    }

    void leftoverSocketFileIsReplaced()
    {
        // A crash leaves the files behind; the kernel released the lock.
        const QTemporaryDir dir;
        {
            QFile stale(dir.filePath(QStringLiteral("qkrellm-k.sock")));
            QVERIFY(stale.open(QIODevice::WriteOnly));
        }
        SingleInstance first(dir.path(), QStringLiteral("k"));
        QCOMPARE(first.state(), SingleInstance::State::Primary);
        QSignalSpy activated(&first, &SingleInstance::activationRequested);
        const SingleInstance second(dir.path(), QStringLiteral("k"));
        QVERIFY(second.activateRunning());
        QTRY_COMPARE(activated.count(), 1);
    }

    void unusableDirectoryNeverBlocksTheStart()
    {
        const SingleInstance none(QStringLiteral("/nonexistent-qk"), QStringLiteral("k"));
        QCOMPARE(none.state(), SingleInstance::State::Unavailable);
        QVERIFY(!none.activateRunning());
    }

    void displayKeys()
    {
        QCOMPARE(displayKey(QStringLiteral("xcb"), ":0", {}), QStringLiteral("xcb-_0"));
        // The same X display, with and without the screen number.
        QCOMPARE(displayKey(QStringLiteral("xcb"), ":0.0", {}), QStringLiteral("xcb-_0"));
        QCOMPARE(displayKey(QStringLiteral("xcb"), ":10.0", {}), QStringLiteral("xcb-_10"));
        QCOMPARE(displayKey(QStringLiteral("xcb"), "host.example:1.0", {}),
                 QStringLiteral("xcb-host.example_1"));
        QCOMPARE(displayKey(QStringLiteral("wayland"), ":0", "wayland-1"),
                 QStringLiteral("wayland-wayland-1"));
        QCOMPARE(displayKey(QStringLiteral("wayland"), {}, "/run/x/wayland-1"),
                 QStringLiteral("wayland-_run_x_wayland-1"));
        QCOMPARE(displayKey(QStringLiteral("offscreen"), ":0", "wayland-1"),
                 QStringLiteral("offscreen"));
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestSingleInstance)
#include "tst_singleinstance.moc"
