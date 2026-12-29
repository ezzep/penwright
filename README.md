# Penwright

A KDE word processor with the fast, classic layout of 1990s word processors such as
Lotus Word Pro, rebuilt from scratch for today's Linux desktop.

Penwright draws its own Qt 6 / KDE interface and uses the LibreOffice engine (through
[LibreOfficeKit](https://docs.libreoffice.org/libreofficekit.html)) for page layout and
file formats. It opens and saves OpenDocument (`.odt`) and Word (`.docx`) files, exports
PDF, and can open old Lotus Word Pro (`.lwp`) files to save them in a modern format.

"Penwright" is a working name.

## Status

Pinned books in the Logos panel (0.12.0):

- Right-click a book in the **Logos Library** panel and choose **Pin to Top** to keep it at the top
  of the list whatever passage you are writing about. It is meant for books the panel can't match by
  itself, such as a sermon archive or a journal: find it once with the search box and pin it.
  Double-click a pinned book to ask Logos for the current passage in it; whether it lands there or
  at the start depends on whether that book is indexed by Bible reference. Pins are remembered, and
  **Unpin** is in the same menu.

Comments and tracked changes (0.11.0):

- **Review > Comment** (Ctrl+Alt+C, also on the toolbar and in the right-click menu) puts a note
  beside the page about the selected text. Press Ctrl+Enter or click back in the document to save
  it, Esc to drop it. Click a card to reply, resolve, edit or delete.
- **Review > Track Changes** (Ctrl+Shift+E) marks everything added, deleted or formatted from then
  on, in a color for each writer, and the status bar says **Tracking changes**. Each change has a
  card with accept and reject buttons; **Next Change**, **Accept All** and the rest are in the menu.
  **Show Changes in Text** hides the marks to read the text as it would be with all of them accepted.
- The strip of cards appears only when a document has comments or changes, and makes the page a
  little smaller if there isn't room for both. **View > Show Comments and Changes** hides it.
- Both are saved in .odt and .docx files, and Undo works on all of it. Comments never count as
  tracked changes. Comments don't print; the marks of tracked changes do unless they're hidden.
- **Review > Your Name** sets the name on them (your account's name to begin with). It is saved in
  the documents you write them in.
- LibreOffice picks the writers' colors, and some of them are hard to read on the Dark theme's page.
  It also shortens long passages on the change cards.

Menu names stay readable on a dark KDE desktop (0.10.1): the yellow, blue and dark themes now set the
menu bar's text color instead of taking the desktop's.

Claude panel (0.10.0, Linux):

- **View > Show Claude** (Ctrl+Shift+K) opens claude.ai in a panel beside the document, signed in
  with your normal Claude account, so you can talk a topic through without leaving the page. Sign in
  once and it stays signed in. It docks on the left, right, top or bottom, or floats.
- **Send Selection** (in the panel, under Tools, or Ctrl+Shift+J) puts the text you have selected
  into the chat box. Nothing is sent until you press Enter, and Penwright never gives Claude the
  rest of the document.
- Links in the chat open in your usual browser. While the chat has the focus, keys such as Ctrl+B
  and Ctrl+Z belong to it and don't touch the document.
- Google doesn't always allow its sign-in inside other programs. If it refuses, choose **Continue
  with email** on Claude's sign-in page with the same address.
- It needs Qt WebEngine, which the Windows build's compiler doesn't have, so Windows goes without
  the panel for now. `-DWITH_CLAUDE_PANEL=OFF` leaves it out on Linux too.

Toolbar styles (0.9.1):

- **View > Toolbar Style** switches between **Classic SmartIcons** (the default) and a **Ribbon**.
  Classic is one short row of small, unlabeled icons like Word Pro's SmartIcons; on KDE it no
  longer puts text beside the main toolbar's icons. The Ribbon has Home, Insert, Page, Review and
  View tabs (with Footnote and Endnote on the Insert tab) of labeled button groups, plus a Table tab while the cursor is in a table. The menus
  stay in both styles, and the choice is remembered.

Footnotes and endnotes (0.9.0):

- **Insert > Footnote** (Ctrl+Alt+F) puts a numbered note mark at the cursor and takes you to
  the note at the bottom of the page; **Insert > Endnote** (Ctrl+Alt+D) does the same with a
  note on pages of their own at the end of the document. Type the note, then **Page > Back to
  Text** returns to just after the mark. Numbers update by themselves as notes come and go,
  and deleting the mark deletes its note.
- **Insert > Footnote or Endnote…** picks the kind and can give a note your own mark, such
  as * or †, instead of a number.
- **Go to Note / Back to Reference**, **Next Note** and **Previous Note** move between the
  marks in the text and the notes. Notes are saved in .odt and .docx files.

Headers, footers and page numbers (0.8.0):

- The new **Page** menu (and the **Header & Footer** box on the InfoBox's Page tab) turns a
  **Header** or **Footer** on for every page; the cursor goes straight into it so you can type.
  **Go to Header**, **Go to Footer** and **Back to Text** move between them and the page text.
  Turning one off asks first, since its text goes with it.
- **Page > Page Numbers…** puts numbers at the top or bottom of every page, left, centered or
  right, reading "7", "Page 7", "Page 7 of 12", "7 of 12" or "- 7 -", with a small preview.
  If the header or footer already has text, the number goes on a line of its own above it.
- **Title Page** (or "Don't number the first page" in the dialog) leaves page 1 without a
  header, footer or number.
- **Insert > Page Number** and **Page Count** put the live fields anywhere, e.g. to write your
  own "Page 3 of 9" in a header. Everything is saved in .odt and .docx files.

Smooth typing (0.7.1):

- As in recent Microsoft Word, the cursor glides to its new place instead of jumping, and the
  letters you type slide in behind it. Turn it off with **View > Smooth Typing** (it is on by
  default and remembered). It only runs while the cursor moves, for about a tenth of a second.

Find & Replace and Print (0.7.0):

- **Edit > Find & Replace** (Ctrl+F, or Ctrl+H to start in the replace box) opens a bar above
  the page, as in Word Pro: type what to find and press Enter for the next match (Shift+Enter
  or the up arrow for the previous one), then **Replace** or **Replace All**. Replace All says
  how many it changed, and Undo puts them all back in one step. **Options** has Match case,
  Whole words only and Regular expressions. F3 and Shift+F3 find again with the bar closed.
  Esc or **Done** closes the bar.
- **File > Print** (Ctrl+P) shows the printer dialog: printer, copies, two-sided, color, paper,
  all pages, a range or the current page. The printer gets the same PDF that Export as PDF
  writes, through CUPS, so fonts and layout come out exactly as on screen (and a dark theme
  still prints black on white). Without CUPS's `lp` command, pages are drawn through Qt.
- **File > Print Preview** shows every page as it will print, one or two at a time or all
  side by side, with a Print button.

Logos library panel (0.6.0):

- **View > Show Logos Library** (Ctrl+Shift+L) opens a panel of books from your Logos Bible
  Software library that fit what you are writing. Write "Matthew 5" or "Mt 5:3-12" and it lists
  your commentaries on Matthew first, then other books whose title or subjects name it. A menu
  picks among the Bible books the document refers to, and the search box finds books by title,
  author, subject or reference. Double-click a book to open it in Logos at that passage.
- The panel docks on the left, right, top or bottom (drag its title bar), or floats. At the top
  or bottom it lays out in a row.
- It reads Logos's `catalog.db` from the Wine prefix (found in `~/.wine`,
  `~/LogosBible10/data/wine64_bottle`, Bottles and the like, or chosen with Options > Choose
  Catalog File). Penwright copies the file and reads the copy, so Logos is never disturbed.
  Only titles, authors and subjects are readable: the book text is encrypted.
- Books open through `https://ref.ly/logosres/...` links. By default your browser opens the link
  and hands it to Logos; Options > How to Open Books takes a command instead, for example
  `env WINEPREFIX=$HOME/LogosBible10/data/wine64_bottle wine start {url}`.

Batch conversion of old Word Pro files (0.5.0):

- **File > Convert Word Pro Files…** converts a whole archive of `.lwp` documents in one go.
  Add folders (or drop them on the window) and Penwright finds every Word Pro file inside,
  in subfolders too. Choose OpenDocument (`.odt`, the default), Word (`.docx`), PDF or RTF,
  and put the results next to the originals or in one folder that copies the subfolder layout.
- Originals are never changed. Files already converted are skipped, so a big batch can be
  stopped and picked up later. Each result keeps its original's date, so a file manager still
  sorts them by when they were written.
- Damaged files, and files that only have a `.lwp` name, are reported instead of being turned
  into garbage. The conversion runs in a separate process, so a file that crashes or hangs
  LibreOffice is marked failed and the rest carry on, and open documents are never at risk.
- A results list shows what happened to every file (double-click one to open it), and
  **Save Report** writes it as a CSV spreadsheet.
- In Dolphin, right-click a folder or `.lwp` file > **Convert Word Pro Files…**.
- From a terminal, without opening a window:

  ```sh
  penwright --convert ~/Documents/WordPro                     # .odt next to each file
  penwright --convert --to docx -o ~/Converted ~/Documents/WordPro --report report.csv
  penwright --convert --dry-run ~/Documents/WordPro           # just list what it would do
  ```

  See `penwright --convert --help` for every option.

Milestone 4, polish and release:

- **Themes** under View > Theme. *Classic Yellow* is the default: a warm olive-and-silver
  workspace around a white page, pale yellow bars and yellow divider tabs, in the spirit of
  90s word processors (Penwright's own colors, no Lotus artwork). *Blue* is a cool slate-blue
  look; *Dark* darkens the window and the page (light text on a dark page, links stay
  readable); *System Colors* follows the desktop. Saving a document never changes its colors.
- **Keyboard shortcuts**: Settings > Configure Keyboard Shortcuts. The KDE build uses KDE's
  standard editor; the plain Qt build has its own, with search and conflict warnings.
- **Release packages**: Actions > release > Run workflow (or a `vX.Y.Z` tag) builds the Arch package and attaches it to a GitHub
  release.
- An app icon of its own.

Milestone 3, the writing tools:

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


## Install on CachyOS or Arch Linux

From a release: download the `penwright-*.pkg.tar.zst` file from the repository's Releases
page, then

```sh
sudo pacman -U penwright-*.pkg.tar.zst
```

Or build it from source:

```sh
git clone <this repository>
cd penwright/packaging/arch
makepkg -si
```

This pulls in Qt 6, the KDE Frameworks it needs, `libreoffice-fresh`, the `mythes-en`
thesaurus and `languagetool`, builds
Penwright, runs its tests, and installs it. Start it from the app menu or with `penwright`.

## Install on Windows

Download `Penwright-<version>-Setup.exe` from the release (or from the
`penwright-windows-installer` artifact of the **windows** workflow) and run it. LibreOffice
comes inside the installer, so nothing else is needed; it doesn't touch a LibreOffice you
may already have. Setup offers to open Lotus Word Pro (.lwp) files with Penwright.

On Windows the Logos panel finds a native Logos install by itself
(`%LOCALAPPDATA%\Logos\Data\<id>\LibraryCatalog\catalog.db`) and opens books in Logos.exe
directly. Grammar checking needs LanguageTool, which the installer doesn't carry: put a
LanguageTool folder named `languagetool` and a Java runtime named `jre` inside the `bin`
folder to turn it on. Printing goes through Windows' own print dialog.

The Windows build uses MSYS2 (UCRT64) and the plain Qt 6 interface; see
`packaging/windows/build.sh` and `.github/workflows/windows.yml`.

## Install on a Mac

The Mac version is one self-contained app: LibreOffice, Qt and the icons are all inside
`Penwright.app`, so nothing else needs installing. It runs on Apple silicon Macs (M1 and
later) with macOS 15 Sequoia or newer.

Download `Penwright-*-mac-apple-silicon.dmg` from a release that includes it (or from the
`penwright-mac-dmg` artifact of a run of the **macos** workflow), open it, and drag Penwright to Applications.
The app isn't signed with an Apple Developer account, so macOS blocks the first launch:
open System Settings > Privacy & Security and click **Open Anyway**. The disk image has a
"How to open Penwright.txt" with the details. Grammar checking needs LanguageTool from
Homebrew (`brew install languagetool`); spelling and the thesaurus work without it.

The app is built by `.github/workflows/macos.yml` with `packaging/macos/make-app.sh`.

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
| `src/theme.*` | The Classic Yellow, Blue, Dark and System Colors themes |
| `src/shortcutsdialog.*` | Shortcut editor for the plain Qt build |
| `src/profileconfig.*` | Reads and merges settings in the engine's profile (registrymodifications.xcu) |
| `src/batchconvert.*` | Finds old documents in folders and converts one file with the engine |
| `src/convertcli.*` | `penwright --convert`: command-line batch conversion |
| `src/convertrunner.*` | Runs a batch in a child process and recovers from crashes and hangs |
| `src/convertdialog.*` | File > Convert Word Pro Files |
| `src/logoscatalog.*` | Bible references, reading Logos's catalog.db, matching books, ref.ly links |
| `src/logospanel.*` | The Logos Library panel |
| `src/claudepanel.*` | The Claude panel: claude.ai in a dock, and Send Selection |
| `src/findreplacebar.*` | The Find & Replace bar |
| `src/documentprinter.*` | Print and Print Preview (PDF from the engine, CUPS, Poppler) |
| `src/notes.*`, `src/notedialog.*` | Footnotes and endnotes, and the Footnote or Endnote dialog |
| `src/review.*`, `src/reviewmargin.*` | Comments and tracked changes, and the cards beside the page |
| `src/mainwindow.*` | Window, actions, status bar, focus mode, open and save |
| `src/penwrightui.rc` | Menus and toolbar, shared by the KDE and plain Qt builds |
| `tests/engine_smoke.cpp` | Opens, types, formats, renders, saves and reopens documents |
| `tests/engine_gui_smoke.cpp` | The same engine inside a Qt GUI application |
| `tests/writing_tools.cpp` | Spelling, word lists, grammar (with a stand-in server) and thesaurus |
| `tests/themes.cpp` | Profile settings, the themes and dark pages |
| `tests/find_print.cpp` | Find & Replace in the real window, printing and the print options |
| `tests/notes.cpp` | Footnotes and endnotes in the real window, checked in PDF exports and saved files |
| `tests/review.cpp` | Comments and tracked changes in the real window and in saved files |
| `tests/logos_catalog.cpp` | References, catalog reading and matching (with a stand-in catalog), the panel |
| `data/hunspell/` | SCOWL en_US-large dictionary (see its README for the license) |
| `data/wordlists/biblical-en.txt` | The biblical word list |
| `data/icons/penwright.svg` | App icon |
| `packaging/arch/PKGBUILD` | Package for CachyOS and Arch |
| `.github/workflows/release.yml` | Builds and publishes a release when a `v*` tag is pushed |

## Clean-room rule

Penwright shares ideas and workflow with Lotus Word Pro but none of its code, icons, or
other resources. Nothing here comes from decompiling or disassembling Lotus software.
`.lwp` files are read by LibreOffice's independent, open-source Word Pro import filter.
Lotus and Word Pro are trademarks of their owners and are used here only to describe
compatibility.

## License

GPL-3.0-or-later. See `LICENSE`.
