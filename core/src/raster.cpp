// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/raster.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numeric>

namespace openpcomm {

namespace {

/// Return the nearest pixel. A very large coordinate stays in the range of
/// the type.
long long nearest(double value) { return static_cast<long long>(std::floor(std::clamp(value, -1e8, 1e8) + 0.5)); }

}  // namespace

// ---------------------------------------------------------------------------
// Stencil

Stencil::Stencil(int width, int height)
    : width_(width), pixels_(static_cast<std::size_t>(width) * height), rows_(height) {}

void Stencil::clear() {
  for (int y = 0; y < height(); ++y) {
    const auto start = pixels_.begin() + static_cast<std::ptrdiff_t>(y) * width_;
    std::fill(start + rows_[y].first, start + rows_[y].end, std::uint8_t{0});
    rows_[y] = {};
  }
}

void Stencil::plot(int x, int y) {
  if (x < 0 || x >= width_ || y < 0 || y >= height()) {
    return;
  }
  pixels_[static_cast<std::size_t>(y) * width_ + x] = 1;
  Row& row = rows_[y];
  if (row.first == row.end) {
    row = {x, x + 1};
  } else {
    row = {std::min(row.first, x), std::max(row.end, x + 1)};
  }
}

void Stencil::remove(int x, int y) {
  if (x >= 0 && x < width_ && y >= 0 && y < height()) {
    pixels_[static_cast<std::size_t>(y) * width_ + x] = 0;
  }
}

void Stencil::line(RasterPoint from, RasterPoint to, std::span<const int> dashes, long long& phase) {
  const long long x = nearest(from.x), y = nearest(from.y);
  const long long dx = nearest(to.x) - x, dy = nearest(to.y) - y;
  const long long steps = std::max(std::llabs(dx), std::llabs(dy));
  // Do only the steps that are in the raster along the longer axis.
  const bool flat = std::llabs(dx) >= std::llabs(dy);
  const long long start = flat ? x : y, direction = (flat ? dx : dy) < 0 ? -1 : 1, limit = flat ? width_ : height();
  const long long first = std::max(0LL, direction > 0 ? -start : start - limit + 1);
  const long long last = std::min(steps, direction > 0 ? limit - 1 - start : start);
  const long long period = std::accumulate(dashes.begin(), dashes.end(), 0LL);

  const auto is_on = [&](long long step) {
    if (period == 0) {
      return true;
    }
    long long at = (phase + step) % period;
    bool on = true;
    for (const int length : dashes) {
      if (at < length) {
        break;
      }
      at -= length;
      on = !on;
    }
    return on;
  };
  // Half of a step is added, thus the division gives the nearest pixel.
  const auto along = [steps](long long distance, long long step) {
    const long long value = 2 * distance * step;
    return steps == 0 ? 0 : (value >= 0 ? value + steps : value - steps) / (2 * steps);
  };
  for (long long step = first; step <= last; ++step) {
    if (is_on(step)) {
      plot(static_cast<int>(x + along(dx, step)), static_cast<int>(y + along(dy, step)));
    }
  }
  phase += steps;
}

void Stencil::fill(std::span<const std::vector<RasterPoint>> figures) {
  std::vector<std::vector<float>> crossings(rows_.size());
  for (const auto& figure : figures) {
    for (std::size_t i = 0; i < figure.size(); ++i) {
      RasterPoint a = figure[i], b = figure[(i + 1) % figure.size()];
      if (a.y > b.y) {
        std::swap(a, b);
      }
      const int first = static_cast<int>(std::clamp(std::ceil(a.y), 0.0, static_cast<double>(height())));
      const int end = static_cast<int>(std::clamp(std::ceil(b.y), 0.0, static_cast<double>(height())));
      for (int y = first; y < end; ++y) {
        crossings[y].push_back(static_cast<float>(a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y)));
      }
    }
  }
  for (int y = 0; y < height(); ++y) {
    std::ranges::sort(crossings[y]);
    for (std::size_t i = 0; i + 1 < crossings[y].size(); i += 2) {
      const auto edge = [&](float x) { return static_cast<int>(std::clamp(std::ceil(x), 0.0f, static_cast<float>(width_))); };
      const int end = edge(crossings[y][i + 1]);
      for (int x = edge(crossings[y][i]); x < end; ++x) {
        plot(x, y);
      }
    }
  }
}

void Stencil::thicken() {
  // Go from the bottom right, thus a new pixel does not make one more.
  for (int y = height() - 1; y >= 0; --y) {
    const Row old = rows_[y];
    for (int x = old.end - 1; x >= old.first; --x) {
      if (has(x, y)) {
        plot(x + 1, y);
        plot(x, y + 1);
        plot(x + 1, y + 1);
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Raster

Raster::Raster(int rows, int columns, int cell_width, int cell_height)
    : width_(columns * cell_width),
      cell_height_(cell_height),
      columns_(columns),
      pixels_(static_cast<std::size_t>(width_) * rows * cell_height),
      column_of_(width_),
      versions_(static_cast<std::size_t>(rows) * columns) {
  for (int x = 0; x < width_; ++x) {
    column_of_[x] = static_cast<std::uint16_t>(x / cell_width);
  }
}

void Raster::clear() {
  std::ranges::fill(pixels_, std::uint8_t{0});
  std::ranges::fill(versions_, 0U);
}

void Raster::paint(const Stencil& shape, const RasterTile& tile, std::uint8_t color, RasterMix mix) {
  if (mix == RasterMix::LeaveAlone) {
    return;
  }
  ++changes_;
  for (int y = 0; y < height(); ++y) {
    const Stencil::Row row = shape.row(y);
    if (row.first == row.end) {
      continue;
    }
    std::uint8_t* const pixels = &pixels_[static_cast<std::size_t>(y) * width_];
    std::uint32_t* const versions = &versions_[static_cast<std::size_t>(y / cell_height_) * columns_];
    const std::uint8_t* const source = &tile.pixels[static_cast<std::size_t>(y % tile.height) * tile.width];
    for (int x = row.first; x < row.end; ++x) {
      std::uint8_t next = source[x % tile.width];
      if (!shape.has(x, y) || next == 0) {
        continue;
      }
      if (next == RasterTile::kInk) {
        next = color;
      }
      std::uint8_t& pixel = pixels[x];
      switch (mix) {
        case RasterMix::Or: pixel |= next; break;
        case RasterMix::ExclusiveOr: pixel ^= next; break;
        case RasterMix::Underpaint: pixel = pixel == 0 ? next : pixel; break;
        default: pixel = next; break;
      }
      versions[column_of_[x]] = changes_;
    }
  }
}

}  // namespace openpcomm
