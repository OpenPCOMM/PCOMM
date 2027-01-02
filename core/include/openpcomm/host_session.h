// SPDX-License-Identifier: AGPL-3.0-only
// The base class of the sessions of this library. It connects a protocol, a
// screen and a keyboard.
#pragma once

#include <deque>
#include <memory>
#include <optional>
#include <string_view>
#include <variant>

#include "openpcomm/bidi_keyboard.h"
#include "openpcomm/session.h"
#include "openpcomm/telnet.h"

namespace openpcomm {

/// The work that is the same for all session types: waiting keys, paste,
/// undo, the trace, keep-alive and the start of a file transfer. A derived
/// class has the protocol and the screen.
class HostSession : public Session {
 public:
  void connected(Clock::time_point now) final;
  void disconnected() final;
  void receive(ByteView data, Clock::time_point now) final;
  Bytes take_output() final;
  bool tick(Clock::time_point now) final;
  void set_keep_alive(KeepAlive settings) final { keep_alive_ = settings; }

  void key(Key key) final;
  void type(char32_t character) final;
  void mouse(const MouseEvent& event) final;
  std::size_t paste(std::string_view text, const PasteRules& rules = {},
                    const std::optional<Block>& area = {}) final;
  bool erase(const Block& block) final;
  bool can_undo() const final { return undo_.has_value(); }
  void undo() final;
  void set_listener(SessionListener* listener) final { listener_ = listener; }

  bool start_transfer(std::unique_ptr<FileTransfer> transfer) final;
  FileTransfer* transfer() const final { return transfer_.get(); }
  std::unique_ptr<FileTransfer> take_transfer() final;

  Trace& trace() final { return trace_; }
  bool host_wants_tls() final { return telnet().tls_refused(); }

 protected:
  /// Connect a transfer to the protocol.
  /// @return False if the session cannot do this type of transfer now.
  virtual bool attach(FileTransfer& transfer) {
    static_cast<void>(transfer);
    return false;
  }
  /// Remove the transfer from the protocol.
  virtual void detach() {}
  /// Type the command that starts a transfer. Parts of it can wait for the
  /// host.
  /// @param command  The command, in ASCII.
  /// @param clear    True to press Clear first.
  void type_command(std::string_view command, bool clear);
  /// Return the protocol object of the derived class.
  virtual Telnet& telnet() = 0;
  /// Start the protocol with an empty state.
  virtual void on_connected() = 0;
  /// Lock the keyboard after the connection ended.
  virtual void on_disconnected() = 0;
  /// Hide the text of password fields in the trace of the next output.
  /// @param screen  The screen that the output is from.
  void hide_passwords(const FieldScreen& screen);
  /// Do a key now.
  virtual void do_key(Key key) = 0;
  /// Type a character now.
  virtual void do_type(char32_t character) = 0;
  /// Do a mouse event now.
  virtual void do_mouse(const MouseEvent& event);
  /// Return true if the host works and keys must wait.
  virtual bool must_wait() const = 0;
  /// Return true to keep the keys that the user presses while the host works.
  virtual bool keeps_keys() const { return true; }
  /// Return the screen if the program can change its fields now, or nullptr.
  virtual FieldScreen* editable_screen() { return nullptr; }
  /// Move the cursor to an input position of the editable screen.
  virtual void move_to(int position) { point(position); }
  /// Show the cursor of the editable screen at a new position.
  virtual void show_cursor(int position) { static_cast<void>(position); }
  /// Change the direction of the screen.
  virtual void reverse_screen() {}
  /// Type text with the keys that a user presses.
  /// @return The number of bytes that it typed.
  virtual std::size_t type_text(std::string_view text);
  /// Return the key that goes to the next line of pasted text.
  virtual Key next_line_key() const { return Key::NewLine; }
  /// Return the character for a tab in pasted text.
  virtual char32_t pasted_tab() const { return U' '; }

 private:
  friend class BidiKeyboard;

  /// The screen before the last change by the edit functions.
  struct Undo {
    Bytes codes;
    int cursor = 0;
  };

  void use_key(Key key);
  void use_character(char32_t character);
  FieldScreen* bidi_screen();
  void do_waiting_keys();
  void check_command();
  bool type_at(int position, char32_t character);
  static int after_pasted(const FieldScreen& screen, int position);
  std::size_t paste_rows(FieldScreen& screen, std::string_view text, const PasteRules& rules, const Block& area,
                         int first_column);
  std::size_t paste_fields(FieldScreen& screen, std::string_view text);
  void keep(std::variant<Key, char32_t> item);

  static constexpr std::size_t kMaxWaitingKeys = 256;
  std::deque<std::variant<Key, char32_t>> waiting_;
  KeepAlive keep_alive_;
  Clock::time_point last_traffic_{};
  Clock::time_point last_probe_{};
  Trace trace_;
  std::optional<Undo> undo_;
  BidiKeyboard bidi_keyboard_{*this};
  SessionListener* listener_ = nullptr;
  std::unique_ptr<FileTransfer> transfer_;
};

}  // namespace openpcomm
