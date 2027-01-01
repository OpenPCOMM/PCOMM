// SPDX-License-Identifier: AGPL-3.0-only
// PCSSRP32.DLL: requests to servers of the host.
#include "../sdk/uuccprb.h"
#include "openpcomm/srpi.h"
#include "windows_hllapi.h"

using namespace openpcomm;

namespace {

/// Look for an error in the lengths and the addresses of a request.
/// @return The code of the error, or UERERROK.
long check(const UERCPRB& request) {
  constexpr unsigned kLongest = 32763;  // For the parameters.
  const auto can_read = [](const char* data, unsigned size) { return size == 0 || !IsBadReadPtr(data, size); };
  const auto can_write = [](char* data, unsigned size) { return size == 0 || !IsBadWritePtr(data, size); };
  return request.uerqparml > kLongest                        ? UERERRT1QPLEN
         : request.uerrparml > kLongest                      ? UERERRT1RPLEN
         : !can_read(request.uerserver, 8)                   ? UERERRT1SERV
         : !can_read(request.uerqparmad, request.uerqparml)  ? UERERRT1QPAD
         : !can_read(request.uerqdataad, request.uerqdatal)  ? UERERRT1QDAD
         : !can_write(request.uerrparmad, request.uerrparml) ? UERERRT1RPAD
         : !can_write(request.uerrdataad, request.uerrdatal) ? UERERRT1RDAD
                                                             : UERERROK;
}

}  // namespace

void WINAPI init_send_req_parms(UERCPRB* request) {
  if (request != nullptr) {
    *request = {};
  }
}

long WINAPI send_request(UERCPRB* request) {
  if (request == nullptr || IsBadWritePtr(request, sizeof *request)) {
    return UERERRT1INVCPRB;
  }
  request->uerretcode = check(*request);
  if (request->uerretcode == UERERROK) {
    OnWindows<ApiTransport> transport;
    ApiClient client(transport, client_number(kControlClient));
    request->uerretcode = static_cast<long>(route_srpi(client, std::string_view(request->uerserver, 8)));
  }
  return request->uerretcode;
}
