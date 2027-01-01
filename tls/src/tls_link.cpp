// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/tls_link.h"

#include <utility>

#include "start_tls.h"
#include "tls_engine.h"

namespace openpcomm {

namespace {

/// Make the best engine for this computer.
std::unique_ptr<TlsEngine> make_engine(const TlsSettings& settings, const std::string& host) {
#ifdef _WIN32
  if (auto engine = make_windows_engine(settings, host)) {
    return engine;
  }
#endif
  return make_mbedtls_engine(settings, host);
}

}  // namespace

TlsLink::TlsLink(std::unique_ptr<Link> link, TlsSettings settings, std::string host, EngineFactory factory)
    : link_(std::move(link)),
      settings_(std::move(settings)),
      host_(std::move(host)),
      factory_(factory ? std::move(factory) : EngineFactory(make_engine)) {}

TlsLink::~TlsLink() { close(); }

void TlsLink::open() {
  close();
  problem_ = TlsProblem::None;
  info_ = {};
  ended_ = false;
  start_time_ = {};
  set_state(LinkState::Connecting);
  link_->open();
}

std::shared_ptr<TlsSession> TlsLink::session() const { return engine_ ? engine_->session() : nullptr; }

void TlsLink::close() {
  if (engine_ && engine_->state() == TlsEngine::State::Open) {
    engine_->close();
    flush();
  }
  start_.reset();
  engine_.reset();
  queue_.clear();
  link_->close();
  set_state(LinkState::Closed);
}

/// End the connection because of an error.
void TlsLink::fail(TlsProblem problem, std::string error) {
  close();
  problem_ = problem;
  set_state(LinkState::Failed, std::move(error));
}

/// Give the output of the protocol objects to the network.
void TlsLink::flush() {
  if (start_) {
    if (const Bytes output = start_->take_output(); !output.empty()) {
      link_->send(output);
    }
  }
  if (engine_) {
    if (const Bytes output = engine_->take_output(); !output.empty()) {
      link_->send(output);
    }
  }
}

/// Start TLS. The network connection is open.
void TlsLink::start_engine() {
  engine_ = factory_(settings_, host_);
  engine_->set_key_password(key_password_);
  engine_->resume(resumed_);
  engine_->start();
}

/// Do the work before TLS starts.
/// @param bytes  The bytes from the host. The function removes the used ones.
void TlsLink::start_step(Bytes& bytes) {
  if (start_time_ == Clock::time_point{}) {
    start_time_ = Clock::now();
  }
  if (settings_.start == TlsStart::Telnet) {
    if (!start_) {
      start_ = std::make_unique<StartTls>();
    }
    start_->receive(bytes);
    // The host must not send TLS before this side does. Bytes after the
    // negotiation are not secure, thus the program does not use them.
    bytes.clear();
    flush();
    if (start_->result() == StartTls::Result::Refused) {
      fail(TlsProblem::Protocol, "The host does not have a secure connection on this port.");
    }
    if (!start_ || start_->result() != StartTls::Result::Ready) {
      return;
    }
  }
  start_engine();
}

std::vector<std::uint8_t> TlsLink::poll() {
  if (state() != LinkState::Connecting && state() != LinkState::Open) {
    return {};
  }
  Bytes bytes = link_->poll();
  const LinkState below = link_->state();
  if (below == LinkState::Connecting) {
    start_time_ = {};
    return {};
  }
  const std::string link_error = link_->error();
  if (!engine_ && (below == LinkState::Open || !bytes.empty())) {
    start_step(bytes);
  }
  Bytes data;
  if (engine_) {
    engine_->receive(bytes);
    flush();
    data = engine_->take_data();
    info_ = engine_->info();
    switch (engine_->state()) {
      case TlsEngine::State::Failed: {
        // Copy the values, because fail() removes the engine.
        const TlsProblem problem = engine_->problem();
        fail(problem, std::string(engine_->error()));
        return data;
      }
      case TlsEngine::State::Closed:
        ended_ = true;
        fail(TlsProblem::None, "The host closed the connection.");
        return data;
      case TlsEngine::State::Open:
        if (state() == LinkState::Connecting) {
          set_state(LinkState::Open);
          send(std::exchange(queue_, {}));
        }
        break;
      case TlsEngine::State::Start: break;
    }
  }
  if (below == LinkState::Failed) {
    if (state() == LinkState::Connecting && (engine_ || start_)) {
      fail(TlsProblem::Protocol, "The host closed the connection before TLS started. " + link_error);
    } else if (state() != LinkState::Failed) {
      ended_ = link_->ended();
      fail(TlsProblem::None, link_error);
    }
  } else if (state() == LinkState::Connecting && Clock::now() - start_time_ > kStartTime) {
    fail(TlsProblem::Protocol, "The host did not start TLS.");
  }
  return data;
}

void TlsLink::finish() {
  if (engine_ && engine_->state() == TlsEngine::State::Open) {
    engine_->close();
    flush();
  }
  link_->finish();
}

void TlsLink::send(std::span<const std::uint8_t> data) {
  if (state() == LinkState::Open && !data.empty()) {
    engine_->send(data);
    flush();
  } else if (state() == LinkState::Connecting) {
    append(queue_, data);
  }
}

}  // namespace openpcomm
