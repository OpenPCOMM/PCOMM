# The help of the program

Each file is one page of the help window. `index.txt` has the order of the
pages.

- Write short sentences. The help window has only plain text, thus a page can
  have headings, paragraphs and lists, but no tables or links.
- Write the names of menus, fields and buttons between back quotes. `File > Open`
  is the path of a menu command.
- A page for a dialog has the constant of the dialog in its first line. Each
  dialog needs a page.

`python3 tools/help.py check` compares the pages with the program.
