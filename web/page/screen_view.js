// SPDX-License-Identifier: AGPL-3.0-only
// Draws the screen of a session as text in the page.

// The numbers of each cell. Refer to WebSession::cells().
const CELL = 5;
const INK = 0x2000000, PAPER = 0x2000001;
const REVERSE = 1, UNDERLINE = 2, BLINK = 4, SEPARATOR = 16, BOLD = 32, ITALIC = 64, WIDE = 128;

// The size of a cell, as parts of the font size. The line-drawing characters
// of the font have this height, so they touch in the next row.
const CHARACTER_WIDTH = 0.54;
const LINE_HEIGHT = 1;

const INHIBIT_TEXT = {
  NotConnected: "Not connected",
  Wait: "Wait",
  System: "System",
  ProtectedField: "Protected field",
  NumericOnly: "Numbers only",
  FieldFull: "Field is full",
  WrongSet: "Not for this field",
  NotSupported: "No function",
  OperatorError: "Error",
};

/**
 * Makes the text for a locked keyboard.
 * @param {{inhibit: string, errorCode: number}} info The state of the session.
 * @returns {string} The text. It is empty if the keyboard is not locked.
 */
export function inhibitText({ inhibit, errorCode }) {
  const text = INHIBIT_TEXT[inhibit] ?? inhibit;
  return inhibit === "OperatorError" && errorCode ? `${text} ${errorCode}` : text;
}

/**
 * Makes the text of the operator information area.
 * @param {object} info The state of the session.
 * @param {number} columns The width of the screen.
 * @returns {string} One row of text.
 */
export function informationText(info, columns) {
  const lock = inhibitText(info);
  const left = [
    info.owner.padEnd(6),
    (lock && `X  ${lock}`).padEnd(23),
    (info.insert ? "Insert" : "").padEnd(8),
    info.messageWaiting ? "Message  " : "",
    info.systemRequest ? "SysReq  " : "",
    info.luName,
  ].join("");
  const position = `${String(info.row).padStart(2, "0")}/${String(info.column).padStart(3, "0")}`;
  return left.slice(0, columns - 8).padEnd(columns - position.length - 1) + position;
}

/**
 * Tells if the font of the page possibly does not have a character. A
 * different font has a different width.
 * @param {number} character The Unicode number.
 * @returns {boolean} True if the character needs its own element.
 */
function needsOwnCell(character) {
  return character > 0x24f && !(character >= 0x2500 && character < 0x2600);
}

/**
 * Makes the style for a color of a cell.
 * @param {number} color The number of a color of the profile, or a value from rgb_color() in screen.h.
 * @returns {string} The value for CSS.
 */
function colorStyle(color) {
  return color < 0x1000000 ? `var(--color-${color})` : `#${(color & 0xffffff).toString(16).padStart(6, "0")}`;
}

/**
 * Changes the graphics of a session to the pixels of a canvas.
 * @param {Uint32Array} pixels The colors. Refer to WebSession::graphics().
 * @param {number} ink The color of the characters, as 0xRRGGBB.
 * @param {number[]} colors The colors of the profile.
 * @returns {Uint8ClampedArray} Red, green, blue and opacity for each pixel.
 */
export function canvasPixels(pixels, ink, colors) {
  const out = new Uint8ClampedArray(pixels.length * 4);
  pixels.forEach((pixel, index) => {
    if (pixel === PAPER) return;
    const color = pixel === INK ? ink : colors[pixel] ?? pixel;
    out.set([color >> 16 & 0xff, color >> 8 & 0xff, color & 0xff, 0xff], index * 4);
  });
  return out;
}

/** Draws the cells, the cursor and the operator information area. */
export class ScreenView {
  #rows = [];
  #columns = 0;
  #colors = [];
  #cursor = document.createElement("div");
  #information = document.createElement("div");

