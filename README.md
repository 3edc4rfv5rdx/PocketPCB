# PocketPCB

A small, simple editor for schematics and single- or double-sided printed circuit boards, with a library of ESKD parts, an autoplacer, an autorouter (wire links on one-sided boards), DRC and a 3D view. The aim is a board you can order from a factory (Gerber and drill files) or make at home by toner transfer (1:1 layer printing). It is not a KiCad competitor: few features, kept simple.

Written in C++ with Qt 6. Linux first; the code is kept portable. Text is drawn in a built-in stroke font, Newstroke from KiCad, the same on any computer. The interface is in English, Ukrainian and Russian, following the system or chosen in Settings > Language (taken at the next start).

![Schematic](screenshots/schematic.png)
![Board](screenshots/board.png)
![3D view](screenshots/3d.png)

<p>
<img src="screenshots/library-editor.png" alt="Library editor" width="49%">
<img src="screenshots/library-3d.png" alt="A footprint in the 3D view window of the library editor" width="49%">
<img src="screenshots/rules.png" alt="Project rules" width="49%">
</p>

## Download

Ready builds are on the [releases page](https://github.com/3edc4rfv5rdx/PocketPCB/releases): an AppImage for Linux and a zip for Windows (unpack it and run `bin/pocketpcb.exe`). The Windows build is not signed, so on its first start SmartScreen warns of an unknown publisher: More info > Run anyway.

## Status

Usable, in active development. The main things it does:

- Schematic: several sheets, ESKD symbols, buses, net classes; wires follow the parts moved. ERC checks it.
- Library of parts, through-hole and SMD; editors for symbols, footprints and parts; import and export.
- Board: one or two copper sides, any outline, copper areas, slots; updated from the schematic. DRC checks it.
- Autoplacer and autorouter, with wire links for one-sided boards.
- 3D view of the board.
- Output: 1:1 printing for toner transfer, PDF, Gerber and drill files for a factory, BOM.
- Versions of a project, compared with each other.
- Reference of part markings: colour bands, SMD codes and packages.
- Updates itself from GitHub (AppImage).

How to use it is in the user guide: Help > User guide, or [`help/help.html`](help/help.html).

The full list of features is in [`all-features.md`](all-features.md) (English) and [`all-features.ru.md`](all-features.ru.md) (Russian).

The full specification is in [`tz.md`](tz.md) (English) and [`tz.ru.md`](tz.ru.md) (Russian original).

## Building

Needs CMake 3.22+, a C++17 compiler, Qt 6.4+ (Core, Gui, Widgets, PrintSupport, Network, LinguistTools, Test) and zlib. On Ubuntu 24.04:

```
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-tools-dev qt6-l10n-tools qt6-translations-l10n zlib1g-dev
./00-Make.sh
```

`00-Make.sh` configures, builds and runs the tests; a build that passed them is copied to `OUT/pocketpcb`. Open `examples/demo/demo.ppcb` to see a small project.

`14-MakeAppImage.sh` then packs that build into `OUT/pocketpcb-<version>-x86_64.AppImage`, one file with Qt, the built-in library and the user guide inside, keeping the last three. It needs `linuxdeploy` and `linuxdeploy-plugin-qt` in `tools/` (kept out of git) and says how to get them when they are missing.

Windows: every pushed tag `v*` is built on GitHub Actions (`.github/workflows/windows.yml`, Qt for MSVC, zlib from vcpkg) into `pocketpcb-<version>-windows-x64.zip` on the tag's release; unpack it and run `bin/pocketpcb.exe`.

## License

GPL-3.0-or-later, see [`LICENSE`](LICENSE). The Newstroke font (`src/core/strokefont_data.cpp`) is taken from KiCad, GPL-2.0-or-later, by Vladimir Uryvaev and the KiCad developers, after the Hershey fonts.

## Author

[3edc4rfv5rdx.pages.dev](https://3edc4rfv5rdx.pages.dev) · <3edc4rfv5rdx@gmail.com>
