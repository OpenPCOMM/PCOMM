// SPDX-License-Identifier: AGPL-3.0-only
// Changes browser keys and text into terminal keys and characters.

// These are the keys of the standard layout in the program for Windows.
// docs/keyboard.md has the table for the user. A name is the modifiers and
// the key of the browser event.
const KEYS_3270 = {
  Enter: "Enter", "Shift+Enter": "NewLine",
  "Alt+Enter": "ScreenReverse", "Alt+Shift+Enter": "FieldReverse",
  Escape: "Attention", "Shift+Escape": "SysReq",
  Pause: "Clear",
  Tab: "Tab", "Shift+Tab": "BackTab",
  Backspace: "Backspace", "Shift+Backspace": "Backspace",
  Insert: "Insert", "Shift+Insert": "Duplicate", "Alt+Insert": "Pa1",
  Home: "Home", "Shift+Home": "FieldMark", "Alt+Home": "Pa2",
  PageUp: "Pf7", "Shift+PageUp": "Pa3", PageDown: "Pf8",
  Delete: "Delete", "Ctrl+Delete": "DeleteWord",
  End: "EraseEndOfField", "Shift+End": "EraseField", "Alt+End": "EraseInput",
  ArrowUp: "Up", ArrowDown: "Down", ArrowLeft: "Left", ArrowRight: "Right",
  "Alt+ArrowUp": "FastUp", "Alt+ArrowDown": "FastDown",
  "Alt+ArrowLeft": "PreviousWord", "Alt+ArrowRight": "NextWord",
  "Ctrl+F9": "CursorSelect",
  ControlLeft: "Reset", ControlRight: "NewLine",
};
for (let number = 1; number <= 12; number += 1) {
  KEYS_3270[`F${number}`] = `Pf${number}`;
  KEYS_3270[`Shift+F${number}`] = `Pf${number + 12}`;
}

const KEYS_5250 = {
  ...KEYS_3270,
  PageUp: "RollDown", PageDown: "RollUp",
  NumpadEnter: "FieldExit", "Ctrl+Enter": "NewLine",
  NumpadAdd: "FieldPlus", NumpadSubtract: "FieldMinus",
  "Alt+F1": "Help", "Ctrl+p": "Print",
  ControlRight: "FieldExit",
};

// The input element always holds this text. Android then reports the Backspace key.
const SENTINEL = "\u00a0";

/**
 * Finds the terminal key for a browser key.
 * @param {KeyboardEvent} event The event.
 * @param {boolean} is5250 True for a 5250 session.
 * @returns {string|undefined} The name of the key, or no value.
 */
export function findKey(event, is5250) {
  // AltGr makes characters. Windows reports it as Ctrl and Alt.
  if (event.metaKey || event.getModifierState?.("AltGraph")) return undefined;
  const modifiers = `${event.ctrlKey ? "Ctrl+" : ""}${event.altKey ? "Alt+" : ""}${event.shiftKey ? "Shift+" : ""}`;
  const keys = is5250 ? KEYS_5250 : KEYS_3270;
  return keys[modifiers + event.code] ?? keys[modifiers + event.key];
}

/**
 * Compares two values of the input element.
 * @param {string} before The value before the change.
 * @param {string} after The value after the change.
 * @returns {{erase: number, insert: string}} The characters to erase and to add at the end.
 */
export function compareInput(before, after) {
  let same = 0;
  while (same < before.length && before[same] === after[same]) same += 1;
  return { erase: before.length - same, insert: after.slice(same) };
}

/** Sends the keys of an input element to a terminal. */
export class Keyboard {
  #previous = SENTINEL;
  #control = null;

  /**
   * @param {HTMLInputElement} input The input element.
   * @param {{key: function(string), type: function(string), is5250: boolean}} terminal Gets the keys.
   */
  constructor(input, terminal) {
    this.input = input;
    this.terminal = terminal;
    this.#clear();
    input.addEventListener("keydown", (event) => this.keyDown(event));
    input.addEventListener("keyup", (event) => this.#keyUp(event));
    input.addEventListener("blur", () => { this.#control = null; });
    input.addEventListener("input", (event) => this.#change(event));
    input.addEventListener("compositionend", () => this.#clear());
    input.addEventListener("paste", (event) => {
      event.preventDefault();
      this.#paste(event.clipboardData.getData("text/plain"));
    });
  }

  /** Forgets a Ctrl key that is down. Call it when the user uses the mouse. */
  cancelControl() {
    this.#control = null;
  }

  /**
   * Does the function of a key.
   * @param {KeyboardEvent} event The event.
   */
  keyDown(event) {
    if (event.isComposing) return;
    if (event.key === "Control") {
      // A Ctrl key has a function only if the user presses it alone.
      if (!event.repeat) this.#control = event.code;
      return;
    }
    this.#control = null;
    const key = findKey(event, this.terminal.is5250);
    if (key) {
      event.preventDefault();
      this.#clear();
      this.terminal.key(key);
    }
  }

  /**
   * Does the function of a Ctrl key that the user pressed alone.
   * @param {KeyboardEvent} event The event.
   */
  #keyUp(event) {
    if (event.key !== "Control" || this.#control !== event.code) return;
    this.#control = null;
    this.terminal.key(findKey({ code: event.code }, this.terminal.is5250));
  }

  /**
   * Sends changed text to the terminal.
   * @param {InputEvent} event The event.
   */
  #change(event) {
    const { erase, insert } = compareInput(this.#previous, this.input.value);
    this.#previous = this.input.value;
    for (let count = 0; count < erase; count += 1) this.terminal.key("Backspace");
    if (insert) this.terminal.type(insert);
    // A change during composition breaks the keyboards of some phones.
    if (!event.isComposing) this.#clear();
  }

  /**
   * Types text from the clipboard. Each new line goes to the next input row.
   * @param {string} text The text.
   */
  #paste(text) {
    text.replace(/\r?\n$/, "").split(/\r?\n/).forEach((line, index) => {
      if (index > 0) this.terminal.key("NewLine");
      this.terminal.type(line.replaceAll("\t", " "));
    });
  }

  /** Puts the input element back to its first state. */
  #clear() {
    this.input.value = SENTINEL;
    this.#previous = SENTINEL;
  }
}
