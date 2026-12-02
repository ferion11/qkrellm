// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/devicecatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <string>

using qk::core::discoverDevices;

namespace {

constexpr const char* kSys = QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu/class/hwmon";
constexpr const char* kMounts = QK_FIXTURES_DIR "/proc/linux-6.18-x86_64-20cpu/proc/mounts";

class TestDeviceCatalog final : public QObject
{
    Q_OBJECT

private slots:
    void listsSensorsMountsAndInterfaces()
    {
        QTemporaryDir net;
        for (const char* d : {"lo", "wlan0", "eth0"}) {
            QVERIFY(QDir(net.path()).mkpath(QLatin1StringView(d)));
        }
        QVERIFY(QDir(net.path()).mkpath(QStringLiteral("wlan0/wireless")));
        const auto catalog = discoverDevices(kSys, kMounts, net.path().toStdString());

        const auto zone = std::ranges::find_if(
            catalog.sensors, [](const auto& s) { return s.id == "acpitz.thermal_zone0.temp1"; });
        QVERIFY(zone != catalog.sensors.end());
        QCOMPARE(zone->chip, std::string("acpitz"));
        QVERIFY(zone->temperature);
        QVERIFY(std::ranges::any_of(
            catalog.sensors, [](const auto& s) { return !s.temperature && s.label == "cpu_fan"; }));

        const auto has = [&](const char* point) {
            return std::ranges::any_of(catalog.mounts,
                                       [&](const auto& m) { return m.mountPoint == point; });
        };
        QVERIFY(has("/") && has("/home") && has("/efi"));
        QVERIFY(has("/tmp") && has("/var/tmp/portage")); // tmpfs is offered
        QVERIFY(!has("/proc") && !has("/sys") && !has("/sys/fs/cgroup") && !has("/dev/pts"));
        QCOMPARE(std::ranges::count_if(catalog.mounts,
                                       [](const auto& m) { return m.mountPoint == "/dev/shm"; }),
                 1); // mounted twice in the fixture: listed once

        const std::vector<std::string> interfaces{"eth0", "wlan0"};
        QCOMPARE(catalog.interfaces, interfaces);
        const std::vector<std::string> wireless{"wlan0"};
        QCOMPARE(catalog.wireless, wireless);
    }

    void largeMountsListedWhole()
    {
        // Containers can make /proc/self/mounts far larger than the reader's first 16 KiB.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("mounts"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("/dev/sda1 / ext4 rw,relatime 0 0\n");
        for (int i = 0; i < 800; ++i) { // ~48 KiB of overlay mounts
            f.write(QByteArray("overlay /var/lib/containers/storage/overlay/") +
                    QByteArray::number(i) + "/merged overlay rw,relatime 0 0\n");
        }
        f.write("/dev/sda2 /srv/last ext4 rw,relatime 0 0\n");
        f.close();
        QVERIFY(QFileInfo(path).size() > qint64{40} * 1024);
        QTemporaryDir net;
        const auto catalog = discoverDevices(kSys, path.toStdString(), net.path().toStdString());
        QVERIFY(std::ranges::any_of(catalog.mounts,
                                    [](const auto& m) { return m.mountPoint == "/srv/last"; }));
    }

    void missingSourcesGiveEmptyLists()
    {
        const auto catalog = discoverDevices("/nonexistent/qk/hwmon", "/nonexistent/qk/mounts",
                                             "/nonexistent/qk/net");
        QVERIFY(catalog.sensors.empty() && catalog.mounts.empty() && catalog.interfaces.empty() &&
                catalog.wireless.empty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestDeviceCatalog)
#include "tst_devicecatalog.moc"