  /**
   * @param {HTMLElement} glass The element that limits the size of the screen.
   * @param {HTMLElement} screen The element for the rows.
   */
  constructor(glass, screen) {
    this.glass = glass;
    this.screen = screen;
    this.#cursor.className = "cursor";
    this.#information.className = "oia";
    new ResizeObserver(() => this.#fit()).observe(glass);
  }

  /**
   * Uses the colors and the cursor of a profile.
   * @param {{colors: number[], cursor: number, cursorBlink: boolean}} profile The settings.
   */
  setAppearance({ colors, cursor, cursorBlink }) {
    this.#colors = colors;
    colors.forEach((color, index) => {
      this.screen.style.setProperty(`--color-${index}`, `#${color.toString(16).padStart(6, "0")}`);
    });
    this.#cursor.dataset.shape = ["underline", "half", "block"][cursor];
    this.#cursor.classList.toggle("steady", !cursorBlink);
  }

  /**
   * Draws the changes of a session.
   * @param {object} session The WebSession object.
   * @param {object} info The result of its function info().
   */
  draw(session, info) {
    const changed = session.update();
    const columns = session.columns();
    if (session.rows() !== this.#rows.length || columns !== this.#columns) this.#resize(session.rows(), columns);
    const cells = session.cells();
    for (const row of changed) this.#rows[row].replaceChildren(...this.#runs(session, cells, row));
    // An Arabic or Hebrew screen can show column 1 at the right.
    this.#cursor.style.left = `${(session.cursor() % columns) * CHARACTER_WIDTH}em`;
    this.#cursor.style.top = `${(info.row - 1) * LINE_HEIGHT}em`;
    this.#information.textContent = informationText(info, columns);
  }

  /**
   * Finds the screen position below the pointer.
   * @param {MouseEvent} event The event.
   * @returns {number} The position. It is always on the screen.
   */
  positionAt(event) {
    const area = this.screen.getBoundingClientRect();
    const limit = (value, maximum) => Math.max(0, Math.min(maximum - 1, Math.floor(value)));
    const row = limit(((event.clientY - area.top) / area.height) * (this.#rows.length + 1), this.#rows.length);
    const column = limit(((event.clientX - area.left) / area.width) * this.#columns, this.#columns);
    return row * this.#columns + column;
  }

  /**
   * Makes the rows for a new screen size.
   * @param {number} rows The number of rows.
   * @param {number} columns The number of columns.
   */
  #resize(rows, columns) {
    this.#columns = columns;
    this.#rows = Array.from({ length: rows }, () => {
      const row = document.createElement("div");
      row.className = "row";
      return row;
    });
    this.screen.replaceChildren(...this.#rows, this.#information, this.#cursor);
    this.#fit();
  }

  /** Selects the largest font that shows the full screen. */
  #fit() {
    if (!this.#columns) return;
    const width = this.#columns * CHARACTER_WIDTH;
    const height = (this.#rows.length + 1) * LINE_HEIGHT;
    const style = getComputedStyle(this.glass);
    const free = (size, first, second) => size - parseFloat(style[first]) - parseFloat(style[second]);
    const size = Math.min(free(this.glass.clientWidth, "paddingLeft", "paddingRight") / width,
      free(this.glass.clientHeight, "paddingTop", "paddingBottom") / height);
    // With full pixels, there are no lines between the rows.
    const pixel = 1 / devicePixelRatio;
    this.screen.style.fontSize = `${Math.max(Math.floor(size / pixel) * pixel, 4)}px`;
    this.screen.style.width = `${width}em`;
  }

  /**
   * Makes the elements of one row. Cells with the same look share one element.
   * @param {object} session The WebSession object.
   * @param {Uint32Array} cells The cells of the screen.
   * @param {number} row The row, from 0.
   * @returns {HTMLElement[]} The elements.
   */
  #runs(session, cells, row) {
    const runs = [];
    const end = (row + 1) * this.#columns * CELL;
    let text = "";
    let start = row * this.#columns * CELL;
    let next = start;
    for (let at = start; at < end; at = next) {
      const character = cells[at] || 0x20;
      text += String.fromCodePoint(character);
      // The cell after a wide character is empty.
      const wide = cells[at + 1] & WIDE;
      next = at + (wide ? 2 * CELL : CELL);
      const same = next < end && !wide && cells[next + 1] === cells[start + 1] && cells[next + 2] === cells[start + 2] &&
        cells[next + 3] === cells[start + 3] && !cells[next + 4] === !cells[start + 4] && !needsOwnCell(character) && !needsOwnCell(cells[next]);
      if (!same) {
        const run = this.#run(text, cells[start + 1], cells[start + 2], cells[start + 3]);
        if (cells[start + 4]) {
          const color = cells[start + (cells[start + 1] & REVERSE ? 3 : 2)];
          run.append(this.#canvas(session.graphics(start / CELL, (next - start) / CELL), color));
        }
        runs.push(run);
        text = "";
        start = next;
      }
    }
    return runs;
  }

  /**
   * Makes the picture behind the characters of cells.
   * @param {{columns: number, rows: number, pixels: Uint32Array}} graphics The pixels.
   * @param {number} foreground The number of the color of the characters.
   * @returns {HTMLCanvasElement} The element.
   */
  #canvas({ columns, rows, pixels }, foreground) {
    const canvas = document.createElement("canvas");
    Object.assign(canvas, { width: columns, height: rows });
    const ink = this.#colors[foreground] ?? foreground;
    canvas.getContext("2d").putImageData(new ImageData(canvasPixels(pixels, ink, this.#colors), columns, rows), 0, 0);
    return canvas;
  }

  /**
   * Makes the element for cells with the same look.
   * @param {string} text The characters.
   * @param {number} look The bits of the look.
   * @param {number} foreground The number of the color.
   * @param {number} background The number of the color.
   * @returns {HTMLElement} The element.
   */
  #run(text, look, foreground, background) {
    const run = document.createElement("span");
    run.textContent = text;
    const [front, back] = look & REVERSE ? [background, foreground] : [foreground, background];
    run.style.color = colorStyle(front);
    if (back !== 0) run.style.backgroundColor = colorStyle(back);
    run.style.width = `${[...text].length * (look & WIDE ? 2 : 1) * CHARACTER_WIDTH}em`;
    if (look & UNDERLINE) run.classList.add("underline");
    if (look & BLINK) run.classList.add("blink");
    if (look & SEPARATOR) run.classList.add("separator");
    if (look & BOLD) run.style.fontWeight = "bold";
    if (look & ITALIC) run.style.fontStyle = "italic";
    return run;
  }
}
