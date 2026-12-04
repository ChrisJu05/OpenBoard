# OpenBoard

An infinite canvas for notes, in the spirit of the **Obsidian Canvas**, as a small standalone desktop
application. It is built on the [FrameworkSDL](https://github.com/ChrisJu05/FrameworkSDL) project
(SDL3, SDL3_ttf and Dear ImGui) and renders at twice the window resolution, which is then scaled down
for antialiasing, like the framework template.

![OpenBoard](docs/screenshot.png)

- **Cards** with Markdown text: headings, **bold**, *italic*, ~~strike~~, ==highlight==, `code`,
  lists, task lists, quotes, code blocks, rules, `[[wikilinks]]` and `[links](...)`.
- **Connections** between cards, with arrows, colours and labels.
- **Groups** with a label that move their contents along.
- **Shapes**: rectangles, circles / ellipses and lines (with arrow heads), outlined or filled.
- **Plain text files**: every canvas is one `.canvas` file with all notes, their positions and their
  contents. The format is [JSON Canvas](https://jsoncanvas.org), so the files open in Obsidian too.
- **File list** on the left with the canvases of the current folder and its sub folders: create,
  rename, duplicate and delete canvases and folders, drag a file onto a canvas to add it as a card.
- **Tabs** at the top for the open canvases, which are restored at the next start.
- Saved automatically, undo / redo, copy and paste (also between canvases), snapping to the grid,
  zoom from 5 % to 400 %, and a dark theme close to Obsidian's.
- All file access goes through SDL3 (`SDL_EnumerateDirectory`, `SDL_IOFromFile`, `SDL_GetPathInfo`,
  `SDL_RenamePath`, ...), so the code has no platform specific file system calls.

OpenBoard is developed and tested on **Linux**. The code is platform independent and the build
instructions for **Windows** and **macOS** are below, but those platforms are not tested.

---

## Table of contents

- [Using OpenBoard](#using-openboard)
  - [Starting](#starting)
  - [Mouse](#mouse)
  - [Keyboard shortcuts](#keyboard-shortcuts)
- [File format](#file-format)
- [Building](#building)
  - [Linux](#linux)
  - [Windows](#windows)
  - [macOS](#macos)
  - [Build options](#build-options)
- [Project layout](#project-layout)
- [License](#license)

---

## Using OpenBoard

### Starting

```bash
OpenBoard                      # opens the folder used last time (or the working directory)
OpenBoard ~/Notes              # opens a folder
OpenBoard ~/Notes/Ideas.canvas # opens the folder of the file and the file in a tab
OpenBoard New.canvas           # creates the canvas if it does not exist
```

Another folder can be opened at any time with the folder button in the ribbon on the left (or
`Ctrl + O`). The sidebar lists the `.canvas` files of the folder; the eye button shows all other files
too, so that they can be dragged onto a canvas.

The settings (last folder, open tabs, sidebar width, snapping) are stored in `settings.json` in the
folder returned by `SDL_GetPrefPath("OpenBoard", "OpenBoard")`, for example
`~/.local/share/OpenBoard/OpenBoard/` on Linux.

### Mouse

| Action | How |
|---|---|
| Add a card | Double-click the empty canvas, or use the card tool |
| Edit a card | Double-click it (or select it and press `Enter`), `Esc` or a click outside ends editing |
| Connect two cards | Drag from one of the dots on the side of a card to another card; drop on the empty canvas to create a new connected card |
| Move / resize | Drag a card or shape / drag the handles at the corners and sides |
| Select several | Drag a rectangle on the empty canvas, or `Shift + click` |
| Draw a shape | Pick the rectangle, ellipse or line tool at the bottom and drag (`Shift` for squares, circles and 15° angles) |
| Pan | Scroll, drag with the middle mouse button, `Space + drag`, or the hand tool |
| Zoom | `Ctrl + scroll` (or plain scroll, see the settings under the `?` button) |
| Colour, fill, arrows, labels | The toolbar above the selection |
| More | Right-click a card, shape, connection or the empty canvas |

### Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `V` `H` `N` `G` `R` `O` `L` | Tools: select, pan, card, group, rectangle, ellipse, line |
| `Ctrl + N` / `Ctrl + W` | New canvas / close the tab |
| `Ctrl + Tab`, `Ctrl + Shift + Tab` | Next / previous tab (also `Ctrl + PageDown / PageUp`) |
| `Ctrl + S` | Save now (canvases are also saved automatically) |
| `Ctrl + O` | Open another folder |
| `Ctrl + B` | Show / hide the file list |
| `Ctrl + Z` / `Ctrl + Shift + Z` or `Ctrl + Y` | Undo / redo |
| `Ctrl + C` / `X` / `V` / `D` | Copy / cut / paste / duplicate |
| `Ctrl + A` | Select everything |
| `Delete`, `Backspace` | Delete the selection |
| Arrow keys | Move the selection (`Shift` for bigger steps) |
| `Ctrl + ]` / `Ctrl + [` | Bring forward / send backward |
| `Ctrl + =` / `Ctrl + -` / `Ctrl + 0` | Zoom in / out / 100 % |
| `Shift + 1` / `Shift + 2` | Zoom to fit everything / the selection |
| `Alt` while moving | Move without snapping to the grid |
| `Esc` | Stop editing, clear the selection |

Plain text from the clipboard is pasted as a new card.

---

## File format

A canvas is a UTF-8 text file in the [JSON Canvas](https://jsoncanvas.org) format, written with one
element per line (like Obsidian does), so it is easy to read, diff and keep in version control:

```json
{
	"nodes":[
		{"id":"8a1c0f2e4b7d9a35","type":"text","text":"# Hello\nSome **notes**","x":0,"y":0,"width":260,"height":120},
		{"id":"c3f1a2b4d5e6f708","type":"text","text":"Another card","x":360,"y":0,"width":260,"height":60,"color":"4"},
		{"id":"g1","type":"group","label":"Ideas","x":-40,"y":-60,"width":700,"height":240}
	],
	"edges":[
		{"id":"e1","fromNode":"8a1c0f2e4b7d9a35","fromSide":"right","toNode":"c3f1a2b4d5e6f708","toSide":"left","label":"see also"}
	],
	"shapes":[
		{"id":"s1","type":"rect","x":0,"y":300,"width":180,"height":120,"fill":true,"color":"3","strokeWidth":2,"z":3},
		{"id":"s2","type":"ellipse","x":220,"y":300,"width":120,"height":120,"color":"5","strokeWidth":3,"z":4},
		{"id":"s3","type":"line","x1":0,"y1":460,"x2":340,"y2":460,"endArrow":true,"strokeWidth":2,"z":5}
	]
}
```

- **`nodes`** and **`edges`** follow the JSON Canvas 1.0 specification: `text`, `file`, `link` and
  `group` nodes; `fromSide` / `toSide`, `fromEnd` / `toEnd` (`"none"` or `"arrow"`), `color` and
  `label` on edges. Colours are the presets `"1"` to `"6"` (red, orange, yellow, green, cyan, purple) or
  a hex colour like `"#4a9eff"`.
- **`shapes`** is an extension of OpenBoard for the basic shapes. Obsidian ignores it, so a canvas with
  shapes still opens there (without the shapes).

  | Key | Shapes | Meaning |
  |---|---|---|
  | `type` | all | `"rect"`, `"ellipse"` or `"line"` |
  | `x`, `y`, `width`, `height` | rect, ellipse | Bounding box |
  | `x1`, `y1`, `x2`, `y2` | line | End points |
  | `startArrow`, `endArrow` | line | Arrow heads (`true` / `false`) |
  | `color` | all | Preset `"1"`–`"6"` or hex colour |
  | `fill` | rect, ellipse | Filled with a transparent colour instead of only outlined |
  | `strokeWidth` | all | Line width in canvas units |
  | `z` | all | Position in the drawing order among all nodes and shapes (0 = at the back) |

- Keys and node types that OpenBoard does not know are kept and written back unchanged, so files
  made by Obsidian or other tools are not damaged by editing them in OpenBoard.
- Files are saved through a temporary file that is then renamed, so a crash cannot leave a half
  written canvas. When a canvas is changed by another program, OpenBoard reloads it.

---

## Building

You need a C17 / C++17 compiler, CMake 3.20 or newer, and SDL3 and SDL3_ttf (3.2 or newer). Dear ImGui
is included in `libuarys/ImGUI`. The fonts are in `assets/font_kit` and are copied next to the
executable after every build.

### Linux

Like FrameworkSDL, OpenBoard builds SDL3 and SDL3_ttf from source with the framework's build script
(Debian / Ubuntu, needs `sudo` for the packages):

```bash
cd libuarys/SDL3
bash SDL3_Libs_Buildscript.sh
cd ../..
```

The script makes `libuarys/SDL3/SDL3_Libuarys/` with the SDL trees (it also builds SDL3_image, which
OpenBoard does not need). Then build OpenBoard:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build -j
```

```bash
./build/OpenBoard
```

When `libuarys/SDL3/SDL3_Libuarys` does not exist, CMake looks for an installed SDL3 instead (for
example from your distribution, if it ships SDL3 3.2+ and SDL3_ttf). To download and build SDL3 and
SDL3_ttf together with OpenBoard, without the script, use the `OPENBOARD_FETCH_SDL` option:

```bash
cmake -S . -B build -DOPENBOARD_FETCH_SDL=ON
```

To install OpenBoard and its fonts into a folder:

```bash
cmake --install build --prefix ~/Apps/OpenBoard
```

### Windows

*Not tested.* With Visual Studio 2022 (workload "Desktop development with C++", which includes CMake)
and Git, the simplest way is to let CMake download and build SDL3 and SDL3_ttf. Run in a
"Developer PowerShell for VS 2022":

```powershell
cmake -S . -B build -DOPENBOARD_FETCH_SDL=ON
```

```powershell
cmake --build build --config Release
```

```powershell
.\build\Release\OpenBoard.exe
```

`SDL3.dll`, `SDL3_ttf.dll` and the `assets` folder are copied next to `OpenBoard.exe` by the build.

Alternatively, download the development packages `SDL3-devel-3.x.x-VC.zip` and
`SDL3_ttf-devel-3.x.x-VC.zip` from the [SDL](https://github.com/libsdl-org/SDL/releases) and
[SDL_ttf](https://github.com/libsdl-org/SDL_ttf/releases) release pages, extract them and point CMake at
them:

```powershell
cmake -S . -B build -DCMAKE_PREFIX_PATH="C:/libs/SDL3-3.2.x;C:/libs/SDL3_ttf-3.2.x"
```

**MinGW-w64 / MSYS2**: install the packages and build with Ninja from the "UCRT64" shell:

```bash
pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-sdl3 mingw-w64-ucrt-x86_64-sdl3-ttf
```

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build
```

### macOS

*Not tested.* Install the Xcode command line tools (`xcode-select --install`) and CMake (for example
with [Homebrew](https://brew.sh): `brew install cmake`). Then either use the SDL3 packages of Homebrew:

```bash
brew install sdl3 sdl3_ttf
```

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix)"
```

```bash
cmake --build build -j
```

or let CMake download and build SDL3 and SDL3_ttf:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DOPENBOARD_FETCH_SDL=ON
```

```bash
cmake --build build -j
```

Start it with `./build/OpenBoard`. To work in Xcode, generate a project with `-G Xcode` and open
`build/OpenBoard.xcodeproj`. The build makes a plain executable with the `assets` folder next to it
(not an `.app` bundle); OpenBoard also finds the fonts in `../Resources/assets` if you put it into a
bundle yourself.

### Build options

| Option | Default | Meaning |
|---|---|---|
| `OPENBOARD_FETCH_SDL` | `OFF` | Download SDL3 3.4 and SDL3_ttf 3.2 with FetchContent and build them with OpenBoard (FreeType and HarfBuzz included) |
| `SDL3_LIBS_ROOT` | `libuarys/SDL3/SDL3_Libuarys` | Folder with the SDL trees made by the build script |
| `ENABLE_LOGGING` | `ON` | Log messages through `SDL_Log` |

SDL3 is searched in this order: `OPENBOARD_FETCH_SDL`, then `SDL3_LIBS_ROOT`, then the normal CMake
search (`CMAKE_PREFIX_PATH`, `SDL3_DIR`, `SDL3_ttf_DIR`, system packages).

---

## Project layout

```
OpenBoard/
├── CMakeLists.txt
├── assets/font_kit/          Noto Sans and JetBrains Mono (with their licenses)
├── examples/Welcome.canvas   A canvas to try things out
├── include/                  FrameworkSDL headers (VertexDraw, window) and app settings
├── libuarys/
│   ├── ImGUI/imgui/          Dear ImGui with the SDL3 backends
│   └── SDL3/                 The FrameworkSDL build script for SDL3 and SDL3_ttf
└── src/
    ├── main.cpp
    ├── framework/            FrameworkSDL modules: VertexDraw.c, window.cpp
    └── app/
        ├── app.*             Window, sidebar, tabs, settings, saving
        ├── canvas_view.hpp   The canvas widget
        ├── canvas_input.cpp  Mouse, keyboard, toolbars and menus of the canvas
        ├── canvas_render.cpp Drawing the canvas (VertexDraw batches and text)
        ├── document.*        An open canvas: camera, selection, undo / redo, caches
        ├── model.*           Nodes, edges and shapes, reading and writing JSON Canvas
        ├── json.*            Small JSON parser and writer
        ├── textlayout.*      Markdown subset, line wrapping and text drawing
        ├── fonts.*           Font loading and caching (SDL3_ttf)
        ├── fs.*              File access with SDL3 only
        ├── icons.*           Line icons drawn with ImGui
        └── theme.*           Colours and the ImGui style
```

The cards and shapes are drawn with the framework's VertexDraw system into the 2x upscaled render
target of the framework's window module, so edges, circles and rounded corners are antialiased. The
text of the cards is laid out once in canvas units and drawn with fonts at the pixel size of the
current zoom, so it stays sharp at every zoom level.

---

## License

OpenBoard is licensed under the GNU General Public License v3.0, see [LICENSE](LICENSE). It includes:

- Parts of [FrameworkSDL](https://github.com/ChrisJu05/FrameworkSDL) (VertexDraw, window module,
  build script), by the same author.
- [Dear ImGui](https://github.com/ocornut/imgui), MIT license, see
  `libuarys/ImGUI/imgui/LICENSE.txt`.
- The fonts [Noto Sans](https://notofonts.github.io) and
  [JetBrains Mono](https://www.jetbrains.com/lp/mono/), SIL Open Font License 1.1, see
  `assets/font_kit/OFL-*.txt`.
- [SDL3](https://libsdl.org) and [SDL3_ttf](https://github.com/libsdl-org/SDL_ttf) (zlib license) are
  linked, not included.

OpenBoard is not affiliated with Obsidian. "JSON Canvas" is an open file format.
