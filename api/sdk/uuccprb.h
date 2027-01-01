/* SPDX-License-Identifier: AGPL-3.0-only
 * INTERFACE-EXCEPTION.md permits its use in a program with another license.
 *
 * SRPI: a program on this computer asks a server on the host for a service.
 * PCSSRP32.DLL has the functions. Link with pcscal32.lib.
 *
 * In this version, each correct request returns UERERRT1START. Refer to the
 * documentation of the programming interfaces.
 */
#ifndef OPENPCOMM_UUCCPRB_H
#define OPENPCOMM_UUCCPRB_H

#include <windows.h>

/* The return codes of SRPI. */
#define UERERROK 0x00000000
#define UERERRT1START 0x01000402
#define UERERRT1LOAD 0x01000404
#define UERERRT1BUSY 0x01000408
#define UERERRT1VER 0x0100040A
#define UERERRT1EMU 0x0100040C
#define UERERRT1ROUT 0x0100040E
#define UERERRT1COMMR 0x01000410
#define UERERRT1REST 0x01000412
#define UERERRT1INUSE 0x01000414
#define UERERRT1QPLEN 0x01000602
#define UERERRT1RPLEN 0x01000604
#define UERERRT1VERB 0x01000606
#define UERERRT1SERV 0x01000608
#define UERERRT1QPAD 0x0100060C
#define UERERRT1QDAD 0x0100060E
#define UERERRT1RPAD 0x01000610
#define UERERRT1RDAD 0x01000612
#define UERERRT1TOPV 0x01000616
#define UERERRT1INV3270 0x01000622
#define UERERRT1INVCPRB 0x01000624
#define UERERRT1CNCL 0x01000802
#define UERERRT1CONV 0x01000C00
#define UERERRT1ISE 0x01000C02
#define UERERRT1PROT 0x01000C04
#define UERERRT1SYIN 0x01000C06
#define UERERRT3NORES 0x03041D00
#define UERERRT3NOSER 0x03041E00
#define UERERRT3UNSER 0x03041F00
#define UERERRT3TERMS 0x03042200
#define UERERRT3ABNDS 0x03042300

/* The high byte of an error that a router found. */
#define UERERRT1 0x01
#define UERERRT2 0x02
#define UERERRT3 0x03

#pragma pack(push, 1)
/* A request and its reply. */
typedef struct {
  /* What the program gives. */
  char *uerserver;           /* The name of the server: 8 characters with blanks at the end. */
  unsigned short uerfunct;   /* The function of the server. */
  unsigned short uerqparml;  /* The request parameters. */
  char *uerqparmad;
  unsigned short uerqdatal;  /* The request data. */
  char *uerqdataad;
  unsigned short uerrparml;  /* The buffer for the reply parameters. */
  char *uerrparmad;
  unsigned short uerrdatal;  /* The buffer for the reply data. */
  char *uerrdataad;
  /* What the program gets. */
  long uerretcode;           /* The code of SRPI. */
  long uerservrc;            /* The code of the server. */
  unsigned short uerrepldplen;
  unsigned short uerreplddlen;
} UERCPRB;
#pragma pack(pop)

#ifdef __cplusplus
extern "C" {
#endif

/* Set the usual values: no data and the function 0. */
void WINAPI init_send_req_parms(UERCPRB *request);
/* Send a request and wait for the reply. Returns the same code as
 * uerretcode. */
long WINAPI send_request(UERCPRB *request);

#ifdef __cplusplus
}
#endif

#endif
