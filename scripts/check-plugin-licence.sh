#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The public plugin headers carry the GPL plugin exception (ADR 0017), and its text exists.
#   scripts/check-plugin-licence.sh SOURCE_DIR
set -eu
src=${1:?usage: check-plugin-licence.sh SOURCE_DIR}
id="SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-qkrellm-plugin-exception"
for header in "$src/include/qkrellm/plugin.h" "$src/include/qkrellm/plugin.hpp"; do
    head -n 1 "$header" | grep -qF "$id" || { echo "missing '$id' in $header" >&2; exit 1; }
done
test -s "$src/LICENSES/qkrellm-plugin-exception.txt" ||
    { echo "missing LICENSES/qkrellm-plugin-exception.txt" >&2; exit 1; }
echo "ok: plugin headers under GPL-3.0-or-later with the plugin exception"
