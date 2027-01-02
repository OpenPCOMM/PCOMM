# Lock functions and settings

An administrator can use policies to decide what the users of OpenPCOMM can
change. You can:

- lock functions, for example the file transfer, the copy function or the setup
  of the connection
- permit only secure connections
- refuse other programs that want to control a session
- select the folder of the profiles
- give all profiles the same value for a setting

A locked function stays in the menu, but the user cannot select it.

## Use Group Policy on Windows

1. Install OpenPCOMM with the component `policies`. Refer to
   [Install on Windows](install.md).
2. Copy `openpcomm.admx` and the folder `en-US` from the folder `policies` to
   `C:\Windows\PolicyDefinitions`, or to the central store of your domain.
3. Open the Group Policy editor.
4. Select `Administrative Templates > OpenPCOMM`, and set the policies.
5. Start OpenPCOMM again.

Windows without Group Policy uses the same values in the registry. macOS and
Linux use a file. [Details of the policies](policies-details.md) has all names
and values.
