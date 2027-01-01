// SPDX-License-Identifier: AGPL-3.0-only
// The WebSocket to the gateway.

const PROTOCOL = "openpcomm.v1";

/**
 * Makes the address of the gateway for a host.
 * @param {string} gateway The name and the port of the gateway.
 * @param {string} host The host to connect to.
 * @param {number} port The port of the host.
 * @returns {string} The address.
 */
export function gatewayUrl(gateway, host, port) {
  return `ws://${gateway}/connect?${new URLSearchParams({ host, port })}`;
}

/** Does the orders of the emulator, and reports the events of the WebSocket to a listener. */
export class GatewaySocket {
  #socket = null;

  /**
   * @param {string} url The address from gatewayUrl.
   * @param {{onOpen: function(boolean), onData: function(Uint8Array), onClose: function(string, boolean)}} listener
   *   Gets the events. onOpen gets true if the gateway uses TLS to the host.
   *   onClose gets the cause, and true if there was no connection to the gateway.
   */
  constructor(url, listener) {
    this.url = url;
    this.listener = listener;
  }

  /** Starts a connection. */
  open() {
    this.close();
    const socket = new WebSocket(this.url, PROTOCOL);
    socket.binaryType = "arraybuffer";
    let reached = false;
    // An old socket can have events after close(). They have no effect.
    const on = (name, action) => socket.addEventListener(name, (event) => {
      if (socket === this.#socket) action(event);
    });
    on("open", () => { reached = true; });
    on("message", ({ data }) => {
      // The gateway sends text one time, when the host answers.
      if (typeof data === "string") this.listener.onOpen(JSON.parse(data).secure);
      else this.listener.onData(new Uint8Array(data));
    });
    on("close", ({ reason }) => {
      this.#socket = null;
      const cause = reached ? "The connection to the gateway ended." : "The page cannot connect to the gateway.";
      this.listener.onClose(reason || cause, !reached);
    });
    this.#socket = socket;
  }

  /** Ends the connection without an event. */
  close() {
    const socket = this.#socket;
    this.#socket = null;
    socket?.close();
  }

  /**
   * Sends bytes to the host.
   * @param {Uint8Array} bytes The bytes. The function copies them.
   */
  send(bytes) {
    this.#socket?.send(bytes);
  }
}
