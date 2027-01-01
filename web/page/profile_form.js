// SPDX-License-Identifier: AGPL-3.0-only
// The form with the settings of a session.

const SIZES_3270 = ["24x80", "32x80", "43x80", "27x132"];
const SIZES_5250 = ["24x80", "27x132"];

/** Shows the settings of a `.ws` file, and writes the changes into its text. */
export class ProfileForm {
  #text = "";

  /**
   * @param {HTMLFormElement} form The form.
   * @param {object} emulator The module from openpcomm.js.
   */
  constructor(form, emulator) {
    this.form = form;
    this.emulator = emulator;
    this.fields = form.elements;
    this.fields.codePage.replaceChildren(
      ...emulator.codePages().map((number) => new Option(String(number).padStart(3, "0"), number)));
    for (const input of this.fields.type) input.addEventListener("change", () => this.#showType());
    this.load("");
  }

  /** @returns {boolean} True if the form is for a 5250 session. */
  get is5250() {
    return this.fields.type.value === "5250";
  }

  /**
   * Shows the settings of a file.
   * @param {string} text The text of the file. An empty text gives a new session.
   */
  load(text) {
    this.#text = text;
    const profile = this.emulator.readProfile(text);
    const fields = this.fields;
    fields.type.value = profile.is5250 ? "5250" : "3270";
    for (const name of ["host", "port", "names", "user", "codePage"]) fields[name].value = profile[name];
    fields.tn3270e.checked = profile.tn3270e;
    this.#showType(`${profile.rows}x${profile.columns}`);
  }

  /** @returns {string} The text of the file with the settings of the form. */
  text() {
    const fields = this.fields;
    const [rows, columns] = fields.size.value.split("x").map(Number);
    return this.emulator.writeProfile(this.#text, {
      is5250: this.is5250,
      host: fields.host.value.trim(),
      port: Number(fields.port.value),
      names: fields.names.value.trim(),
      rows,
      columns,
      codePage: Number(fields.codePage.value),
      tn3270e: fields.tn3270e.checked,
      user: fields.user.value.trim(),
    });
  }

  /**
   * Shows the settings that the type of session has.
   * @param {string} size The screen size to select.
   */
  #showType(size = this.fields.size.value) {
    const type = this.fields.type.value;
    const sizes = this.is5250 ? SIZES_5250 : SIZES_3270;
    // A file can have a size that is not in the list.
    const all = this.is5250 || sizes.includes(size) ? sizes : [...sizes, size];
    this.fields.size.replaceChildren(...all.map((text) => new Option(text.replace("x", " x "), text)));
    this.fields.size.value = all.includes(size) ? size : sizes[0];
    this.form.querySelector("#names-label").textContent = this.is5250 ? "Device name" : "LU name";
    for (const row of this.form.querySelectorAll("[data-only]")) row.hidden = row.dataset.only !== type;
  }
}
