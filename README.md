# mactop

A small Apple Silicon monitor with terminal and native menu-bar interfaces. CPU, memory, swap, and processes. No sudo required.

Personal project, shared as-is. No support or maintenance commitments.

**Terminal**

![mactop terminal interface with sample data](docs/screenshot.png)

**Menu bar**

<img src="docs/menubar.png" alt="mactop CPU and memory pressure badges and CPU popover with sample data" width="338">

## Run

Build with Blood 0.0.22 and Clang 16+ on Apple Silicon. Live readings are
validated on the M5 Pro with macOS 27.

```sh
(cd blood && blood build mactop.main --release -o ../target/mactop)
./target/mactop
```

Press `?` for controls. Minimum terminal size is 80×24. Use `--sample` for one
JSON snapshot or `--demo` for synthetic data.

## Menu bar app

Also requires Swift 6.2+ (Xcode or Command Line Tools).

```sh
./scripts/run-app
```

Separate CPU activity and memory pressure items open detail popovers. Both
interfaces use the same Blood collector. See the
[development notes](docs/DEVELOPMENT.md#native-app).

## License

[MIT](LICENSE).

Inspired by [btop](https://github.com/aristocratos/btop) and [macmon](https://github.com/vladkens/macmon). See [third-party notices](THIRD_PARTY_NOTICES.md) for attribution and implementation references.
