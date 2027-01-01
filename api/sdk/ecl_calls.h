/* SPDX-License-Identifier: AGPL-3.0-only
 * INTERFACE-EXCEPTION.md permits its use in a program with another license.
 *
 * The functions of PCSECLVC.DLL. The classes in eclall.hpp use them, and a
 * program uses the classes. These functions are C, thus each compiler can
 * make the classes.
 *
 * Each function with an EclError returns 0, or the number of the error.
 * Positions start with 0, and rows and columns start with 1. A row or a
 * column below 0 starts at the opposite side. Texts have the code page of
 * Windows.
 */
#ifndef OPENPCOMM_ECL_CALLS_H
#define OPENPCOMM_ECL_CALLS_H

#ifdef _WIN32
#define ECL_CALL __cdecl
#else
#define ECL_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct EclLink EclLink;       /* The connection to one session. */
typedef struct EclPicture EclPicture; /* The screen at one time. */
typedef struct EclScreen EclScreen;   /* The description of a screen. */
typedef struct EclWatch EclWatch;     /* A source of events. */

typedef struct EclError {
  int number;
  char text[256];
} EclError;

/* The numbers of some errors. The other ones have only a text. */
enum { ECL_NO_SESSION = 2, ECL_BAD_POSITION = 6, ECL_BAD_PARAMETER = 7, ECL_IN_USE = 8 };

/* The types of sessions. */
enum { ECL_UNKNOWN, ECL_3270_DISPLAY, ECL_3270_PRINTER, ECL_5250_DISPLAY, ECL_5250_PRINTER, ECL_VT };

typedef struct EclSession {
  int type, code_page;
  int started, connected, enabled; /* 0 or 1. */
  unsigned int flags;              /* The bits of the information line. */
} EclSession;

typedef struct EclPictureState {
  int rows, columns, cursor, fields;
} EclPictureState;

typedef struct EclFieldState {
  int start, length, attribute;
  int modified, is_protected, numeric, bright, pen, hidden; /* 0 or 1. */
} EclFieldState;

/* A mark of a screen. A program waits for it, or adds it to a description. */
enum {
  ECL_CURSOR,      /* The row and the column. */
  ECL_TEXT,        /* The text. Row 0 is for each place. */
  ECL_AREA_TEXT,   /* The text in the rectangle from the row and the column to the bottom and the right. */
  ECL_ATTRIBUTE,   /* The code, the mask and the plane, at the row and the column. */
  ECL_SCREEN,      /* The description `screen`. */
  ECL_READY,       /* The keyboard accepts input. */
  ECL_SYSTEM,      /* There is a connection to the host. */
  ECL_APPLICATION, /* The host shows its first screen. */
  ECL_TRANSITION,  /* The cause of the locked keyboard changes. */
  ECL_FIELDS,      /* `row` is the number of fields. Only for a description. */
  ECL_INPUT_FIELDS
};
typedef struct EclMark {
  int kind;
  int row, column, bottom, right;
  const char* text;
  int any_case; /* 1 if `a` and `A` are the same. */
  int code, mask, plane;
  const EclScreen* screen;
} EclMark;

/* The planes. The order is the one of the public manual. */
enum { ECL_TEXT_PLANE = 1, ECL_COLOR_PLANE, ECL_FIELD_PLANE, ECL_EXTENDED_PLANE, ECL_RAW_TEXT_PLANE };

typedef struct EclWindow {
  int flags; /* To change the window, set only the bits of the changes. */
  int x, y, width, height;
  char title[256];
} EclWindow;
enum {
  ECL_SIZE = 0x0001, ECL_MOVE = 0x0002, ECL_VISIBLE = 0x0008, ECL_INVISIBLE = 0x0010, ECL_ACTIVE = 0x0080,
  ECL_INACTIVE = 0x0100, ECL_MINIMIZED = 0x0400, ECL_MAXIMIZED = 0x0800, ECL_RESTORED = 0x1000
};

