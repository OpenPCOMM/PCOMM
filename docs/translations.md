# Translations

This document is for translators and programmers. Users read
[Language of the program](languages.md#language-of-the-program).

`translations` has one file for each language, in the `.po` format of gettext. The
English text is the key. A text without a translation stays in English. The build
puts the files in the program.

## Correct a text

1. Find the text in `translations/LANGUAGE.po`, for example `translations/de.po`.
2. Change the line `msgstr`.
3. Do the [check](#check-the-texts).

Obey these rules:

- Write new text. Do not copy text from IBM programs or manuals.
- Keep `%1`, `%2` and so on. The program puts names and numbers there. You can change
  their order.
- Put `&` before the letter for the keyboard. Each letter can be in a menu or a
  dialog one time.
- Keep `...` at the end of a menu item.

## Add a language

1. Copy `translations/openpcomm.pot` to `translations/LANGUAGE.po`.
2. Write the header:

   | Name | Value |
   | --- | --- |
   | `Language` | The code. It is the same as the name of the file |
   | `X-Name` | The name of the language, in the language |
   | `X-Letters` | Some letters that English does not have. The ANSI program hides the language if Windows does not have them |
   | `X-Windows-Language` | The primary language number of Windows |
   | `X-Font`, `X-Charset` | The font and the character set, only if the usual font of Windows does not have the letters |

3. Write the texts.
4. Start `tools/translations.py mnemonics`. It puts `&` in the texts that need it.
5. Do the [check](#check-the-texts).

## Change a text of the program

| Function | Use |
| --- | --- |
| `tr("Text")` | Gives the text in the language of the program |
| `tr("File %1", name)` | Also puts values in the text |
| `N_("Text")` | Marks a text in a table. Call `tr()` when you show it |
| `translated(message)` | Translates a complete message from a library |
| `Dialog` | The base of each dialog. It translates the resource and makes the dialog wider if that is necessary |

`tools/translations.py update` collects the texts from the resources, the program and
the libraries. It adds new texts to each file and removes old ones.

The libraries have no translations. They give complete English messages.
`Translation::message()` compares a message with the texts that have places, the most
exact one first, and translates each sentence.

## Check the texts

    tools/translations.py check
    openpcomm /check-dialogs report.txt

The first command finds missing texts, incorrect places and equal letters. The second
one makes each dialog in each language, and writes the texts that do not fit. An empty
report is good. CI does the two checks.

## Time and size

`core/bench` gives these times on a server processor with 2.1 GHz:

| Work | Time |
| --- | --- |
| Read one language when the program starts | 0.5 ms |
| Find a text | 0.01 us |
| Translate a message with a value | 0.4 us |
| Examine an unknown message with four sentences | 1.7 us |
