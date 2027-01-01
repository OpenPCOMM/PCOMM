#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Collects the texts of the program, and examines the translations.

tools/translations.py update      Write translations/openpcomm.pot, and add
                                  the new texts to each .po file.
tools/translations.py check       Stop with an error if a file is not correct.
tools/translations.py mnemonics   Give each menu item and control of the .po
                                  files a letter for the keyboard.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FOLDER = ROOT / "translations"
LIBRARIES = ("core", "link", "tls", "ftp", "sql", "modem", "script")
LITERAL = r'"(?:[^"\\]|\\.)*"'
LITERALS = rf"{LITERAL}(?:\s*{LITERAL})*"
# Texts that are the same in all languages.
SAME = re.compile(r"OK|OpenPCOMM.{0,4}|P[AF]&?\d|[A-Z&]{2,5}(/[A-Z]+)?|(ISO|UTF|VT|DEC) ?[-\d&]\S*|[XYZ]MODEM.*|\W*")
# Texts that the program puts together. The collector does not find them.
COMPOSED = [
    "Left click", "Right click", "Middle click", "Left double click", "Right double click", "Middle double click",
    "%1, euro", "Keypad %1", "User F%1", "Play the macro %1", "%1 (not in this program)", "Line %1: %2", "%1: %2 rows.",
    "%1: 1 row.", "%1 rows are complete.", "1 row is complete.", "Insert", "Message", "SysReq", "Edit", "Compose", "History",
]


def text_of(literals):
    """Return the text of one or more C++ literals that go together.

    literals: the source, with the quotation marks."""
    parts = re.findall(LITERAL, literals)
    return "".join(part[1:-1] for part in parts).replace('\\"', '"').replace("\\n", "\n").replace("\\t", "\t").replace("\\\\", "\\")


def resource_texts(groups):
    """Yield the texts of the menus, the dialogs and the string table.

    groups: gets a list of the texts for each menu and dialog, because their
            letters for the keyboard must be different."""
    stack = []
    for line in (ROOT / "app/res/openpcomm.rc").read_text().splitlines():
        line = line.split("//")[0] if '"' not in line else line
        word = (line.split() or [""])[0]
        if re.match(r"\w+ (MENU|DIALOG)", line) or word == "POPUP":
            group = []
            groups.append(group)
            if word == "POPUP" and stack:
                found = re.search(LITERAL, line)
                stack[-1].append(text_of(found.group(0)))
                yield text_of(found.group(0))
            pending = group
            continue
        if word == "STRINGTABLE":
            pending = []
        elif word == "BEGIN":
            stack.append(pending)
        elif word == "END":
            stack.pop()
        elif "ID_INDICATOR" in line:
            continue  # The program makes the texts of the status bar.
        elif word not in ("FONT", "STYLE", "LANGUAGE", "VALUE", "BLOCK", "#include") and not word.startswith("//"):
            found = re.search(LITERAL, line)
            if found and (stack or word == "CAPTION"):
                text = text_of(found.group(0))
                if stack:
                    stack[-1].append(text)
                yield text


def chains(source):
    """Yield each text that the source puts together, with %1, %2 and so on in
    the places of the values.

    source: the C++ text."""
    at = 0
    while found := re.compile(LITERALS).search(source, at):
        text, at, places = text_of(found.group(0)), found.end(), 0
        while plus := re.compile(r"\s*\+\s*").match(source, at):
            at = plus.end()
            if more := re.compile(LITERALS).match(source, at):
                text, at = text + text_of(more.group(0)), more.end()
                continue
            places += 1
            text += f"%{places}"
            depth = 0
            while at < len(source) and (depth or source[at] not in ",;?)}" and not source.startswith((" +", "\n", " :"), at)):
                depth += (source[at] in "([{") - (source[at] in ")]}")
                at += 1
        yield text


def library_texts():
    """Yield the messages of the libraries. A message starts with a capital
    letter and ends with a period."""
    for library in LIBRARIES:
        for path in sorted((ROOT / library / "src").rglob("*.cpp")) + sorted((ROOT / library / "include").rglob("*.h")):
            if path.name == "lua.cpp":
                continue
            lines = [line for line in path.read_text().splitlines()
                     if not re.match(r"\s*(//|#|\*|/\*)", line) and "trace" not in line]
            for text in chains("\n".join(lines)):
                text = re.sub(r" ?(%\d)?$", "", text) if re.search(r"\. ?%\d$", text) else text.strip()
                # The value of a number in the style of printf() is a part of
                # the message, too.
                text = re.sub(r"0x%08lX", "%1", text)
                if re.match(r"[A-Z]\w* .*\.$", text) and "%s" not in text and "The Windows program" not in text:
                    yield text


