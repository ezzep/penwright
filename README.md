# Penwright

A KDE word processor with the fast, classic layout of 1990s word processors such as
Lotus Word Pro, rebuilt from scratch for today's Linux desktop.

Penwright draws its own Qt 6 / KDE interface and uses the LibreOffice engine (through
[LibreOfficeKit](https://docs.libreoffice.org/libreofficekit.html)) for page layout and
file formats. It opens and saves OpenDocument (`.odt`) and Word (`.docx`) files, exports
PDF, and can open old Lotus Word Pro (`.lwp`) files to save them in a modern format.

"Penwright" is a working name.

## Status

Milestone 3, the writing tools, is in place:

- **Spelling** as you type with the 2026 SCOWL American English dictionary (version
  2026.02.25, large size), bundled with Penwright so it is the same on every machine.
- **Biblical word list**: about 4,300 names, places and King James words (Zaphnathpaaneah,
  Mahershalalhashbaz, begat, shew) plus common theology terms (soteriology, Septuagint,
  Johannine), so they aren't flagged. Built from the public-domain King James Version;
  British spellings with an American form (honour, plough) are left out on purpose.
- **Grammar** with LanguageTool, checked on this computer. Penwright starts the installed
  LanguageTool server itself (Arch: the `languagetool` package) and stops it on exit. Set
  another server under Tools > Writing Tools Settings.
- **Right-click** a marked word for suggestions, Ignore, Ignore All and Add to Dictionary,
  or any word for Synonyms.
- **Thesaurus** tab in the InfoBox (Shift+F7) for the word at the cursor; double-click a
  synonym to swap it in.

Milestone 2, the Word Pro-style layout:

- **InfoBox**: one dockable panel with Text, Paragraph, Page and Thesaurus tabs, plus a Table
  tab that appears (and comes forward) while the cursor is in a table. Changes apply at once.
- **Clickable status bar**: paragraph style, font, size and page buttons, each opening a
  searchable list. Recently used fonts stay at the top. A zoom slider sits on the right.
- **SmartIcons**: a toolbar for formatting and inserting, whose table tools show up only
  inside a table.
- **Divider tabs**: one tab per top-level heading across the top of the page; click to jump.
  An Outline panel (View menu) lists every heading.
- **Focus mode** (Ctrl+Shift+F): full screen with only the page; Esc leaves it.
- Insert menu (table, image, page break) and Table menu.
- Files left locked by a crash or open in LibreOffice are detected, with a choice to edit
  anyway or open read-only.

From milestone 1: open `.odt`, `.docx`, `.doc`, `.rtf`, `.txt` and `.lwp`; save `.odt`,
`.docx`, `.rtf` and `.txt`; export PDF; copy and paste with other apps; configurable toolbars
and shortcuts in the KDE build.

Next: polish (dark mode, release packaging). After that: batch `.lwp` conversion and a
Logos library side panel.

## Install on CachyOS or Arch Linux

```sh
git clone <this repository>
cd penwright/packaging/arch
makepkg -si
```

This pulls in Qt 6, the KDE Frameworks it needs, `libreoffice-fresh`, the `mythes-en`
thesaurus and `languagetool`, builds
Penwright, runs its tests, and installs it. Start it from the app menu or with `penwright`.

## Build for development

```sh
cmake -B build -S .
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
./build/penwright some-file.odt
```

Without KDE Frameworks 6 installed, CMake builds a plain Qt 6 interface with the same menus.
Set `PENWRIGHT_LO_PATH` if LibreOffice's `program` folder is somewhere other than
`/usr/lib/libreoffice/program`.

Penwright keeps its own LibreOffice profile in `~/.local/share/penwright/lo-profile`, so it
runs fine while LibreOffice itself is open.

## Layout of the code

| Path | What it does |
| --- | --- |
| `src/lokengine.*` | Starts the single LibreOffice engine for the process |
| `src/lokdocument.*` | One open document: rendering, input, commands, saving, engine callbacks |
| `src/lokkeys.*` | Qt key and mouse codes to LibreOffice codes |
| `src/documentview.*` | The page view: tiled rendering, cursor, selection, zoom, input |
| `src/lokcommands.*` | Formatting, page setup, heading navigation and context menu commands |
| `src/writingtools.*` | Dictionaries, word lists and grammar settings written into the engine's profile |
| `src/thesaurus.*`, `src/thesauruspanel.*` | Thesaurus lookups and the InfoBox tab |
| `src/languagetoolserver.*` | Finds or starts the local LanguageTool server |
| `src/infobox.*` | The InfoBox panel |
| `src/pickerbutton.*` | Searchable status bar pickers |
| `src/documentoutline.*` | Divider tabs and the Outline panel |
| `src/mainwindow.*` | Window, actions, status bar, focus mode, open and save |
| `src/penwrightui.rc` | Menus and toolbar, shared by the KDE and plain Qt builds |
| `tests/engine_smoke.cpp` | Opens, types, formats, renders, saves and reopens documents |
| `tests/engine_gui_smoke.cpp` | The same engine inside a Qt GUI application |
| `tests/writing_tools.cpp` | Spelling, word lists, grammar (with a stand-in server) and thesaurus |
| `data/hunspell/` | SCOWL en_US-large dictionary (see its README for the license) |
| `data/wordlists/biblical-en.txt` | The biblical word list |
| `packaging/arch/PKGBUILD` | Package for CachyOS and Arch |

## Clean-room rule

Penwright shares ideas and workflow with Lotus Word Pro but none of its code, icons, or
other resources. Nothing here comes from decompiling or disassembling Lotus software.
`.lwp` files are read by LibreOffice's independent, open-source Word Pro import filter.
Lotus and Word Pro are trademarks of their owners and are used here only to describe
compatibility.

## License

GPL-3.0-or-later. See `LICENSE`.
