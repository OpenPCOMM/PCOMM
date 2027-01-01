// SPDX-License-Identifier: AGPL-3.0-only
// Writes the description of the automation objects to the standard output:
//   script-idl > app/res/automation.idl
#include <iostream>

#include "openpcomm/script.h"

int main() { std::cout << openpcomm::make_idl(); }
