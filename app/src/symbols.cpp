// SPDX-License-Identifier: AGPL-3.0-only
#include "symbols.h"

#include <algorithm>
#include <cstdint>

namespace openpcomm {

namespace {

/// The lines from the center of a cell, for a box drawing character.
enum LinePart : std::uint8_t { kNoLine = 0, kLeft = 1, kRight = 2, kUp = 4, kDown = 8 };

/// Return the lines of a box drawing character, or 0.
int line_parts(char32_t character) {
  switch (character) {
    case U'\u2500': return kLeft | kRight;
    case U'\u2502': return kUp | kDown;
    case U'\u250c': return kRight | kDown;
    case U'\u2510': return kLeft | kDown;
    case U'\u2514': return kRight | kUp;
    case U'\u2518': return kLeft | kUp;
    case U'\u251c': return kUp | kDown | kRight;
    case U'\u2524': return kUp | kDown | kLeft;
    case U'\u252c': return kLeft | kRight | kDown;
    case U'\u2534': return kLeft | kRight | kUp;
    case U'\u253c': return kLeft | kRight | kUp | kDown;
    default: return kNoLine;
  }
}

/// Paint the lines of a box drawing character.
void paint_lines(CDC& dc, const CRect& cell, int parts, COLORREF color) {
  const int width = std::max<int>(cell.Width() / 8, 1);
  const CPoint center(cell.left + (cell.Width() - width) / 2, cell.top + (cell.Height() - width) / 2);
  const int left = (parts & kLeft) != 0 ? cell.left : center.x;
  const int right = (parts & kRight) != 0 ? cell.right : center.x + width;
  const int top = (parts & kUp) != 0 ? cell.top : center.y;
  const int bottom = (parts & kDown) != 0 ? cell.bottom : center.y + width;
  dc.FillSolidRect(left, center.y, right - left, width, color);
  dc.FillSolidRect(center.x, top, width, bottom - top, color);
}

/// Return the largest square in the center of a cell.
CRect center_square(const CRect& cell) {
  const int side = std::max<int>(std::min<int>(cell.Width(), cell.Height()) - 2, 3);
  return {CPoint(cell.left + (cell.Width() - side) / 2, cell.top + (cell.Height() - side) / 2), CSize(side, side)};
}

/// Paint an arrow as a triangle.
void paint_arrow(CDC& dc, const CRect& box, char32_t character) {
  const CPoint center = box.CenterPoint();
  const int left = box.left, right = box.right - 1, top = box.top, bottom = box.bottom - 1;
  CPoint up[] = {{center.x, top}, {right, bottom}, {left, bottom}};
  CPoint down[] = {{center.x, bottom}, {right, top}, {left, top}};
  CPoint to_left[] = {{left, center.y}, {right, top}, {right, bottom}};
  CPoint to_right[] = {{right, center.y}, {left, top}, {left, bottom}};
  const CPoint* points = character == U'\u25b2' ? up : character == U'\u25bc' ? down : character == U'\u25c4' ? to_left : to_right;
  dc.Polygon(points, 3);
}

}  // namespace

bool is_symbol(char32_t character) {
  switch (character) {
    case U'\u2588':
    case U'\u2591':
    case U'\u25a0':
    case U'\u25a1':
    case U'\u25b2':
    case U'\u25ba':
    case U'\u25bc':
    case U'\u25c4':
    case U'\u25cb':
    case U'\u25cf': return true;
    default: return line_parts(character) != kNoLine;
  }
}

void paint_symbol(CDC& dc, const CRect& cell, char32_t character, COLORREF foreground, COLORREF background) {
  if (const int parts = line_parts(character); parts != kNoLine) {
    paint_lines(dc, cell, parts, foreground);
    return;
  }
  if (character == U'\u2588') {
    dc.FillSolidRect(&cell, foreground);
    return;
  }
  if (character == U'\u2591') {
    const auto middle = [&](auto part) { return (part(foreground) + 3 * part(background)) / 4; };
    dc.FillSolidRect(&cell, RGB(middle([](COLORREF c) { return GetRValue(c); }), middle([](COLORREF c) { return GetGValue(c); }),
                                middle([](COLORREF c) { return GetBValue(c); })));
    return;
  }
  const bool filled = character != U'\u25a1' && character != U'\u25cb';
  CPen pen(PS_SOLID, 1, foreground);
  CBrush brush(filled ? foreground : background);
  CPen* old_pen = dc.SelectObject(&pen);
  CBrush* old_brush = dc.SelectObject(&brush);
  const CRect box = center_square(cell);
  if (character == U'\u25a0' || character == U'\u25a1') {
    dc.Rectangle(&box);
  } else if (character == U'\u25cb' || character == U'\u25cf') {
    dc.Ellipse(&box);
  } else {
    paint_arrow(dc, box, character);
  }
  dc.SelectObject(old_brush);
  dc.SelectObject(old_pen);
}

}  // namespace openpcomm
