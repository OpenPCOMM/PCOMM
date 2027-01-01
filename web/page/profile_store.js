// SPDX-License-Identifier: AGPL-3.0-only
// The saved sessions in the browser.

const KEY = "openpcomm.sessions";

/** Keeps the text of `.ws` files by name. */
export class ProfileStore {
  /** @param {Storage} storage The storage, usually localStorage. */
  constructor(storage) {
    this.storage = storage;
  }

  /** @returns {string[]} The names, in the order of the alphabet. */
  names() {
    return Object.keys(this.#read()).sort((a, b) => a.localeCompare(b));
  }

  /**
   * Returns a saved session.
   * @param {string} name The name.
   * @returns {string} The text of the file. It is empty if there is none.
   */
  get(name) {
    return this.#read()[name] ?? "";
  }

  /**
   * Saves a session.
   * @param {string} name The name.
   * @param {string} text The text of the file.
   */
  set(name, text) {
    this.storage.setItem(KEY, JSON.stringify({ ...this.#read(), [name]: text }));
  }

  /**
   * Removes a session.
   * @param {string} name The name.
   */
  delete(name) {
    const { [name]: removed, ...others } = this.#read();
    this.storage.setItem(KEY, JSON.stringify(others));
  }

  /** @returns {Object<string, string>} All sessions. Damaged data gives none. */
  #read() {
    try {
      return JSON.parse(this.storage.getItem(KEY)) ?? {};
    } catch {
      return {};
    }
  }
}
