// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/api_types.h"

#include <algorithm>

namespace openpcomm {

bool can_share(ApiSharing one, ApiSharing other) {
  using enum ApiSharing;
  // Each row has a bit for each value of the other program. The table is
  // the same in the two directions.
  constexpr auto bit = [](ApiSharing item) { return 1u << static_cast<int>(item); };
  constexpr unsigned kTable[] = {
      bit(SuperWrite) | bit(WriteSuper) | bit(WriteWrite) | bit(ReadWrite),
      bit(SuperWrite),
      bit(SuperWrite) | bit(WriteWrite) | bit(ReadWrite),
      bit(ReadWrite),
      0,
      bit(SuperWrite) | bit(WriteWrite) | bit(WriteRead) | bit(ReadWrite),
  };
  return (kTable[static_cast<int>(one)] & bit(other)) != 0;
}

int api_event_code(ApiWatch watch, int events) {
  constexpr int kFirst = 21, kSecond = 22, kBoth = 23, kClose = 26, kPrint = 44;
  const bool screen = (events & kScreenChange) != 0, area = (events & kAreaChange) != 0;
  switch (watch) {
    case ApiWatch::Update:
      return screen && area ? kBoth : screen ? kSecond : area ? kFirst : (events & kPrintEnd) != 0 ? kPrint : 0;
    case ApiWatch::Closing: return events != 0 ? kClose : 0;
    case ApiWatch::Communication:
      return (events & kDisconnected) != 0 ? kSecond : (events & kConnected) != 0 ? kFirst : 0;
    default: return 0;
  }
}

void ApiNotice::archive(Archive& archive) {
  archive.value(kind);
  archive.value(window);
  archive.value(message);
  archive.value(parameter);
  archive.value(function);
  archive.text(event);
}

void ApiSession::archive(Archive& archive) {
  archive.value(letter);
  archive.text(name);
  archive.text(profile);
  archive.value(type);
  archive.value(rows);
  archive.value(columns);
  archive.value(code_page);
  for (bool* flag : {&connected, &wanted, &color, &permitted, &secure, &playing, &macro_failed}) {
    archive.value(*flag);
  }
  archive.value(key_locks);
  archive.text(host);
  archive.value(port);
  archive.text(lu_name);
  archive.value(window);
  archive.value(process);
}

void ApiField::archive(Archive& archive) {
  archive.value(start);
  archive.value(length);
  archive.value(attribute);
  for (bool* flag : {&is_protected, &numeric, &hidden, &bright, &modified, &pen}) {
    archive.value(*flag);
  }
}

int ApiView::field_at(int position) const {
  if (fields.empty()) {
    return -1;
  }
  const int count = static_cast<int>(fields.size());
  const auto after = [&](int place) {
    return static_cast<int>(std::ranges::upper_bound(fields, place, {}, &ApiField::start) - fields.begin());
  };
  if (cells[position].is(ApiCell::kIsAttribute)) {
    const int start = (position + 1) % size();
    if (const int index = after(start) - 1; index >= 0 && fields[index].start == start) {
      return index;
    }
  }
  // A position before the first field is in the last one, which continues at
  // the start of the screen.
  const int index = after(position) - 1;
  return index >= 0 ? index : count - 1;
}

void ApiView::archive(Archive& archive) {
  session.archive(archive);
  archive.value(keyboard);
  archive.value(info.inhibit);
  archive.value(info.owner);
  archive.value(info.row);
  archive.value(info.column);
  archive.text(info.lu_name);
  archive.value(info.error_code);
  archive.value(info.scrolled);
  for (bool* flag : {&info.insert, &info.enhanced, &info.message_waiting, &info.editing, &info.compose,
                     &info.system_request, &transferring, &held}) {
    archive.value(*flag);
  }
  archive.value(cursor);
  for (int* number : {&mark.row, &mark.column, &mark.rows, &mark.columns}) {
    archive.value(*number);
  }
  archive.list(cells, [&](ApiCell& cell) {
    archive.value(cell.character);
    archive.value(cell.attribute);
    archive.value(cell.look);
    archive.value(cell.foreground);
    archive.value(cell.background);
    archive.value(cell.has_color);
  });
  archive.list(fields, [&](ApiField& field) { field.archive(archive); });
  if (static_cast<int>(cells.size()) != session.rows * session.columns || cells.empty()) {
    archive.fail();
  }
}

void ApiWindow::archive(Archive& archive) {
  for (int* number : {&flags, &x, &y, &width, &height, &font_width, &font_height, &first_row, &first_column, &screen_x,
                      &screen_y, &screen_width, &screen_height}) {
    archive.value(*number);
  }
  archive.value(behind);
  archive.value(window);
  archive.text(title);
}

void ApiProgress::archive(Archive& archive) {
  archive.value(state);
  archive.value(bytes);
  archive.text(message);
}

void ApiRequest::archive(Archive& archive) {
  archive.value(operation);
  archive.value(client);
  archive.value(session);
  for (int& number : numbers) {
    archive.value(number);
  }
  archive.text(text);
  archive.bytes(data);
}

void ApiReply::archive(Archive& archive) {
  archive.value(result);
  archive.value(number);
  archive.text(text);
  archive.bytes(data);
}

}  // namespace openpcomm
