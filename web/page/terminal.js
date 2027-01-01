// SPDX-License-Identifier: AGPL-3.0-only
// One session: the emulator, its connection and its view.

import { GatewaySocket } from "./gateway_socket.js";

// The time between two calls of run() without an event, in milliseconds.
const TICK = 1000;

/** Connects the emulator, the gateway and the view. */
export class Terminal {
  #session;
  #timer;
  #frame = 0;

  /**
   * @param {object} emulator The module from openpcomm.js.
   * @param {string} profile The text of a `.ws` file.
   * @param {string} url The address of the gateway for the host.
   * @param {import("./screen_view.js").ScreenView} view The view.
   * @param {function(object)} onChange Gets the state after each change.
   */
  constructor(emulator, profile, url, view, onChange) {
    this.view = view;
    this.onChange = onChange;
    this.secure = false;
    this.unreachable = false;
    this.#session = new emulator.WebSession(profile, new GatewaySocket(url, {
      onOpen: (secure) => {
        this.secure = secure;
        this.unreachable = false;
        this.#session.onOpen();
        this.#run();
      },
      onData: (bytes) => {
        this.#session.onData(bytes);
        this.#run();
      },
      onClose: (cause, unreachable) => {
        this.unreachable = unreachable;
        this.#session.onClose(cause);
        this.#run();
      },
    }));
    this.is5250 = this.#session.info().is5250;
    // The timer sends the keep-alive signals and connects again after an error.
    this.#timer = setInterval(() => this.#run(), TICK);
  }

  /**
   * Starts the connection.
   * @param {string} password The password for the automatic sign-on, or an empty text.
   */
  connect(password) {
    if (password) this.#session.setPassword(password);
    this.#session.connect();
    this.#run();
  }

  /** Ends the connection and releases the memory of the session. */
  dispose() {
    clearInterval(this.#timer);
    cancelAnimationFrame(this.#frame);
    this.#session.disconnect();
    this.#session.delete();
    this.#session = null;
  }

  /**
   * Presses a key.
   * @param {string} name The name of the key, for example Pf3.
   */
  key(name) {
    this.#session.key(name);
    this.#run();
  }

  /**
   * Types characters.
   * @param {string} text The characters.
   */
  type(text) {
    for (const character of text) this.#session.type(character.codePointAt(0));
    this.#run();
  }

  /**
   * Does the function of a mouse button.
   * @param {MouseEvent} event The event.
   * @param {number} action 0 for press, 1 for release and 2 for a double click.
   */
  mouse(event, action) {
    this.#session.mouse(event.button, action, event.shiftKey, this.view.positionAt(event));
    this.#run();
  }

  /** Moves the data that is ready. Then plans one new drawing. */
  #run() {
    this.#session.run();
    if (!this.#frame) this.#frame = requestAnimationFrame(() => this.#draw());
  }

  /** Draws the changes. */
  #draw() {
    this.#frame = 0;
    const info = this.#session.info();
    this.view.draw(this.#session, info);
    this.onChange({ ...info, alarm: this.#session.takeAlarm(), secure: this.secure, unreachable: this.unreachable });
  }
}
