#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The public plugin headers carry the GPL plugin exception (ADR 0017), and its text exists.
#   scripts/check-plugin-licence.sh SOURCE_DIR
set -eu
src=${1:?usage: check-plugin-licence.sh SOURCE_DIR}
id="SPDX-License-Identifier: GPL-3.0-or-later WITH AdditionRef-qkrellm-plugin-exception"
for header in "$src/include/qkrellm/plugin.h" "$src/include/qkrellm/plugin.hpp"; do
    head -n 1 "$header" | grep -qF "$id" || { echo "missing '$id' in $header" >&2; exit 1; }
done
test -s "$src/LICENSES/AdditionRef-qkrellm-plugin-exception.txt" ||
    { echo "missing LICENSES/AdditionRef-qkrellm-plugin-exception.txt" >&2; exit 1; }
for text in GPL-3.0-or-later 0BSD; do
    test -s "$src/LICENSES/$text.txt" || { echo "missing LICENSES/$text.txt" >&2; exit 1; }
done
head -n 1 "$src/plugins/example-c/hello.c" | grep -qF "SPDX-License-Identifier: 0BSD" ||
    { echo "the example plugin must be 0BSD (a template for any plugin)" >&2; exit 1; }
echo "ok: plugin headers under GPL-3.0-or-later with the plugin exception"
