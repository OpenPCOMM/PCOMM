// SPDX-License-Identifier: AGPL-3.0-only
// The errors of the user at a 5250 keyboard.
#pragma once

#include <string_view>

namespace openpcomm::operator_error {

// The numbers are the codes that the error line shows.
inline constexpr int kDeviceField = 4, kProtected = 5, kMandatoryEnter = 7, kLettersOnly = 8, kNumericOnly = 9,
                     kSignedDigitsOnly = 10, kSignPosition = 11, kNoSpace = 12, kMandatoryFill = 14, kCheckDigit = 15,
                     kMinusNotValid = 16, kFieldNotFull = 17, kFieldExitRequired = 18, kNoDuplicate = 19,
                     kFieldExitFirst = 20, kMustEnterData = 21, kDigitsOnly = 24, kLastNotDigit = 26, kUnknownCharacter = 29,
                     kNoSelection = 37, kWrongSet = 60, kChoiceNotAvailable = 84;

/// Return the text for the error line.
constexpr std::string_view text(int code) {
  switch (code) {
    case kDeviceField: return "Only a pen or a card reader can fill this field.";
    case kProtected: return "You cannot type here. Move the cursor to an input field.";
    case kMandatoryEnter: return "This field needs data before you continue.";
    case kLettersOnly: return "This field accepts only letters.";
    case kNumericOnly: return "This field accepts only numbers and the characters + - , .";
    case kDigitsOnly: return "This field accepts only the digits 0 to 9.";
    case kSignedDigitsOnly: return "Type digits. For the sign, use Field Plus or Field Minus.";
    case kSignPosition: return "This position is for the sign. Use Field Plus or Field Minus.";
    case kNoSpace: return "The field has no space for one more character.";
    case kMandatoryFill: return "Fill this field fully, or clear it.";
    case kCheckDigit: return "The number is not correct. Its check digit does not agree.";
    case kMinusNotValid: return "Field Minus is only for number fields.";
    case kFieldNotFull: return "Fill this field fully before you leave it.";
    case kFieldExitRequired: return "The field is full. Press Field Exit.";
    case kNoDuplicate: return "This field does not accept the Dup key or the Field Mark key.";
    case kFieldExitFirst: return "Press Field Exit before you send the data.";
    case kMustEnterData: return "Type data in this field. It cannot stay empty.";
    case kLastNotDigit: return "The last position must have a digit for a negative number.";
    case kUnknownCharacter: return "The host does not have this character.";
    case kWrongSet: return "The field does not accept this type of character.";
    case kNoSelection: return "You cannot select anything at this position.";
    case kChoiceNotAvailable: return "This choice is not available.";
    default: return "The key is not correct here.";
  }
}

}  // namespace openpcomm::operator_error
