// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/version.h"

#include <qkrellm/core/version.h>

namespace qk::core {

QString versionString()
{
    return versionWithCommit(kVersionString, kBuildCommit);
}

QString versionWithCommit(const char* version, const char* commit)
{
    QString result = QString::fromLatin1(version);
    if (commit != nullptr && *commit != '\0') {
        result += QLatin1String("+git.") + QString::fromLatin1(commit);
    }
    return result;
}

} // namespace qk::core
