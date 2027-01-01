# Graphics details

This document is for programmers. Users read [Host graphics](graphics.md).

## Parts

| Part in `core` | Contents |
| --- | --- |
| `Screen::picture()` | The pixels behind one cell. Each type of screen can have its own |
| `SymbolSets` | The symbols that a 3270 host loads |
| `Graphics3270` | The vector graphics of a 3270 screen |
| `Stencil`, `RasterTile`, `Raster` | A shape, a pattern, and the picture with its 8 colors |
| `StrokeFont` | Our own characters for graphics text. They are lines, thus each size and angle is possible |
| `ScreenVt` | The graphics of a VT terminal. The VT code of D-Modem does sixel and ReGIS |

`DisplayCell::picture` is a number. It is 0 if the cell has no picture, and it
changes with the picture. Thus the view paints only the cells that changed. A
pixel of `CellPicture` has a color, the color of the character (`kInk`) or the
color of the background (`kPaper`). The window, the printer output and the web
page use the same function.

The terminal tells the host that it has the functions of a 3179 G: cells of
9 x 16 pixels, and the query replies X'A8', X'B0', X'B1', X'B2', X'B4' and X'B6'.
The key `HostGraphics=N` in the section `OpenPCOMM` of a profile stops this.
The cells then have 9 x 12 pixels in the reply.

## 3270 symbols

The data comes with Load Programmed Symbols. The manual is GA23-0059.

| Stores | Use |
| --- | --- |
| 2 to 4 | Characters with one color |
| 5 to 7 | Characters with three planes: blue, red and green |
| 8 to 11 | Graphics text, markers and patterns |

The terminal can use the types 1, 2 (compressed), 3 and 5. It cannot use the
compressed types 4 and 6 and the vector symbols of type 8. The query reply tells
this to the host.

A character with the color X'F7' shows the colors of its planes. A different
color is for all pixels.

## 3270 vector graphics

The manual is GA18-2261, the description of the 3179 G. Point 0,0 is the center
of the screen, and y goes up.

| Structured field | Function |
| --- | --- |
| Object Picture X'0F10' | Segments with drawing orders |
| Object Data X'0F0F' | The same |
| Object Control X'0F11' | Procedures: erase, set the default values, and show the graphics cursor |

| Orders | Shapes |
| --- | --- |
| X'81', X'C1', X'A1', X'E1' | Lines |
| X'85', X'C5', X'87', X'C7' | Fillets and full arcs |
| X'68' to X'60' | Areas with 16 patterns or a pattern of the host |
| X'83', X'C3' | Text, with a size, an angle and a shear |
| X'82', X'C2' | 10 markers or a marker of the host |
| X'91' to X'93', X'D1' | Images |

These commands remove the graphics: the instruction Erase, Erase/Reset, the
Clear key, and Erase/Write with the reset bit. The attribute X'46' of a
character with the value X'FF' hides the graphics behind it.

### The graphics cursor

The cursor shows as a white cross. The host moves it. The public manuals do not
describe the data that a terminal sends with the position. Thus the terminal
does not send the query reply for ports (X'B3'), and a program does not ask for
the position.

## VT graphics

A cell has 10 x 20 pixels, thus 24 rows and 80 columns have the 800 x 480 pixels
of a VT340. Sixel pictures move with the text, also in the old rows. Only a full
pixel shows: the program does not mix colors.

## Print

`PrintScreen` makes one picture for cells side by side. The background becomes
white, and a white pixel becomes black. Without `Print colors`, each pixel is
black. An output with a printer definition file has no pictures.

## Tests

- `core/tests/graphics3270_test.cpp` has the bytes of the examples in the
  manuals, and a test with random orders.
- `core/tests/graphics_vt_test.cpp` has the tests for sixel and ReGIS.
- `core/tests/data/pictures` has approved pictures. If a picture is different, the
  test writes the new one to the current directory. Change it to a PNG file, and
  look at it before you approve it:

      tools/show-picture.py shapes.txt shapes.png

- `gfxtest` of [go-ibmterm](https://github.com/D-Modem/go-ibmterm) is a host with
  test pictures. We used its tests 2, 4 and 5 with the program in Wine 9.0.

## Measurements

`core/bench` on a Linux computer:

| Work | Time |
| --- | --- |
| 1000 long lines | 4.2 ms |
| 100 large areas with patterns | 24 ms |
| The pictures of all cells, 24 x 80 | 0.7 ms |
