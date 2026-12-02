// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/version.h"

#include <QObject>
#include <QTest>

namespace {

class TestVersion final : public QObject
{
    Q_OBJECT

private slots:
    void matchesProjectVersion()
    {
        QCOMPARE(qk::core::versionString(), QStringLiteral(QK_EXPECTED_VERSION));
    }

    void withCommit()
    {
        QCOMPARE(qk::core::versionWithCommit("0.9.0", ""), QStringLiteral("0.9.0"));
        QCOMPARE(qk::core::versionWithCommit("0.9.0", "abc1234"),
                 QStringLiteral("0.9.0+git.abc1234"));
    }
};

} // namespace

QTEST_APPLESS_MAIN(TestVersion)
#include "tst_version.moc"
