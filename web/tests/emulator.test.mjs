// SPDX-License-Identifier: AGPL-3.0-only
// Tests the WebAssembly build without a browser. First build the
// preset web.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";

const page = new URL("../../build/web/page/", import.meta.url);
const { default: loadEmulator } = await import(new URL("openpcomm.js", page));
const emulator = await loadEmulator({ wasmBinary: readFileSync(new URL("openpcomm.wasm", page)) });

const [IAC, DO, WILL, SB, SE, EOR] = [255, 253, 251, 250, 240, 239];
const [BINARY, TTYPE, EOR_OPTION, SEND] = [0, 24, 25, 1];

/** A socket that keeps the orders and the bytes of the emulator. */
class FakeSocket {
  orders = [];
  sent = [];
  open() { this.orders.push("open"); }
  close() { this.orders.push("close"); }
  send(bytes) { this.sent.push(...bytes); }
}

/**
 * Makes a session with an open connection.
 * @param {string} profile The text of a `.ws` file.
 * @returns {{session: object, socket: FakeSocket}} The session and its socket.
 */
function open(profile) {
  const socket = new FakeSocket();
  const session = new emulator.WebSession(profile, socket);
  session.connect();
  session.onOpen();
  session.run();
  return { session, socket };
}

/**
 * Gives bytes from the host to a session.
 * @param {object} session The session.
 * @param {number[]} bytes The bytes.
 */
function receive(session, bytes) {
  session.onData(Uint8Array.from(bytes));
  session.run();
}

/**
 * Reads the characters of the last picture.
 * @param {object} session The session.
 * @returns {string} All rows as one text.
 */
function text(session) {
  session.update();
  return Array.from(session.cells()).filter((_, index) => index % 5 === 0).map((code) => String.fromCodePoint(code)).join("");
}

const START_3270 = [IAC, DO, TTYPE, IAC, SB, TTYPE, SEND, IAC, SE, IAC, DO, EOR_OPTION, IAC, WILL, EOR_OPTION, IAC, DO, BINARY, IAC, WILL, BINARY];

test("a 3270 session negotiates, shows a field and sends it", () => {
  const { session, socket } = open("[Telnet3270]\r\nHostName=host\r\n");
  receive(session, START_3270);
  assert.ok(String.fromCharCode(...socket.sent).includes("IBM-3278-2") || String.fromCharCode(...socket.sent).includes("IBM-3279-2"));
  socket.sent.length = 0;
  // Erase/Write, "HI", an input field with the cursor, and a protected field.
  receive(session, [0xf5, 0xc3, 0x11, 0x40, 0x40, 0xc8, 0xc9, 0x1d, 0x40, 0x13, 0, 0, 0x1d, 0x60, IAC, EOR]);
  assert.ok(text(session).startsWith("HI"));
  assert.equal(session.info().owner, "TA");
  assert.equal(session.cursor(), 3);
  session.type("a".codePointAt(0));
  assert.equal(session.key("Enter"), true);
  session.run();
  // The AID, the cursor, the address of the field and the character.
  assert.deepEqual(socket.sent, [0x7d, 0x40, 0xc4, 0x11, 0x40, 0xc3, 0x81, IAC, EOR]);
  assert.equal(session.info().inhibit, "Wait");
  session.delete();
});

test("update() gives only the rows that changed", () => {
  const { session } = open("");
  assert.equal(session.update().length, 24);
  receive(session, [0x41]);
  assert.deepEqual(session.update(), [0]);
  assert.deepEqual(session.update(), []);
  session.delete();
});

test("a two-byte character uses two cells", () => {
  const { session } = open("[Telnet3270]\r\nHostName=host\r\n[3270]\r\nHostCodePage=939\r\n");
  receive(session, START_3270);
  receive(session, [0xf5, 0xc3, 0x11, 0x40, 0x40, 0x0e, 0x45, 0x62, 0x0f, 0xc1, IAC, EOR]);
  assert.equal(text(session).slice(0, 5), " \u65e5  A");
  assert.equal(session.cells()[5 + 1] & 128, 128);
  session.delete();
});

test("a 5250 session has a 5250 keyboard", () => {
  const { session } = open("[Communication]\r\nLink=telnet5250\r\nSession=5250\r\n");
  assert.equal(session.info().is5250, true);
  assert.equal(session.key("FieldExit"), true);
  assert.equal(session.key("NoKey"), false);
  session.delete();
});

test("a lost connection gives its cause, and the session tries again", () => {
  const { session, socket } = open("");
  session.onClose("The host ended the connection.");
  session.run();
  const info = session.info();
  assert.deepEqual([info.state, info.wanted, info.error], ["failed", true, "The host ended the connection."]);
  assert.equal(info.inhibit, "NotConnected");
  session.disconnect();
  assert.equal(socket.orders.at(-1), "close");
  session.delete();
});

test("a change of the settings keeps the other lines of the file", () => {
  const before = "[Communication]\r\nLink=telnet3270\r\nSession=3270\r\n[Other]\r\nKey=Value\r\n";
  const settings = { ...emulator.readProfile(before), host: "mainframe.example.com", port: 2323 };
  const after = emulator.writeProfile(before, settings);
  assert.ok(after.includes("Key=Value"));
  const read = emulator.readProfile(after);
  assert.deepEqual([read.host, read.port], ["mainframe.example.com", 2323]);
});

test("a profile that needs TLS has a problem", () => {
  assert.match(emulator.profileProblem("[Telnet3270]\r\nSecurity=Y\r\n"), /TLS/);
  assert.equal(emulator.profileProblem("[Telnet3270]\r\nHostName=host\r\n"), "");
});
