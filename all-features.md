# PocketPCB: full list of features

What the program can do now. As of 2026-12-17, after v0.33.703 (with changes not yet released).

## Contents

1. [Project](#1-project)
2. [Window and canvas](#2-window-and-canvas)
3. [Library](#3-library)
4. [Library editors](#4-library-editors)
5. [Schematic](#5-schematic)
6. [Between schematic and board](#6-between-schematic-and-board)
7. [Board](#7-board)
8. [3D view](#8-3d-view)
9. [Output: printing and manufacturing](#9-output-printing-and-manufacturing)
10. [Reference of markings](#10-reference-of-markings)
11. [Program](#11-program)

## 1. Project

### Files
- A project is a folder with the project, schematic and board files in JSON and its own copy of the parts used: it opens the same even if the library has changed
- New, open, save, save as (into a new empty folder)
- Recent projects: the last seven, clearing the list; the last one opens with one button
- Every page opens at the zoom and place where it was left
- The Save button is red while something is unsaved; a question before changes are lost

### Protection from losses
- The last three versions of every file in the `backup` folder
- Optionally (turned on in the settings) a history of the last 100 steps in the project's `history` folder: the schematic and the board before and after each step
- Autosave every three minutes and recovery after a crash
- Undo and Redo: they go to the sheet of the step and select what changed

### Versions
- Save a version with a description: a numbered zip in `versions` with the date and revision
- Versions panel, newest on top
- Restore a version in one step (can be undone)
- Open a copy of a version in a separate read-only window; pieces of the schematic can be copied from it into the project
- PDF and BOM files made from a copy of a version get its number in their names
- Compare a version with the current project, or two versions with each other:
  - parts: added, removed, renumbered, another value or footprint
  - connections: a pin moved to another net; nets added, removed, renamed
  - board: parts moved, rotated, flipped; tracks, vias, wire links, mounting holes, areas, slots, outline
- When comparing with the current project, a click on a difference shows it on the sheet or board

### Project properties
- Title block: title, author, organisation, contacts, note, revision (a "next" button), date (empty means the day of saving, a "now" button sets today's)
- Designators international or by GOST; when the style changes the parts are renamed and keep their numbers
- Copper on both sides, only on top or only at the bottom
- Net classes: track width, clearance, via; a default class and a power class
- Sets of rules: factory or toner transfer, every value can be changed
- Rules: track widths, clearance, distance from the edge, annular ring, vias, wire links, solder mask, set of drills
- Level of the adjustable DRC checks (clearance, annular ring, width, distance from the edge): error, warning or off

## 2. Window and canvas

### Window
- Schematic sheets and the board in tabs, 3D in a tab of its own
- A tool strip for the current page, the menu by a button or F10
- Panels: Library, Properties, Nets, ERC, DRC, BOM, Versions, Differences
- A context menu of what is under the cursor
- Full screen (F11)
- A light look on any system; errors in red, warnings in orange

### Zoom and navigation
- Wheel to zoom, right or middle button to pan, Ctrl with the right button to zoom to a frame
- Whole page, only what is drawn, real size 1:1
- The drawing stays in place when a panel opens or closes
- Optionally the cursor is put in the centre when zooming

### Grid and cursor
- Grid steps 0.635 / 1.27 / 2.54 / 5.08 / 10.16 mm
- Grid of lines or dots; brighter while the button is held
- Cursor: arrow, small cross, cross over the whole window

## 3. Library

### Contents
- Built in: 172 parts, 175 symbols, 183 footprints; symbols by ESKD
- Passive: resistors, potentiometers, thermistors, a photoresistor, capacitors, inductors, transformers, a crystal
- Semiconductors: diodes, dual diodes, a bridge, an LED, bipolar and field-effect transistors, IGBT, thyristors, a triac, dynistors, optocouplers
- Chips: K155 and K561 logic, op amps, power amplifiers, voltage regulators, 555, TL431, ULN2003/2803, ATtiny, ATmega, PIC12F, Arduino Nano; blank packages DIP-8…40 and SO-8…16; op amps, 555, logic, ULN2003 and PIC12F come in DIP or SO
- Connectors: pin headers 1×1…1×10 and 2×3…2×20, IDC sockets, Dupont housings, terminal blocks, 3.5 and 6.3 mm audio jacks, a DC-005 power jack
- Other: relays, buttons, toggle switches, rotary switches, reed switches, fuses and protection, sensors, indicators, lamps, sound, a motor, batteries, an antenna
- Single contacts: a connector pin (->) and socket (-<); a test point, a jumper
- Valves: 6N2P, ECC83, EL84 / 6P14P, 6L6 / 6P3S
- SMD packages of the same parts, with pads for soldering by hand: resistors and ceramic capacitors 0603, 0805, 1206, resistors 2512; tantalum A, B, C; electrolytic Ø5, Ø6.3, Ø8; diodes SMA, SMB, SOD-123, MiniMELF; LEDs 0805, 1206, 3528, 5050; transistors and voltage regulators SOT-23, SOT-89, SOT-223, DPAK; chips SO-8, SO-14, SO-16; chokes 0805, CD54
- Through-hole packages: electrolytic capacitors standing and lying, DIP, TO-92, TO-220 standing and lying, KT-13, Pentawatt, Multiwatt, valve sockets and others

### Library panel
- Groups, search, a drawing of the symbol and footprint
- A part can also be placed by dragging its drawing; a double click on a part on the sheet finds it in the library
- Built-in, own and imported parts and those of the project are kept apart
- Names of parts in English, Ukrainian and Russian

### Own library
- JSON files in a folder of your own, the format is described
- Your own part replaces the built-in one of the same name
- Export to a zip with the date
- Import of someone's zip as a separate read-only library; names that coincide are changed; an import can be removed
- Update of the project's parts from the library, by choice
- If the copy in the project differs from the library, the program asks which one to take when placing it

## 4. Library editors

### Common
- A separate window with tabs, each with its own Undo
- Create, open (with search and a drawing), copy, save as, rename, delete from your own library
- When something is renamed, the parts of your own library take the new name
- Open the symbol, footprint or part straight from what is selected on the schematic or board
- The last ten opened
- A menu on the right button
- Copy, cut, paste, duplicate, between tabs too
- Measuring tool, moving the origin
- Drawing: line, rectangle, oval, circle, arc, polygon, text

### Footprint
- Pads one by one with automatic numbers; rows in one and two columns, DIP
- Properties of several pads at once: number, shape, size, hole (round or oval), copper side, place
- Places of the designator and value
- Pads too close to each other are circled in red, the clearance is shown in the status bar
- A 3D body made of pieces: box, cylinder standing and lying, cone, dome; size, height, colour
- Pieces of the body are dragged on the drawing, the whole body is raised at once; a table of 160 colours
- Ready-made bodies: TO-92, TO-220, DIP, resistor, electrolytic capacitor, LED
- A 3D picture of the body on a piece of board; a click opens it large in a window, to turn and zoom

### Symbol
- Pins on the 2.54 mm grid: number, name, side, length
- Pin types for ERC: passive, input, output, bidirectional, open collector, power input and output, not connected
- Interchangeable pins
- Power symbols with the name of a net
- The name of a power symbol in each language
- Ready-made ESKD pieces: resistor, capacitors, diodes, LED, photodiode, potentiometer, transistors, coils; a junction dot
- Chip builder: number of pins on each side, width, function

### Part
- A symbol and a list of footprints, the first is the default
- Parts of several units, power as a separate unit
- International and GOST prefixes, value, group, power, connector flag, mating part, "needs no value"
- A check that the pins of the symbol and the pads match

## 5. Schematic

### Sheets
- Several sheets: add, rename, reorder, delete
- A4 and A3, portrait and landscape
- A choice of sheet background colour, also from the menu of the sheet's tab

### Placing parts
- Dragging from the library or a series of clicks
- Rotation and mirroring horizontally and vertically, also while placing
- Parts of several units: all units under one designator, missing ones can be brought back
- An empty value is seen as a grey VALUE label; parts that need none do not have it
- Power symbols, quick repeat of the last one
- Locking

### Selecting and editing
- Click, Ctrl with a click, frame, everything
- A double click selects a whole wire or bus, Shift with a click everything joined to it
- What is selected on the sheet selects its problem in the ERC panel
- Copy, cut, paste, duplicate: between sheets, projects and windows of the program
- Swapping gates and inputs
- A class at once for selected wires of several nets

### Wires
- Drawing by clicks, switching the direction of the corner, a slanted piece; a wire ends by itself on a pin or wire
- Junctions are put by themselves; a crossing can be joined or separated by hand
- Dragging a segment, an end, a junction, a whole wire
- Wires follow parts like rubber bands and go round bodies; a junction slides along its wire so that the branch stays straight; with Shift they come off
- Dragging never changes connections unnoticed: a place where two nets would meet is marked with a red ring

### Buses
- Drawing, branches, the name in several places
- Dragging a segment and an end, as with a wire
- A wire enters a bus at 45° and slides along it
- A bus being shortened stops at its last entry or branch

### Labels and marks
- Net labels with automatic numbers (D0, D1…)
- A label attached to nothing is white on red; labels move together with their wire or pin, and stay on the net when the wire is gone
- The name of a power net and the name of a bus are edited by a double click and dragged separately
- "Not connected" mark

### Lines and texts
- Lines with no electrical meaning: solid, dashed, dash-dotted, double; a choice of thickness
- Free texts of several lines: height, rotation, frame, a leader with an arrow that holds on to a pin or wire

### Designators and properties
- Editing in place by a double click; designators and values are dragged one at a time or together
- Shift with a click selects both texts of a part, Ctrl adds or removes one at a time
- A line with an arrow from texts moved away to their part
- A common note with the value of several parts instead of a text at each (D1-D5, D7: 1N4007); it updates itself
- Letter height of the selected texts and notes
- A properties panel for several parts at once: designator, value, footprint, unit, "off board", lock, comment, resistor power
- Renumbering by GOST 2.702
- Resistor power: a sign inside the symbol by GOST, or text

### Parts off the board
- An "off board" flag for jacks, speakers and switches on the panel
- Automatic placing of pads for wires on their pins
- The pads move, rotate and mirror together with the part; several wires can meet on one

### Nets
- Nets panel: class, pins, filter
- A temporary net name (TempN1) is shown in grey, with a hint on how to give a permanent one
- Highlighting of the whole net and its name under the cursor
- A class for part of a net: the selected wires are routed in another width; a pin set right on them goes along

### ERC
- A check after every change while the panel is open; problems are circled on the sheet, errors in red, warnings in orange
- Parts: empty value, designator missing or repeated, a unit not placed, a two-pin part shorted
- Pins: free pin, "not connected" mark out of place, a pin of an off-board part without a connector
- Wires: hanging end, overlap, wire along a pin, loop, label on nothing, bus entry without a label
- Nets: two names on one net, a name taken by another net, lost class, broken group
- By pin types: outputs joined, power on an output, power with no source, inputs with no signal, an unused pin connected
- A part with the same designator as a wire link on the board

### BOM
- Identical parts in one line, by groups
- Value and comment are edited in the table; a double click shows the parts
- The footprint is chosen from a list in the table, for several selected rows at once
- The power common to most resistors is given once under the list; pads for wires are not included
- Wire links with their wire length, mating parts of connectors
- Saving to TXT, CSV and PDF

## 6. Between schematic and board

- Update the board from the schematic (F8) with a list of changes; placed parts stay where they are
- Removed parts take their tracks with them up to the nearest pad or fork
- When a footprint is changed, tracks stay on the pads of the same numbers
- When nets are renamed or merged, their copper goes with them
- A net with no name gets a permanent one when the board is updated (NN1, NN2…)
- Show the selected parts on the board, or on the schematic
- Swapping gates and inputs on the schematic is seen on the board at once

## 7. Board

### Outline
- A rectangular board by its size, or any outline
- Cut-outs across the edge
- Dragging corners and sides, rounding by radius, deleting a corner
- Moving the whole outline, locking, coordinates while drawing
- Origin mark

### Placing by hand
- Dragging on the grid, rotation by 90°, moving to the other side, locking
- Mirroring the body of a part lying on the board to the other side of its pads, the pins staying in place
- The first pad goes on the grid
- What is locked is shown in yellow and flashes red on an attempt to move it
- A part on the wrong side of a single-sided board is noted in the status bar
- Another click in the same place selects the next thing lying there
- Tracks follow parts
- Delete takes a part off the board to the side, not out of the project
- Designators and values are dragged one at a time or together (Shift, Ctrl); hiding a value; a line from the text to the part
- The properties panel shows the parts selected on the board, read-only

### Automatic placement
- Places the parts lying off the board, or the selected ones
- Short connections, fewer crossings, connectors and pads for wires at the edge
- Designators, values and pad labels put off one another, the pads and the other parts
- Repeated circuits (channels) found by their connections and laid out alike, in a row or a column
- Neighbouring connectors in a group, plus and ground of the supply together; on an empty board left or right as on the sheet
- Parts in rows and columns, those of one footprint turned alike; closer together on a tight board
- A window with the result: length of connections before and after
- Six variants with trial routing, the best one is kept
- Respects clearances, holes and keep-out areas
- The same result on any computer; can be stopped; undone in one step

### Shortening connections
- Swapping gates and inputs, turning two-pin parts by 180°
- As a separate command and after automatic placement, with a report

### Moving texts apart
- Designators, values and pad labels taken off one another, the pads and other parts, close by their own part, of the chosen parts or of the whole board

### Routing by hand
- Tracks with 45° corners or at any angle, width by the net class
- A via (V) and a change of side without one (S) on the go
- A wire link in the middle of a track
- Dragging pieces and corners, stopping at foreign copper, holes, the edge of the board and keep-out areas; a piece pulled past an obstacle goes behind it if there is room, and its ends go round foreign copper
- Dragging a via, the tracks on both sides following it
- Adding a bend to a track where it was clicked
- Selecting a piece, a whole track, all the copper joined to it; changing width and side
- Spreading tracks to the middle of the free space
- Deleting stubs; deleting all tracks
- A track stretched by a part across foreign copper is removed, its connection becomes unrouted again
- Undo while routing takes back the last click

### Automatic routing
- All unrouted connections or only the nets of what is selected
- One and two sides, as few vias as possible, none on SMD pads
- "Prefer the bottom" for two-sided boards
- Lays its own tracks anew if they are in the way; leaves those made by hand alone
- Narrows a track in a tight place, except in the power class; such places can be shown on the board
- Spreads what it has laid to the middle of the free space
- A report: routed, not routed, vias, wire links, narrow places, time
- Showing the window of the last routing again
- Can be stopped keeping the best result; undone in one step

### Wire links
- Bare ones of 5.08–30.48 mm and insulated ones up to 150 mm
- On a single-sided board the autorouter places them itself, on a two-sided one it offers them
- Designators on the silkscreen, moving as a whole, replacing with a track

### Unrouted connections
- Lines of unrouted connections, thick or as arcs
- A count of what is unrouted in the status bar
- Highlighting the nets of the selected parts and the net under the cursor

### Copper areas
- Any shape, net and layer
- Locking of copper and keep-out areas and slots
- The fill updates itself and goes round foreign copper and holes
- Thermal reliefs at pads; vias and tracks are joined solidly
- Pieces not connected to their net are removed
- Taken into account in connections, DRC and automatic routing

### Keep-out areas and slots
- A keep-out area on one or both sides: no copper, tracks or parts
- Milled slots of any shape, treated as an edge of the board

### Holes
- Mounting holes from the set of drills or of any diameter
- Copper ring, plating, side, net
- Copying and locking

### Texts and labels
- Texts on the silkscreen of either side: height, rotation; the title, revision and date filled in
- Labels of pads for wires and of connector contacts: where the wire goes; optionally on the silkscreen

### View
- A button on the strip hides the silkscreen; its arrow hides tracks, wire links, pad labels
- The active side is brighter
- A measuring tool that snaps to pads, holes, tracks and corners

### DRC
- A check after every change while the panel is open; problems are circled on the board
- Copper: shorts, clearances, distance from the edge, annular ring
- Tracks: narrower than the class, narrower than the minimum
- Holes and slots: a drill not in the set, a slot too narrow, a slot off the board
- Areas: copper or a part in a keep-out area, overlapping copper areas
- Parts off the board, unrouted connections

## 8. 3D view

- The board with cut-outs, holes, tracks, pads, silkscreen, bodies, part leads and wire links, the leads soldered on the other side
- Free rotation with the mouse, both sides; ready views: corner, top, side; a quarter turn
- Real size 1:1
- The bare board with its silkscreen, parts and wire links hidden
- Colour bands of resistors by their value; enlarged under the cursor, with the value and tolerance
- A body colour of its own for a single part
- Updates as edits are made

## 9. Output: printing and manufacturing

### Printing
- One window with a preview: schematic sheets, board layers, 3D, BOM; to a printer or PDF
- Short clear file names in the `out` folder: amp-schm, amp-brd-top
- The schematic in black on white; sheets in PDF are 1:1

### Making at home
- Copper or silkscreen of a side 1:1 for toner transfer and photoresist
- Mirrored, negative, hole centre marks, alignment marks, several copies
- A 100 mm ruler to check the scale, a table of holes
- Holes with no pad are marked with a circle and a cross

### Ordering from a factory
- Gerber RS-274X with X2 attributes: copper, mask, silkscreen, outline
- Excellon: plated and non-plated holes separately; oval holes as slots
- One zip with the name, revision and date
- The revision is asked for before the export
- A warning about DRC errors, parts off the board and unrouted connections
- A version of the project is saved on export; the next revision can be started at once

## 10. Reference of markings

- Resistor: value, colour bands (4 and 5), SMD and EIA-96 codes, conversion either way
- Inductor: colour bands and SMD codes
- Capacitor: code and value, for tantalum also the voltage by its letter
- SMD packages: size, resistor power, pin pitch, how hard to solder, mark of the plus, cathode or pin 1
- SMD markings: a transistor, diode or voltage regulator by the code on it, and the code by the name

## 11. Program

### Platforms and updates
- Linux: AppImage; Windows: a zip, no installation
- The AppImage updates itself from GitHub releases; on Windows a check on request and a link to the release page

### Languages and help
- Interface and guide in English, Ukrainian and Russian
- The guide opens with F1 in the language of the interface
- A built-in drafting font, the same on every computer

### Settings
- Language, sheet background, screen size for an exact 1:1 (diagonal or a line measured with a ruler), projects folder
- Warnings can be turned off one by one and all brought back
