// SPDX-License-Identifier: AGPL-3.0-only
// The start of the page.

import loadEmulator from "./openpcomm.js";
import { gatewayUrl } from "./gateway_socket.js";
import { Keyboard } from "./keyboard.js";
import { fillKeypad } from "./keypad.js";
import { ProfileForm } from "./profile_form.js";
import { ProfileStore } from "./profile_store.js";
import { inhibitText, ScreenView } from "./screen_view.js";
import { Terminal } from "./terminal.js";
import { VERSION } from "./version.js";

const TITLE = "OpenPCOMM web terminal";
const PORT_KEY = "openpcomm.gateway-port";
const DEFAULT_PORT = "8023";

const element = (id) => document.getElementById(id);
// The gateway serves this page without TLS from the local computer.
const fromGateway = location.protocol === "http:" && ["127.0.0.1", "localhost", "[::1]"].includes(location.hostname);

/** Connects the parts of the page. */
class App {
  #terminal = null;
  #lastLock = "";
  #audio = null;

  /** @param {object} emulator The module from openpcomm.js. */
  constructor(emulator) {
    this.emulator = emulator;
    this.store = new ProfileStore(localStorage);
    this.form = new ProfileForm(element("profile"), emulator);
    this.view = new ScreenView(element("glass"), element("screen"));
    // The keyboard stays the same for each session.
    const app = this;
    this.keyboard = new Keyboard(element("keys"), {
      get is5250() { return Boolean(app.#terminal?.is5250); },
      key: (name) => this.#terminal?.key(name),
      type: (text) => this.#terminal?.type(text),
    });
    this.#prepareSetup();
    this.#prepareScreen();
  }

  /** Adds the functions of the first page. */
  #prepareSetup() {
    const { form } = this.form;
    form.elements.gatewayPort.value = localStorage.getItem(PORT_KEY) ?? DEFAULT_PORT;
    element("gateway").hidden = fromGateway;
    element("port-row").hidden = fromGateway;
    form.addEventListener("input", () => this.#showCommand());
    form.addEventListener("submit", (event) => {
      event.preventDefault();
      this.#connect();
    });
    element("saved").addEventListener("change", (event) => this.#load(this.store.get(event.target.value)));
    element("save").addEventListener("click", () => this.#save());
    element("delete").addEventListener("click", () => {
      const name = element("saved").value;
      if (name && confirm(`Delete the saved session "${name}"?`)) {
        this.store.delete(name);
        this.#showSaved("");
        this.#load("");
      }
    });
    element("open").addEventListener("click", () => element("file").click());
    element("file").addEventListener("change", (event) => this.#openFile(event.target));
    element("export").addEventListener("click", () => this.#exportFile());
    this.#showSaved("");
    this.#showCommand();
  }

  /** Adds the functions of the terminal. */
  #prepareScreen() {
    const screen = element("screen");
    const keys = element("keys");
    // The right button opens the menu of the browser.
    const send = (event, action) => {
      this.keyboard.cancelControl();
      if (event.button !== 2) this.#terminal?.mouse(event, action);
    };
    screen.addEventListener("mousedown", (event) => send(event, event.detail === 2 ? 2 : 0));
    screen.addEventListener("mouseup", (event) => send(event, 1));
    element("glass").addEventListener("click", () => {
      // The focus would remove a selection that the user made to copy text.
      if (getSelection().isCollapsed) keys.focus({ preventScroll: true });
    });
    // After a selection, the next key goes to the terminal again.
    document.addEventListener("keydown", (event) => {
      if (!this.#terminal || document.activeElement !== document.body) return;
      if (event.ctrlKey || event.metaKey || event.key === "Control") return;
      keys.focus({ preventScroll: true });
      this.keyboard.keyDown(event);
    });
    element("leave").addEventListener("click", () => this.#leave());
    addEventListener("beforeunload", (event) => {
      if (this.#terminal) event.preventDefault();
    });
  }

  /** Starts a session with the settings of the form. */
  async #connect() {
    const text = this.form.text();
    const profile = this.emulator.readProfile(text);
    const port = this.form.fields.gatewayPort.value;
    let password = "";
    if (profile.wantsPassword) {
      password = await this.#askPassword(profile.user);
      if (password === null) return;
    }
    localStorage.setItem(PORT_KEY, port);
    this.#problem("");
    const url = gatewayUrl(fromGateway ? location.host : `127.0.0.1:${port}`, profile.host, profile.port);
    this.view.setAppearance(profile);
    this.#terminal = new Terminal(this.emulator, text, url, this.view, (state) => this.#show(state));
    this.host = profile.host;
    fillKeypad(element("keypad"), this.#terminal.is5250, (key) => this.#terminal?.key(key));
    this.#showTerminal(true);
    this.#terminal.connect(password);
  }

  /** Ends the session and shows the first page. */
  #leave() {
    this.#terminal?.dispose();
    this.#terminal = null;
    this.#showTerminal(false);
  }

  /**
   * Shows the terminal or the first page.
   * @param {boolean} shown True for the terminal.
   */
  #showTerminal(shown) {
    document.body.classList.toggle("connected", shown);
    element("terminal").hidden = !shown;
    element("leave").hidden = !shown;
    element("setup").hidden = shown;
    element("state").textContent = "";
    element("title").textContent = shown ? this.host : TITLE;
    document.title = shown ? `${this.host} - OpenPCOMM` : TITLE;
    if (shown) element("keys").focus({ preventScroll: true });
  }

  /**
   * Shows the state of the session.
   * @param {object} state The state from the terminal.
   */
  #show(state) {
    if (state.unreachable) {
      // The user must start the gateway, so a new try has no use now.
      this.#leave();
      this.#problem(fromGateway ? "The gateway stopped. Start it again."
        : "The page cannot connect to the gateway. Start the gateway on this computer, and permit the connection in your browser.");
      return;
    }
    const protection = state.secure ? "Encrypted to the host" : "Not encrypted to the host";
    const text = {
      open: protection,
      connecting: "Connecting",
      failed: state.wanted ? `${state.error} The page tries again.` : state.error,
      closed: state.error || "Not connected",
    }[state.state];
    this.#setText(element("state"), text);
    element("state").classList.toggle("error", state.state === "failed");
    const lock = state.state === "open" ? inhibitText(state) : "";
    // "Wait" comes after each Enter key. A screen reader must not read it.
    if (lock !== this.#lastLock && lock && lock !== "Wait") element("live").textContent = `Keyboard locked. ${lock}.`;
    this.#lastLock = lock;
    if (state.alarm) this.#beep();
  }

  /**
   * Changes a text only if it is different. A screen reader then reads it one time.
   * @param {HTMLElement} target The element.
   * @param {string} text The text.
   */
  #setText(target, text) {
    if (target.textContent !== text) target.textContent = text;
  }

  /** Sounds the alarm of the terminal. */
  #beep() {
    this.#audio ??= new AudioContext();
    const tone = this.#audio.createOscillator();
    const volume = new GainNode(this.#audio, { gain: 0.1 });
    tone.frequency.value = 800;
    tone.connect(volume).connect(this.#audio.destination);
    tone.start();
    tone.stop(this.#audio.currentTime + 0.15);
  }

  /**
   * Shows a problem on the first page.
   * @param {string} text The text, or an empty text to remove it.
   */
  #problem(text) {
    element("problem").textContent = text;
    element("problem").hidden = !text;
  }

  /**
   * Asks for a password.
   * @param {string} user The name of the user.
   * @returns {Promise<string|null>} The password, or null after Cancel.
   */
  #askPassword(user) {
    const dialog = element("password");
    const input = element("password-text");
    element("password-user").textContent = user;
    dialog.returnValue = "cancel";
    dialog.showModal();
    return new Promise((resolve) => {
      dialog.addEventListener("close", () => {
        resolve(dialog.returnValue === "ok" ? input.value : null);
        input.value = "";
      }, { once: true });
    });
  }

  /** Shows the command that starts the gateway for the host in the form. */
  #showCommand() {
    const { host, port, gatewayPort } = this.form.fields;
    const name = host.value.trim() || host.placeholder;
    const option = gatewayPort.value === DEFAULT_PORT ? "" : `-port ${gatewayPort.value} `;
    element("command").textContent = `openpcomm-gateway ${option}${name}${port.value === "23" ? "" : `:${port.value}`}`;
    const local = element("local");
    local.href = `http://127.0.0.1:${gatewayPort.value}`;
    local.textContent = local.href.replace(/\/$/, "");
  }

  /**
   * Fills the list of saved sessions.
   * @param {string} selected The name to select.
   */
  #showSaved(selected) {
    const names = this.store.names();
    element("saved-row").hidden = names.length === 0;
    element("saved").replaceChildren(new Option("New session", ""), ...names.map((name) => new Option(name)));
    element("saved").value = selected;
  }

  /**
   * Shows the settings of a file in the form.
   * @param {string} text The text of the file.
   */
  #load(text) {
    this.#problem("");
    this.form.load(text);
    this.#showCommand();
  }

  /** Saves the settings of the form in the browser. */
  #save() {
    if (!this.form.form.reportValidity()) return;
    const name = prompt("Name of the session:", element("saved").value || this.form.fields.host.value.trim())?.trim();
    if (!name) return;
    this.store.set(name, this.form.text());
    this.#showSaved(name);
  }

  /**
   * Opens a `.ws` file of the user.
   * @param {HTMLInputElement} input The element with the file.
   */
  async #openFile(input) {
    const [file] = input.files;
    input.value = "";
    if (!file) return;
    const bytes = new Uint8Array(await file.arrayBuffer());
    const problem = this.emulator.profileProblem(bytes);
    if (problem) {
      this.#problem(problem);
      return;
    }
    element("saved").value = "";
    this.#load(bytes);
  }

  /** Gives the settings of the form to the user as a `.ws` file. */
  #exportFile() {
    if (!this.form.form.reportValidity()) return;
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([this.form.text()]));
    link.download = `${element("saved").value || this.form.fields.host.value.trim()}.ws`;
    link.click();
    URL.revokeObjectURL(link.href);
  }
}

element("version").textContent = `Version ${VERSION}`;
element("source").href = `https://github.com/OpenPCOMM/PCOMM/tree/web-v${VERSION}`;
new App(await loadEmulator());
document.body.classList.add("ready");
