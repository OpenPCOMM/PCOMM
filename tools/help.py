#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Make and check the help pages of the program.

    tools/help.py check       Find errors in the pages.
    tools/help.py build OUT   Write the pages as a C++ source file.

Each file help/NAME.md is a page. help/index.txt has the names in the order of
the list in the help window. A page for a dialog has its constant in the first
line. The text between back quotes must be a text of that dialog, a command of
the menus (`File > Open`) or the name of a menu.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
RESOURCES = ROOT / "app/res/openpcomm.rc"
# The dialogs without a page: the help window itself.
NO_PAGE = {"IDD_HELP"}
# The largest length of a literal for all compilers.
LONGEST = 2000


def plain(text):
    """Return a text of the resources without its marks: the letter for the
    keyboard, the colon, the dots and the arrows."""
    text = text.split("\\t")[0].replace("\\n", " ").replace("&", "")
    return re.sub(r"(\.\.\.|:)$", "", text.strip(" <>")).strip()


def read_resources():
    """Return the texts of each dialog, and the paths of all menu commands."""
    dialogs, menus, path, current = {}, set(), [], None
    for line in RESOURCES.read_text(encoding="utf-8").splitlines():
        if match := re.match(r"(IDD_\w+) DIALOG", line):
            current = dialogs.setdefault(match[1], set())
        elif re.match(r"STRINGTABLE|\w+ MENU", line):
            current = None
        if current is not None:
            if text := re.search(r'^\s+\w+ "((?:[^"]|"")*)"', line):
                current.add(plain(text[1]))
        elif match := re.match(r'\s+(POPUP|MENUITEM) "([^"]*)"', line):
            menus.add(" > ".join([item for _, item in path] + [plain(match[2])]))
            if match[1] == "POPUP":
                path.append((len(line) - len(line.lstrip()), plain(match[2])))
        elif path and re.match(r"\s+(END|})", line) and len(line) - len(line.lstrip()) == path[-1][0]:
            path.pop()
    return dialogs, menus


class Page:
    """One page of the help."""

    def __init__(self, name):
        """Read the file help/NAME.md."""
        self.name = name
        text = (ROOT / "help" / f"{name}.md").read_text(encoding="utf-8")
        match = re.match(r"<!-- dialog: (\w+) -->\n+", text)
        self.dialog = match[1] if match else None
        title, self.body = text[match.end() if match else 0:].split("\n", 1)
        self.title = title.removeprefix("# ")

    def errors(self, dialogs, menus):
        """Return the texts between back quotes that the program does not have."""
        # A page without a dialog can tell about all dialogs.
        texts = dialogs.get(self.dialog) or set().union(*dialogs.values())
        return [f"{self.name}: {word}" for word in re.findall(r"`([^`]+)`", self.body)
                if word not in menus and not any(text.startswith(word) for text in texts | {"Help", "Find"})]

    def text(self):
        """Return the text for the help window, which has no fonts."""
        out = re.sub(r"^## (.*)$", lambda match: match[1].upper(), self.body.strip(), flags=re.M)
        return out.replace("`", "")


def pages():
    """Return all pages in the order of the list."""
    return [Page(name) for name in (ROOT / "help/index.txt").read_text().split()]


def check():
    """Return the errors of all pages."""
    dialogs, menus = read_resources()
    all_pages = pages()
    out = [error for page in all_pages for error in page.errors(dialogs, menus)]
    wanted, found = set(dialogs) - NO_PAGE, [page.dialog for page in all_pages if page.dialog]
    out += [f"{dialog} has no page" for dialog in sorted(wanted - set(found))]
    out += [f"{dialog} is not a dialog, or has two pages" for dialog in found
            if dialog not in wanted or found.count(dialog) > 1]
    files = {path.stem for path in (ROOT / "help").glob("*.md")} - {"README"}
    out += [f"{name} is not in index.txt" for name in sorted(files - {page.name for page in all_pages})]
    return out


def literal(text):
    """Return a text as C++ literals."""
    escaped = text.replace("\\", "\\\\").replace('"', '\\"')
    parts = [line + "\\r\\n" for line in escaped.split("\n")]
    if any(len(part) > LONGEST for part in parts):
        sys.exit("A paragraph is too long.")
    return "\n     ".join(f'"{part}"' for part in parts)


def build(path):
    """Write the source file with all pages."""
    items = "".join(f'    {{"{page.name}", {page.dialog or 0}, "{page.title}",\n     {literal(page.text())}}},\n' for page in pages())
    path.write_text(f'''// Made by tools/help.py from the files in help.
#include "help.h"
#include "resource.h"

namespace openpcomm {{

const std::vector<HelpPage>& help_pages() {{
  static const std::vector<HelpPage> out{{
{items}  }};
  return out;
}}

}}  // namespace openpcomm
''', encoding="utf-8")


def main():
    """Do the command of the user."""
    if sys.argv[1:] == ["check"]:
        errors = check()
        print("\n".join(errors) or f"{len(pages())} pages are good.")
        sys.exit(bool(errors))
    if len(sys.argv) == 3 and sys.argv[1] == "build":
        build(pathlib.Path(sys.argv[2]))
        return
    sys.exit(__doc__)


if __name__ == "__main__":
    main()