/* The sources of events. */
enum {
  ECL_WATCH_CONNECTION, /* `value` is 1 if there is a connection to the host. */
  ECL_WATCH_SESSIONS,   /* `value` is the letter, and `first` is 1 if the session started. */
  ECL_WATCH_LINE,       /* The information line changed. */
  ECL_WATCH_SCREEN,     /* `value` is 1 for the user or 2 for the host, and `first` to `last` changed. */
  ECL_WATCH_KEYS,       /* `value` is 1 if `text` is the name of a key. Return 1 to discard the key. */
  ECL_WATCH_MATCH       /* The screen of the description shows. */
};
enum { ECL_EVENT, ECL_ERROR, ECL_STOP };
typedef struct EclEvent {
  int kind; /* ECL_EVENT, ECL_ERROR with the number in `value`, or ECL_STOP. */
  int value, first, last;
  const char* text;
} EclEvent;
typedef int(ECL_CALL* EclCallback)(void* context, const EclEvent* event);

/* The sessions. */
int ECL_CALL eclSessions(char letters[27]); /* Return the number of sessions. */
int ECL_CALL eclStart(const char* parameters, EclError* error);
int ECL_CALL eclStop(char letter, const char* parameters, EclError* error);

/* One session. */
int ECL_CALL eclOpen(char letter, EclLink** link, EclError* error);
void ECL_CALL eclClose(EclLink* link);
void ECL_CALL eclDescribe(EclLink* link, EclSession* session);
int ECL_CALL eclConnect(EclLink* link, int connect, EclError* error);
int ECL_CALL eclPoint(EclLink* link, int position, EclError* error);
int ECL_CALL eclKeys(EclLink* link, const char* keys, EclError* error);
int ECL_CALL eclWrite(EclLink* link, const char* text, int position, EclError* error);
int ECL_CALL eclFill(EclLink* link, const char* text, int position, int length, EclError* error);
/* Wait until a mark is there, or while it is there if `present` is 0. A time
 * below 0 is for no limit. Then wait for the keyboard, if `ready` is 1. */
int ECL_CALL eclWait(EclLink* link, const EclMark* mark, int present, int time, int ready, int* found, EclError* error);
int ECL_CALL eclTransfer(EclLink* link, int send, const char* local, const char* host, const char* options, int* code,
                         EclError* error);
int ECL_CALL eclGetWindow(EclLink* link, EclWindow* window, EclError* error);
int ECL_CALL eclSetWindow(EclLink* link, const EclWindow* window, EclError* error);
int ECL_CALL eclSetTitle(EclLink* link, const char* title, EclError* error);

/* The screen. Two objects can share a picture, and each one drops it. */
int ECL_CALL eclTake(EclLink* link, EclPicture** picture, EclError* error);
EclPicture* ECL_CALL eclShare(EclPicture* picture);
void ECL_CALL eclDrop(EclPicture* picture);
void ECL_CALL eclLook(const EclPicture* picture, EclPictureState* state);
void ECL_CALL eclField(const EclPicture* picture, int index, EclFieldState* field);
/* Return the number of the field that has a position, or -1. */
int ECL_CALL eclFieldAt(const EclPicture* picture, int position);
/* Copy bytes of a plane. After the last position, the first one follows. */
void ECL_CALL eclRead(const EclPicture* picture, int plane, int start, int length, char* out);
/* Return the position of a text, or -1. */
int ECL_CALL eclFind(const EclPicture* picture, const char* text, int start, int back, int any_case);

/* The description of a screen. */
EclScreen* ECL_CALL eclNewScreen(void);
void ECL_CALL eclDeleteScreen(EclScreen* screen);
void ECL_CALL eclClearScreen(EclScreen* screen);
void ECL_CALL eclAddMark(EclScreen* screen, const EclMark* mark);
int ECL_CALL eclMatches(EclLink* link, const EclScreen* screen, int* found, EclError* error);

/* The events. They come from a different thread. The last one is ECL_STOP.
 * The link is a null pointer for ECL_WATCH_SESSIONS. */
int ECL_CALL eclWatch(EclLink* link, int source, const EclScreen* screen, EclCallback callback, void* context,
                      EclWatch** watch, EclError* error);
/* Stop the events and wait for the end of the callback. */
void ECL_CALL eclUnwatch(EclWatch* watch);

#ifdef __cplusplus
}
#endif

#endif