def table_texts():
    """Yield the names in the tables of the libraries and of the program."""
    def find(path, pattern):
        return [text_of(f'"{text}"') for text in re.findall(pattern, (ROOT / path).read_text())]
    yield from find("core/src/action.cpp", r'\{"[^"]+", "((?:[^"\\]|\\.)+)", (?:Key|Command)::\w+, k\w+\}')
    yield from find("core/src/action.cpp", r'"(No function)"')
    yield from find("core/src/keypad.cpp", r'\{"((?:[^"\\]|\\.)+)", (?:Key|Command)::')
    yield from find("core/src/oia.cpp", r'return "([A-Z][^"]+)"')
    yield from find("core/src/print_settings.cpp", r'\{"([A-Z][a-z]+)", \{kInch')
    yield from find("core/src/transfer_settings.cpp", r'\{"(Text|Binary|Append)", \{')
    yield from find("sql/src/data_transfer.cpp", r'step_ = "([^"]+)"')
    yield from find("sql/include/openpcomm/data_transfer.h", r'step_ = "([^"]+)"')
    yield from (text for text in find("app/src/dialogs.cpp", r'\{\d+, "([^"]+)"\}') if not text.endswith(", euro"))


def program_texts():
    """Yield the texts of the functions tr() and the marks N_()."""
    for path in sorted((ROOT / "app/src").glob("*.*")):
        source = path.read_text()
        if path.name not in ("language.h", "language.cpp"):
            for found in re.findall(rf"\b(?:tr|N_)\(\s*({LITERALS})", source):
                yield text_of(found)
            if path.name in ("transfers.cpp", "data_job.cpp", "modem_job.cpp"):
                yield from (text for text in chains(source) if re.match(r"[A-Z]\w* [^%]*\.$", text))


def collect():
    """Return the texts in the order of the source, and the groups of texts
    that need different letters for the keyboard."""
    groups = []
    texts = [*resource_texts(groups), *program_texts(), *table_texts(), *library_texts(), *COMPOSED]
    return [text for text in dict.fromkeys(texts) if not SAME.fullmatch(text)], groups


def quote(text):
    """Return a text in the form of a .po file."""
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t") + '"'


def read(path):
    """Return the texts of a .po file. The header has the empty key."""
    return {text_of(key): text_of(value) for key, value in
            re.findall(rf"^msgid ({LITERALS})\nmsgstr ({LITERALS})", path.read_text(encoding="utf-8"), re.M)}


def write(path, header, texts):
    """Write a .po file.

    header: the lines of the header.
    texts:  the translations, with the English texts as the keys."""
    out = "# SPDX-License-Identifier: AGPL-3.0-only\nmsgid \"\"\nmsgstr \"\"\n"
    out += "".join(quote(line) + "\n" for line in header.splitlines(keepends=True))
    out += "".join(f"\nmsgid {quote(key)}\nmsgstr {quote(value)}\n" for key, value in texts.items())
    path.write_text(out, encoding="utf-8", newline="\n")


def update(texts):
    """Write the template, and give each .po file the same texts."""
    write(FOLDER / "openpcomm.pot", "Content-Type: text/plain; charset=UTF-8\n", dict.fromkeys(texts, ""))
    for path in sorted(FOLDER.glob("*.po")):
        old = read(path)
        write(path, old[""], {text: old.get(text, "") for text in texts})


def problems(english, text):
    """Yield the errors of one translation."""
    if not text:
        yield "has no translation"
        return
    for name, pattern in (("places", r"%\d|%[.\d]*[dfsuc]"), ("parts", r"[\n|]|\(\*\.[^)]*\)"), ("letters", r"&(?=\w)")):
        if sorted(re.findall(pattern, english)) != sorted(re.findall(pattern, text)):
            yield f"has different {name}"
    if english.endswith("...") != text.endswith("...") or english[-1] == ":" and text[-1] not in ":：":
        yield "has a different end"


