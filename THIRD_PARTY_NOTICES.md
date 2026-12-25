# Third-party notices

## macmon

The native CPU adapter's IOReport bindings, channel discovery, and Apple Silicon
DVFS table interpretation are based on research and implementation in
[macmon](https://github.com/vladkens/macmon), revision
`9c6b7398eacffc700597d2419f1c5731a7da14c5`.

## Blood

The binaries include the runtime, standard library, and packages from
[Blood](https://github.com/anomalyco/blood), v0.0.22.

## MIT License

Copyright (c) 2024 vladkens

Copyright (c) 2026 Anomaly

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Other references

- [Veil](https://github.com/victhorio/veil): native menu-bar ownership, AppKit/
  SwiftUI popover hosting and sizing, and development window-capture workflow.
  Shared code is MIT-licensed, copyright 2026 Victhor Sartório, as in [LICENSE](LICENSE).
- [btop](https://github.com/aristocratos/btop): terminal-monitor inspiration and
  performance comparisons.
- [socpowerbud](https://github.com/dehydratedpotato/socpowerbud): cross-checking
  private IOReport function declarations.
- Apple's [IOKitUser](https://github.com/apple-oss-distributions/IOKitUser) and
  [XNU](https://github.com/apple-oss-distributions/xnu): native API definitions
  and memory-accounting semantics.
