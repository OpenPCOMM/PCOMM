// SPDX-License-Identifier: AGPL-3.0-only
// Tests the parts of the page that do not need a browser.
import assert from "node:assert/strict";
import { test } from "node:test";

import { GatewaySocket, gatewayUrl } from "../page/gateway_socket.js";
import { compareInput, findKey } from "../page/keyboard.js";
import { ProfileStore } from "../page/profile_store.js";
import { canvasPixels, inhibitText } from "../page/screen_view.js";

/**
 * Makes a key event.
 * @param {string} code The code of the key.
 * @param {object} others Other properties of the event.
 * @returns {object} The event.
 */
const press = (code, others = {}) => ({ code, key: code, ...others });

test("keys have the functions of the session type", () => {
  assert.equal(findKey(press("F3"), false), "Pf3");
  assert.equal(findKey(press("F3", { shiftKey: true }), false), "Pf15");
  assert.equal(findKey(press("F9", { ctrlKey: true }), false), "CursorSelect");
  assert.equal(findKey(press("PageUp"), false), "Pf7");
  assert.equal(findKey(press("PageUp"), true), "RollDown");
  assert.equal(findKey(press("ControlRight"), false), "NewLine");
  assert.equal(findKey(press("ControlRight"), true), "FieldExit");
  assert.equal(findKey(press("NumpadAdd", { key: "+" }), false), undefined);
  assert.equal(findKey(press("NumpadAdd", { key: "+" }), true), "FieldPlus");
  assert.equal(findKey(press("NumpadEnter", { key: "Enter" }), true), "FieldExit");
});

test("keys on the number pad without Num Lock have a function", () => {
  assert.equal(findKey(press("Numpad8", { key: "ArrowUp" }), false), "Up");
  assert.equal(findKey(press("NumpadEnter", { key: "Enter" }), false), "Enter");
});

test("AltGr and the Command key are for the browser", () => {
  assert.equal(findKey(press("F1", { metaKey: true }), false), undefined);
  assert.equal(findKey(press("F1", { getModifierState: (name) => name === "AltGraph" }), false), undefined);
});

test("compareInput() finds the changed characters", () => {
  assert.deepEqual(compareInput("\u00a0", "\u00a0ab"), { erase: 0, insert: "ab" });
  assert.deepEqual(compareInput("\u00a0ab", "\u00a0xy"), { erase: 2, insert: "xy" });
  assert.deepEqual(compareInput("\u00a0", ""), { erase: 1, insert: "" });
});

test("gatewayUrl() protects special characters", () => {
  assert.equal(gatewayUrl("127.0.0.1:8023", "a&port=1", 23), "ws://127.0.0.1:8023/connect?host=a%26port%3D1&port=23");
});

test("the store keeps sessions, and damaged data gives none", () => {
  const data = new Map();
  const store = new ProfileStore({ getItem: (key) => data.get(key) ?? null, setItem: (key, value) => data.set(key, value) });
  store.set("b", "2");
  store.set("a", "1");
  assert.deepEqual(store.names(), ["a", "b"]);
  store.delete("a");
  assert.deepEqual([store.get("a"), store.get("b")], ["", "2"]);
  data.set([...data.keys()][0], "{");
  assert.deepEqual(store.names(), []);
});

test("an operator error shows its number", () => {
  assert.equal(inhibitText({ inhibit: "OperatorError", errorCode: 5 }), "Error 5");
  assert.equal(inhibitText({ inhibit: "", errorCode: 0 }), "");
});

test("the pixels of graphics have the colors of the profile", () => {
  const pixels = canvasPixels(Uint32Array.of(1, 0x2000000, 0x2000001, 0x1000203), 0xffeedd, [0, 0x4060ff]);
  assert.deepEqual([...pixels], [0x40, 0x60, 0xff, 0xff, 0xff, 0xee, 0xdd, 0xff, 0, 0, 0, 0, 0, 2, 3, 0xff]);
});

test("events of an old socket have no effect", (context) => {
  const sockets = [];
  class FakeWebSocket extends EventTarget {
    constructor() {
      super();
      sockets.push(this);
    }
    close() {}
  }
  const original = globalThis.WebSocket;
  context.after(() => { globalThis.WebSocket = original; });
  globalThis.WebSocket = FakeWebSocket;
  const events = [];
  const socket = new GatewaySocket("ws://127.0.0.1", {
    onOpen: (secure) => events.push(["open", secure]),
    onData: () => events.push(["data"]),
    onClose: (cause, unreachable) => events.push(["close", unreachable]),
  });
  /** Sends an event to a socket. */
  const send = (target, name, values = {}) => target.dispatchEvent(Object.assign(new Event(name), values));
  socket.open();
  socket.open();
  send(sockets[0], "close", { reason: "" });
  assert.deepEqual(events, []);
  send(sockets[1], "open");
  send(sockets[1], "message", { data: '{"secure":true}' });
  send(sockets[1], "close", { reason: "" });
  assert.deepEqual(events, [["open", true], ["close", false]]);
  socket.open();
  send(sockets[2], "close", { reason: "" });
  assert.deepEqual(events.at(-1), ["close", true]);
});
