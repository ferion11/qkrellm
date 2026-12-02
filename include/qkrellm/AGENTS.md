# Public plugin ABI — rules for editing this directory

Everything here is a **public contract** consumed by separately compiled plugins
(ADR 0004, `docs/plugin-api.md`). A mistake here breaks plugins silently at runtime.

## plugin.h (C11)

- Must compile as C11 (`-std=c11 -Wpedantic`) and as C++20. No Qt, no C++ types, no
  `bool` from `<stdbool.h>` in structs (use `uint32_t` flags), no bit-fields, no
  `long`/`size_t` in structs (use fixed-width types), no enums as struct field types
  (store as `uint32_t`; enums are for values only).
- Every struct starts with `uint32_t struct_size`. **Append only**: never reorder, remove,
  rename-with-new-meaning or retype a field. Keep explicit padding (`reserved*`) so layout
  is identical on all compilers.
- Adding a field / function pointer / enum value → bump `QK_ABI_VERSION_MINOR`.
  Anything incompatible → bump `QK_ABI_VERSION_MAJOR` **and write an ADR**.
- Readers must guard new fields with `QK_HAS_FIELD`.
- **v1.0 is frozen (ADR 0017).** Never change a 1.0 field, value, size rule or behaviour
  described in `docs/plugin-api.md`. A new field/function is appended, commented
  "since 1.N", and the host reads it only after `QK_HAS_FIELD`; keep the 1.0 sizes in
  `src/pluginhost/abisizes.h` (turn its `==` asserts into `>=` on the first append).
- Both headers keep the SPDX line `GPL-3.0-or-later WITH
  AdditionRef-qkrellm-plugin-exception` (`abi.headers_spdx`).
- The 1.0 layout and values are pinned in `tests/abi/abi_layout.h` (every field, 64- and
  32-bit; `abi.layout_32bit` compiles the 32-bit half). Never edit a 1.0 pin; add pins for
  new fields.

## plugin.hpp (C++20 wrapper)

- Header-only, adds no ABI. Must not throw across the C boundary — keep `noexcept` and
  the `try/catch` firewall in `detail::create`.

## Checklist for any change here (the `abi-change` skill automates it)

1. Update `_Static_assert` layout pins in `tests/abi/abi_c11.c`.
2. Extend `tests/abi/abi_cpp.cpp` and/or `plugins/example-c/hello.c` to exercise the change.
3. `ctest --preset dev -R abi` and `cmake --workflow --preset asan` pass.
4. Update `docs/plugin-api.md` (contract + versioning table) and `CHANGELOG.md`.
5. Ask the `abi-guardian` agent to review the diff.
