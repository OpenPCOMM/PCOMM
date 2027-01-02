// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/modem_transfer.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "dmodemctl.h"

namespace openpcomm {

namespace {

/// Return the number that D-Modem uses for a protocol.
int engine_id(ModemProtocol protocol) {
  switch (protocol) {
    case ModemProtocol::Xmodem: return DMC_XFER_XMODEM;
    case ModemProtocol::Xmodem1k: return DMC_XFER_XMODEM_1K;
    case ModemProtocol::Ymodem: return DMC_XFER_YMODEM;
    case ModemProtocol::YmodemG: return DMC_XFER_YMODEM_G;
    case ModemProtocol::Kermit: return DMC_XFER_KERMIT;
    case ModemProtocol::Zmodem: break;
  }
  return DMC_XFER_ZMODEM;
}

/// Return the last part of a path.
std::string file_name(const std::string& path) { return path.substr(path.find_last_of("/\\") + 1); }

/// Put a name after a folder.
std::string path_in(const std::string& folder, const std::string& name) {
  const bool complete = folder.empty() || folder.ends_with('/') || folder.ends_with('\\');
#ifdef _WIN32
  return folder + (complete ? "" : "\\") + name;
#else
  return folder + (complete ? "" : "/") + name;
#endif
}

/// Return the number of bytes of a file, or 0 for an error.
std::uint64_t size_of(const std::string& path) {
  const std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(std::fopen(path.c_str(), "rb"), &std::fclose);
  if (file == nullptr || std::fseek(file.get(), 0, SEEK_END) != 0) {
    return 0;
  }
  return static_cast<std::uint64_t>(std::max(0L, std::ftell(file.get())));
}

/// Change the error text of D-Modem to a sentence.
std::string sentence(std::string text) {
  if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') {
    text[0] = static_cast<char>(text[0] - 'a' + 'A');
  }
  return text + ".";
}

}  // namespace

void ModemTransfer::Deleter::operator()(dmc_xfer* transfer) const { dmc_xfer_free(transfer); }

ModemTransfer::ModemTransfer(Options options, std::function<void()> notify)
    : options_(std::move(options)), notify_(std::move(notify)) {
  if (options_.send) {
    for (const std::string& path : options_.files) {
      files_.push_back({path, file_name(path), 0, size_of(path)});
    }
  }
}

/// Return the engine, and start its thread at the first call.
/// @return nullptr if it did not start.
dmc_xfer* ModemTransfer::engine() {
  if (std::exchange(started_, true)) {
    return transfer_.get();
  }
  dmc_xfer_options settings{};
  settings.resume = options_.resume;
  const int protocol = engine_id(options_.protocol);
  if (options_.send) {
    std::vector<const char*> paths;
    for (const std::string& path : options_.files) {
      paths.push_back(path.c_str());
    }
    transfer_.reset(dmc_xfer_send_opt(protocol, paths.data(), static_cast<int>(paths.size()), &settings));
  } else {
    transfer_.reset(dmc_xfer_receive_opt(protocol, options_.folder.c_str(), options_.name.c_str(), &settings));
  }
  dmc_xfer_set_notify(
      transfer_.get(),
      [](void* self) {
        if (const auto& function = static_cast<ModemTransfer*>(self)->notify_) {
          function();
        }
      },
      this);
  return transfer_.get();
}

ModemTransfer::~ModemTransfer() = default;

void ModemTransfer::receive(ByteView data) {
  dmc_xfer_feed(engine(), reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()));
}

Bytes ModemTransfer::take_output(std::size_t size) {
  Bytes out(size);
  out.resize(static_cast<std::size_t>(
      dmc_xfer_output(engine(), reinterpret_cast<char*>(out.data()), static_cast<int>(size))));
  return out;
}

Bytes ModemTransfer::take_rest() {
  Bytes out;
  char part[4096];
  while (const int count = dmc_xfer_leftover(transfer_.get(), part, sizeof part)) {
    out.insert(out.end(), part, part + count);
  }
  return out;
}

/// Find the file that goes to the host now.
/// @param now       The name of the file.
/// @param complete  The number of files that the host has.
/// @param running   False at the end of the transfer.
void ModemTransfer::update_sent(const std::string& now, std::size_t complete, bool running) {
  const auto first = std::ranges::find_if(files_, [](const File& file) { return !file.complete && !file.skipped; });
  const auto place = running ? std::find_if(first, files_.end(), [&](const File& file) { return file.host == now; })
                             : files_.end();
  if (running && place == files_.end()) {
    return;
  }
  // The files before this one are complete, or the host did not want them.
  std::size_t left = complete - static_cast<std::size_t>(std::ranges::count(files_, true, &File::complete));
  for (auto file = first; file != place; ++file) {
    if (left > 0) {
      --left;
      file->complete = true;
      file->bytes = file->size.value_or(0);
    } else {
      file->skipped = true;
    }
  }
}

/// Add the files that came from the host.
/// @param now      The name of the file that comes now.
/// @param running  False at the end of the transfer.
void ModemTransfer::update_received(const std::string& now, bool running) {
  if (!files_.empty() && !files_.back().complete) {
    files_.pop_back();
  }
  while (const char* const name = dmc_xfer_received(transfer_.get(), static_cast<int>(files_.size()))) {
    const std::string path = path_in(options_.folder, name);
    const std::uint64_t size = size_of(path);
    files_.push_back({path, name, size, size, true});
  }
  if (running && !now.empty() && (files_.empty() || files_.back().host != now)) {
    files_.push_back({path_in(options_.folder, now), now});
  }
}

void ModemTransfer::tick(Clock::time_point now) {
  FileTransfer::tick(now);
  if (finished()) {
    return;
  }
  if (state() == State::Stopping && !std::exchange(stopped_, true)) {
    dmc_xfer_cancel(engine());
  }
  dmc_xfer_status status{};
  dmc_xfer_get_status(engine(), &status);
  const bool running = status.running != 0;
  const std::string error = transfer_ == nullptr ? "the protocol did not start" : status.result;
  if (options_.send) {
    if (error.empty()) {
      update_sent(status.file, static_cast<std::size_t>(status.files), running);
    }
  } else {
    update_received(status.file, running);
  }
  std::uint64_t total = 0;
  for (File& file : files_) {
    if (running && !file.complete && !file.skipped && file.host == status.file) {
      file.bytes = static_cast<std::uint64_t>(std::max(0LL, status.bytes));
      if (status.size >= 0) {
        file.size = static_cast<std::uint64_t>(status.size);
      }
      start();
    }
    total += file.bytes;
  }
  set_bytes(total);
  if (!running) {
    if (stopped_) {
      fail("You stopped the transfer.");
    } else if (!error.empty()) {
      lose(sentence(error));
    } else {
      complete("");
    }
  }
}

bool ModemTransfer::moves_many(ModemProtocol protocol) { return dmc_xfer_batch(engine_id(protocol)) != 0; }

std::string ModemTransfer::name(ModemProtocol protocol) { return dmc_xfer_label(engine_id(protocol)); }

std::string ModemTransfer::usual_command(ModemProtocol protocol, bool send, const std::string& files) {
  std::string out = dmc_xfer_command(engine_id(protocol), !send);
  // A space at the end shows that the command needs a name.
  return out.ends_with(' ') ? out + files : out;
}

}  // namespace openpcomm
