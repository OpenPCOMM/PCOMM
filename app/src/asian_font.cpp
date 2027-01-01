// SPDX-License-Identifier: AGPL-3.0-only
#include "asian_font.h"

namespace openpcomm {

BYTE asian_charset(int code_page) {
  switch (code_page) {
    case 930: case 939: case 1390: case 1399: return SHIFTJIS_CHARSET;
    case 933: case 1364: return HANGUL_CHARSET;
    case 935: case 1388: return GB2312_CHARSET;
    case 937: return CHINESEBIG5_CHARSET;
    default: break;
  }
  switch (::GetACP()) {
    case 936: return GB2312_CHARSET;
    case 949: return HANGUL_CHARSET;
    case 950: return CHINESEBIG5_CHARSET;
    default: return SHIFTJIS_CHARSET;
  }
}

}  // namespace openpcomm
