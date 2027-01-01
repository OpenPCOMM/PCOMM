# Scripts

A script is a macro in a programming language. Use a script if a macro must
make decisions or read the screen.

You can use two languages:

- **Lua** is part of the program. It operates on each computer. A Lua script
  cannot read your files or start programs.
- **VBScript** operates your old scripts, only on Windows. It is a part of
  Windows, but new versions have it only as an option. Microsoft will remove
  it. Use Lua for new scripts.

Because a VBScript can change files and start programs, the program asks you
before it plays one. Play only scripts that you know.

## Write a script

1. Select `Assist > Macro Setup`, then press `New`.
2. Write a name, and select the language.
3. Write the script, then press `Save`.

`Insert` adds a key, a text or a macro to the script.

Play a script in the same way as a [macro](macros.md). You can also give it to
a key, or play it each time that the session connects.

This Lua script signs on and asks for the password:

```lua
local session = autECLSession
session.autECLOIA.WaitForAppAvailable()
session.autECLPS.SendKeys("DEMO[tab]")
session.autECLPS.SendKeys(InputBox("Password?", true) .. "[enter]")
if not session.autECLPS.WaitForString("MENU", 1, 1, 10000) then
  MsgBox("The host did not accept the sign-on.")
end
```

Do not write a password in a script.

[Script details](scripts-details.md) has all the objects.
[Other programs](interfaces.md) can use the same objects.