def check(texts, groups):
    """Return the errors of all files."""
    out = []
    if list(read(FOLDER / "openpcomm.pot"))[1:] != texts:
        out.append("translations/openpcomm.pot is not current. Start tools/translations.py update.")
    for path in sorted(FOLDER.glob("*.po")):
        have = read(path)
        for name in ("Language", "X-Name", "X-Letters", "X-Windows-Language"):
            if f"{name}: " not in have.get("", ""):
                out.append(f"{path.name}: the header has no {name}")
        out += [f"{path.name}: {quote(text)} {item}" for text in texts for item in problems(text, have.get(text, ""))]
        out += [f"{path.name}: {quote(text)} is not in the program" for text in list(have)[1:] if text not in texts]
        for group in groups:
            used = {}
            for text in group:
                for translated, letters in ((have.get(text, text), used),):
                    if (found := re.search(r"&(\w)", translated)) and not same_letter(text, group):
                        letter = found.group(1).upper()
                        if letter in letters and letters[letter] != text:
                            out.append(f"{path.name}: {quote(text)} and {quote(letters[letter])} have the same letter")
                        letters[letter] = text
    return out


def same_letter(text, group):
    """Return true if the English text has its letter two times in a group."""
    letter = re.search(r"&(\w)", text)
    return letter and sum(f"&{letter.group(1)}".upper() in item.upper() for item in dict.fromkeys(group)) > 1


def letters(english, text):
    """Return the positions for the keyboard letter of a translation. The best
    one is first: the English letter, the start of a word, each letter."""
    wanted = re.search(r"&(\w)", english).group(1).upper()
    starts = [found.start() for found in re.finditer(r"\b[a-zA-Z]", text)]
    free = [at for at, letter in enumerate(text) if letter.isascii() and letter.isalnum()]
    return list(dict.fromkeys([at for at in starts if text[at].upper() == wanted] + starts + free))


def mnemonics(texts, groups):
    """Put a letter for the keyboard in each translation that needs one. The
    texts of a menu or a dialog get different letters, if that is possible."""
    near = {}
    for group in groups:
        keys = {text for text in group if "&" in text}
        for key in keys:
            near.setdefault(key, set()).update(keys - {key})
    for path in sorted(FOLDER.glob("*.po")):
        have = read(path)
        keys = [text for text in texts if re.search(r"&\w", text) and have[text]]
        # A text that is the same in all languages has its letter already.
        used = {text: found.group(1).upper() for text in near if (found := re.search(r"&(\w)", have.get(text, text)))}
        new = {}

        def place(text, moving):
            """Find a letter for a text. Move the letters of other new texts
            if that is necessary.

            moving: the texts that must not move now."""
            plain = have[text]
            for at in letters(text, plain):
                letter = plain[at].upper()
                others = [other for other in near.get(text, ()) if used.get(other) == letter]
                if not others:
                    used[text], new[text] = letter, at
                    return True
            for at in letters(text, plain) if len(moving) < 4 else ():
                letter = plain[at].upper()
                others = [other for other in near.get(text, ()) if used.get(other) == letter]
                if len(others) == 1 and others[0] in new and others[0] not in moving:
                    old = dict(new), dict(used)
                    used[text], new[text] = letter, at
                    if place(others[0], moving | {text}):
                        return True
                    new.clear(), used.clear(), new.update(old[0]), used.update(old[1])
            return False

        # The texts with the most neighbors are first.
        for text in sorted((text for text in keys if text not in used or "&" not in have[text]),
                           key=lambda key: (-len(near.get(key, ())), key)):
            used.pop(text, None)
            if not letters(text, have[text]) or path.stem == "ja" or not place(text, {text}):
                # A text without a free Latin letter gets one at its end.
                english = re.search(r"&(\w)", text).group(1).upper()
                end = re.search(r"(\.\.\.|[:：])?$", have[text]).start()
                have[text] = f"{have[text][:end]}(&{english}){have[text][end:]}"
                used[text] = english
        for text, at in new.items():
            have[text] = have[text][:at] + "&" + have[text][at:]
        write(path, have[""], {text: have[text] for text in have if text})


def main():
    """Do the command of the user."""
    texts, groups = collect()
    command = sys.argv[1] if len(sys.argv) == 2 else ""
    if command == "update":
        update(texts)
    elif command == "mnemonics":
        mnemonics(texts, groups)
    elif command == "check":
        errors = check(texts, groups)
        print("\n".join(errors) or f"{len(texts)} texts are good.")
        sys.exit(1 if errors else 0)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
