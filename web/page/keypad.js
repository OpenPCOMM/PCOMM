// SPDX-License-Identifier: AGPL-3.0-only
// The buttons for keys that a keyboard possibly does not have.

const COMMON = [["Enter", "Enter"], ["Reset", "Reset"], ["Clear", "Clear"], ["Attn", "Attention"], ["SysReq", "SysReq"]];
const ONLY_3270 = [["PA1", "Pa1"], ["PA2", "Pa2"], ["PA3", "Pa3"], ["Erase EOF", "EraseEndOfField"]];
const ONLY_5250 = [["Field Exit", "FieldExit"], ["Page Up", "RollDown"], ["Page Down", "RollUp"], ["Help", "Help"]];

/**
 * Makes the buttons for a session.
 * @param {HTMLElement} parent The element for the buttons.
 * @param {boolean} is5250 True for a 5250 session.
 * @param {function(string)} press Gets the name of the key.
 */
export function fillKeypad(parent, is5250, press) {
  const functions = Array.from({ length: 24 }, (_, index) => [`F${index + 1}`, `Pf${index + 1}`]);
  const make = ([label, key]) => {
    const button = document.createElement("button");
    button.type = "button";
    button.textContent = label;
    button.addEventListener("click", () => press(key));
    return button;
  };
  // The buttons must not take the focus. Else the keyboard of a phone closes.
  parent.onpointerdown = (event) => event.preventDefault();
  parent.onmousedown = parent.onpointerdown;
  parent.replaceChildren(...[...COMMON, ...(is5250 ? ONLY_5250 : ONLY_3270), ...functions].map(make));
}
