# qkrellm

A lightweight system monitor in the spirit of [GKrellM](http://gkrellm.srcbox.net/),
written in **Qt 6**: a compact stack of charts and meters for CPU, memory, network, disks
and sensors, extensible through a **stable C plugin API**. Linux only.

> **Status:** early development — M2 done: clock, CPU, load, memory/swap, disks,
> filesystems, network, temperatures/fans, battery and uptime, sampled once per second
> (≈ 2.8 MiB private memory, ≈ 0.15 % of one core). Configuration and themes arrive in M3.
> See [docs/roadmap.md](docs/roadmap.md).

## Try it

The AppImage (x86_64, glibc 2.35+, X11 or XWayland) of the
[latest release](https://github.com/ferion11/qkrellm/releases/latest) is
`qkrellm-<version>-x86_64.AppImage`:

```sh
chmod +x qkrellm-*-x86_64.AppImage && ./qkrellm-*-x86_64.AppImage
```

A development AppImage, `qkrellm-git-g<commit>-x86_64.AppImage`, is rebuilt on every push to
`main` and published as the
[`continuous-master` pre-release](https://github.com/ferion11/qkrellm/releases/tag/continuous-master).
It is a snapshot of the current state, not a stable release; `qkrellm --version` shows its
commit (`X.Y.Z+git.<commit>`).

## Goals

- **Frugal:** ≤ 16 MiB private memory, ≈ 0 % idle CPU, fast startup
  ([resource budget](docs/resource-budget.md)); links only Qt Core/Gui/Widgets.
- **Modern plugin API:** a stable C ABI (v1.0) usable from C, C++, Rust…, independent of
  Qt versions ([plugin API](docs/plugin-api.md)); bundled plugins: CPU frequency, ping,
  moon phase.
- **Simple, tested internals:** pure parsers tested against real kernel snapshots and fuzzed.

## Build

```sh
cmake --workflow --preset dev                       # Debug build + tests
cmake --preset release && cmake --build --preset release
/tmp/qkrellm/build/release/src/app/qkrellm
```

Build trees live in `/tmp/qkrellm/` — the source tree stays clean. Requirements and
workflow: [CONTRIBUTING.md](CONTRIBUTING.md) and [AGENTS.md](AGENTS.md).

## Documentation

- [Architecture](docs/architecture.md) · [Decisions (ADRs)](docs/adr/README.md) ·
  [Roadmap](docs/roadmap.md) · [Changelog](CHANGELOG.md) · [Security](SECURITY.md)

## License

GPL-3.0-or-later. See [LICENSE](LICENSE). The plugin headers (`include/qkrellm/`) carry an
additional permission so that plugins may use any licence:
[LICENSES/AdditionRef-qkrellm-plugin-exception.txt](LICENSES/AdditionRef-qkrellm-plugin-exception.txt).
The example plugin (`plugins/example-c/`) is 0BSD.
