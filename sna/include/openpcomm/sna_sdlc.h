// SPDX-License-Identifier: AGPL-3.0-only
// SDLC: the link between a host and the stations on a communication line.
// This computer is a secondary station, thus it sends only after a poll.
// Refer to the public manual GA27-3136, "SNA Formats", chapter 1.
#pragma once

#include <chrono>
#include <deque>
#include <memory>

#include "openpcomm/link.h"
#include "openpcomm/sna_link.h"

namespace openpcomm::sna {

/// Changes frames to the bytes of a line and back. A frame here has the
/// address, the control field and the information.
class FrameCode {
 public:
  virtual ~FrameCode() = default;
  /// Return the bytes of one frame.
  virtual Bytes encode(ByteView frame) const = 0;
  /// Use bytes from the line.
  /// @return The good frames that are complete.
  virtual std::vector<Bytes> decode(ByteView data) = 0;
  /// Forget an incomplete frame.
  virtual void reset() = 0;
};

/// The code for a line that carries complete bytes, for example a modem
/// (ISO/IEC 13239, start-stop transmission). X'7E' is the flag, X'7D' the
/// escape byte, and each frame has a check sequence of 16 bits.
class StartStopCode : public FrameCode {
 public:
  Bytes encode(ByteView frame) const override;
  std::vector<Bytes> decode(ByteView data) override;
  void reset() override;

  /// Return the check sequence of some bytes (CRC-16 of ISO/IEC 13239).
  static std::uint16_t check_sequence(ByteView data);

 private:
  Bytes frame_;
  bool escaped_ = false;
  bool too_long_ = false;
};

/// The code of an emulated IBM 3705 that has its lines on TCP. A frame has
/// no escape bytes, and its check sequence is always X'470F'.
class EmulatedLineCode : public FrameCode {
 public:
  Bytes encode(ByteView frame) const override;
  std::vector<Bytes> decode(ByteView data) override;
  void reset() override { input_.clear(); }

 private:
  Bytes input_;
};

/// A secondary station on an SDLC line.
class SdlcLink : public DataLink {
 public:
  using Clock = std::chrono::steady_clock;

  /// The settings of the station.
  struct Options {
    std::uint8_t address = 0xc1;   ///< The address of the station on the line.
    NodeIdentity identity;
    std::size_t maximum = 265;     ///< The longest part of a message (MAXDATA on the host).
    int window = 7;                ///< The number of frames without an answer (1 to 7).
    /// The time without a poll after which the connection is lost.
    std::chrono::seconds idle_limit{60};
  };

  /// @param line     The connection that carries the bytes.
  /// @param code     The form of the frames on this line.
  /// @param options  The settings.
  SdlcLink(std::unique_ptr<Link> line, std::unique_ptr<FrameCode> code, Options options);

  void open() override;
  void close() override;
  std::vector<Bytes> poll() override;
  void send(Bytes part) override { output_.push_back(std::move(part)); }
  std::size_t maximum() const override { return options_.maximum; }
  void set_window(void* window, unsigned message) override { line_->set_window(window, message); }

 private:
  void receive(ByteView frame, std::vector<Bytes>& parts);
  Bytes exchange_id() const;
  void on_unnumbered(std::uint8_t command, bool poll, ByteView data);
  void acknowledge(int next);
  void answer_poll();
  void reject(std::uint8_t command, std::uint8_t cause);
  void send_frame(std::uint8_t control, ByteView data = {});
  void reset_counts();

  std::unique_ptr<Link> line_;
  std::unique_ptr<FrameCode> code_;
  Options options_;
  std::deque<Bytes> output_;      ///< The parts that have no acknowledgement.
  int sent_ = 0;                  ///< The number of parts in output_ that were sent.
  int acknowledged_ = 0;          ///< The number of the first part in output_.
  int expected_ = 0;              ///< The number of the next frame from the host.
  bool host_busy_ = false;
  Clock::time_point last_frame_{};
};

}  // namespace openpcomm::sna
