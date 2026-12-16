# PocketPCB

A small, simple editor for schematics and single- or double-sided printed circuit boards, with a library of ESKD parts, an autoplacer, an autorouter (wire links on one-sided boards), DRC and a 3D view. The aim is a board you can order from a factory (Gerber and drill files) or make at home by toner transfer (1:1 layer printing). It is not a KiCad competitor: few features, kept simple.

Written in C++ with Qt 6. Linux first; the code is kept portable. Text is drawn in a built-in stroke font, Newstroke from KiCad, the same on any computer. The interface is in English, Ukrainian and Russian, following the system or chosen in Settings > Language (taken at the next start).

![Schematic](screenshots/schematic.png)
![Board](screenshots/board.png)
![3D view](screenshots/3d.png)

<p>
<img src="screenshots/library-editor.png" alt="Library editor" width="49%">
<img src="screenshots/rules.png" alt="Project rules" width="49%">
</p>

## Download

Ready builds are on the [releases page](https://github.com/3edc4rfv5rdx/PocketPCB/releases): an AppImage for Linux and a zip for Windows (unpack it and run `bin/pocketpcb.exe`). The Windows build is not signed, so on its first start SmartScreen warns of an unknown publisher: More info > Run anyway.

## Status

Early development. What works now (the user guide, Help > User guide or [`help/help.html`](help/help.html), tells how):

- Projects: a folder each, JSON files, backups, autosave, recent projects.
- Versions: numbered zips in `versions/`, a Versions panel, restore, a read-only copy, comparison with the current project or of two versions.
- Project properties: title block, designator style, copper sides, net classes, rules.
- Part of a net in another class, chosen by its wires on the schematic, routed in that class on the board.
- Library: built-in parts with ESKD symbols, SMD ones in a section of their own, your own and the project's copy; Update parts from library; delete from your own; export it to a dated zip; import someone's zip as a separate read-only library.
- Library editor: opens the footprint, symbol or part of the part in the Properties panel; footprints in tabs, pads, oval holes, rows and DIP, silkscreen, REF and VALUE places, pad clearance, body for 3D of several pieces (boxes, cylinders, cones, domes) dragged with the mouse, origin, Save as, copy and paste between tabs, recent items.
- Symbol editor: pins on the 2.54 mm grid, drawings, pin numbers, names and types, interchangeable pins, power symbols, ready-made ESKD pieces and chips.
- Part editor: symbol, units of a part of several, footprints, prefixes, group, mating part, names; every pin checked for a pad.
- Schematic: sheets, parts and their units (turned, mirrored either way), gate swapping, Show on board for parts chosen, a line from texts put aside to their part, notes with the value of several parts, wires that follow what is moved (a red ring where a drag would join two nets), buses, labels, power symbols, no-connect marks, lines solid, dashed, dash-dot or double, free texts (framed, with a leader to a point), renumbering, lock, copy and paste also between windows; wire pads placed for off-board parts.
- Panels: Library, Properties, Nets, ERC (also by pin types: joined outputs, unpowered supply pins; wires entering a bus with no label), DRC, BOM (footprints changed for many parts at once; saved as TXT, CSV or PDF), Versions, Differences.
- Board: outline (corners moved, rounded, deleted; cut-outs), copper areas, keep-out areas, milled slots, gate and input swapping, parts on either side, holes and texts (copied too), tracks (dragged, also past obstacles with the ends led round them, bends added, spread, stubs deleted), vias, wire links (also by hand), ratsnest, measuring, lock; wire pads and connector contacts labelled with where their wire goes.
- Canvas: zoom to a frame with Ctrl and the right button; full screen (F11).
- Update board from schematic (F8).
- Autoplacer: moves the parts beside the board, or those chosen, onto it, following the schematic's layout if asked.
- Autorouter, also for one-sided boards with wire links (offered on two-sided ones too); can keep to the bottom side; narrows a track where it does not pass and shows those places.
- 3D view of the board, turned freely with the mouse, either side; resistors carry their colour bands, shown large under the cursor; a part can have a body colour of its own.
- Printing: one window with a page preview for schematic sheets, board layers 1:1 for toner transfer, the board in 3D and the BOM, to printer or PDF.
- Gerber and Excellon export with a zip for the factory.
- Updates itself from the newest GitHub release (AppImage).
- Reference of part markings: resistor and inductor colour bands, SMD resistor, capacitor and inductor codes; SMD packages, and SMD transistors and diodes by their marking code.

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
