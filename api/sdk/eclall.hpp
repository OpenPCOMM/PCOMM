// SPDX-License-Identifier: AGPL-3.0-only
// INTERFACE-EXCEPTION.md permits its use in a program with another license.
//
// The Host Access Class Library: C++ classes for a program that uses the
// sessions. The names of the classes and of their functions are from the
// public manual.
//
// Link with pcseclvc.lib, which uses PCSECLVC.DLL. The classes are only in
// this file, thus each C++ compiler from C++98 can make them.
//
// Positions, rows and columns start with 1. A function that cannot do its
// work throws an ECLErr.
#ifndef OPENPCOMM_ECLALL_HPP
#define OPENPCOMM_ECLALL_HPP

#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
// The types of Windows for the tests on other systems.
typedef int BOOL;
typedef unsigned int ULONG;
typedef unsigned char BYTE;
#define TRUE 1
#define FALSE 0
#define INFINITE 0xffffffff
#endif

#include "ecl_calls.h"

// Do a function of the DLL. Its last argument is `&error`.
#define OPENPCOMM_ECL(call) \
  do {                      \
    EclError error;         \
    if ((call) != 0) {      \
      throw ECLErr(error);  \
    }                       \
  } while (0)

class ECLConnection;
class ECLConnMgr;
class ECLField;
class ECLFieldList;
class ECLOIA;
class ECLPS;

// ---------------------------------------------------------------------------
// The base class

enum {
  HOSTTYPE_UNKNOWN = ECL_UNKNOWN,
  HOSTTYPE_3270DISPLAY = ECL_3270_DISPLAY,
  HOSTTYPE_3270PRINTER = ECL_3270_PRINTER,
  HOSTTYPE_5250DISPLAY = ECL_5250_DISPLAY,
  HOSTTYPE_5250PRINTER = ECL_5250_PRINTER,
  HOSTTYPE_VT = ECL_VT,
  HOSTTYPE_PC
};
enum { TYPE_MAXSTRLEN = 21 };

/// Functions that do not need a session.
class ECLBase {
 public:
  /// Return the version of the public manual for these classes, times 100.
  static int GetVersion() { return 430; }
  static char ConvertHandle2ShortName(long handle) { return static_cast<char>(handle); }
  static long ConvertShortName2Handle(char name) { return name >= 'a' && name <= 'z' ? name - 'a' + 'A' : name; }
  /// Write the name of a type of session.
  /// @param type  A HOSTTYPE value.
  /// @param out   Gets TYPE_MAXSTRLEN characters or less.
  static void ConvertTypeToString(int type, char* out) {
    static const char* const names[] = {"UNKNOWN",      "3270 DISPLAY",   "3270 PRINTER", "5250 DISPLAY",
                                        "5250 PRINTER", "ASCII TERMINAL", "PC SESSION"};
    strcpy(out, names[type >= 0 && type <= HOSTTYPE_PC ? type : 0]);
  }
  /// Change a position to a row and a column.
  /// @param columns  The number of columns of the screen.
  static void ConvertPos(ULONG position, ULONG* row, ULONG* column, ULONG columns) {
    *row = (position - 1) / columns + 1;
    *column = (position - 1) % columns + 1;
  }
};

/// An error. The functions throw it.
class ECLErr : public ECLBase {
 public:
  explicit ECLErr(const EclError& error) : error_(error) {}
  /// Return the number. Refer to errorids.hpp.
  int GetMsgNumber() const { return error_.number; }
  int GetReasonCode() const { return 0; }
  const char* GetMsgText() const { return error_.text; }

  /// Make an error with a text.
  static ECLErr Make(int number, const char* text) {
    EclError error;
    error.number = number;
    strcpy(error.text, text);
    return ECLErr(error);
  }

 private:
  EclError error_;
};

// ---------------------------------------------------------------------------
// The classes for events. A program makes its own classes from them.

class ECLEvent : public ECLBase {};
class ECLListener : public ECLBase {
 public:
  virtual ~ECLListener() {}
};

/// The base of the classes that get events.
class ECLNotify : public ECLBase {
 public:
  virtual ~ECLNotify() {}

 protected:
  /// Show an error to the user.
  static void Show(const ECLErr& error) {
#ifdef _WIN32
    MessageBoxA(NULL, error.GetMsgText(), "OpenPCOMM", MB_OK | MB_ICONERROR);
#else
    fprintf(stderr, "%s\n", error.GetMsgText());
#endif
  }
};

/// Gets an event when a session connects to the host or disconnects.
class ECLCommNotify : public ECLNotify {
 public:
  virtual void NotifyEvent(ECLConnection* connection, BOOL connected) = 0;
  virtual void NotifyError(ECLConnection*, ECLErr error) { Show(error); }
  virtual void NotifyStop(ECLConnection*, int) {}
};

/// Gets an event when a session starts or stops.
class ECLStartNotify : public ECLNotify {
 public:
  virtual void NotifyEvent(ECLConnMgr* manager, long handle, BOOL started) = 0;
  virtual void NotifyError(ECLConnMgr*, long, ECLErr error) { Show(error); }
  virtual void NotifyStop(ECLConnMgr*, int) {}
};

/// Gets an event for each key of the user.
class ECLKeyNotify : public ECLNotify {
 public:
  /// @param type  "A" for a character, or "M" for the name of a key.
  /// @param key   The character, or for example "[enter]".
  /// @return 1 to discard the key, or 0 to use it.
  virtual int NotifyEvent(ECLPS* space, const char type[2], const char* const key) = 0;
  virtual void NotifyError(ECLPS*, ECLErr error) { Show(error); }
  virtual void NotifyStop(ECLPS*, int) {}
};

/// Gets an event when the information line changes.
class ECLOIANotify : public ECLNotify {
 public:
  virtual void NotifyEvent(ECLOIA* line) = 0;
  virtual void NotifyError(ECLOIA*, ECLErr error) { Show(error); }
  virtual void NotifyStop(ECLOIA*, int) {}
};

/// Gets an event when the screen changes.
class ECLPSNotify : public ECLNotify {
 public:
  virtual void NotifyEvent(ECLPS* space) = 0;
  virtual void NotifyError(ECLPS*, ECLErr error) { Show(error); }
  virtual void NotifyStop(ECLPS*, int) {}
};

enum { USER_EVENTS = 1, HOST_EVENTS = 2, ALL_EVENTS = 3 };

/// The part of the screen that changed.
class ECLPSEvent : public ECLEvent {
 public:
  ECLPSEvent(ECLPS* space, int type, ULONG start, ULONG end, ULONG columns)
      : space_(space), type_(type), start_(start), end_(end), columns_(columns) {}
  ECLPS* GetPS() { return space_; }
  /// Return USER_EVENTS or HOST_EVENTS.
  int GetType() { return type_; }
  ULONG GetStart() { return start_; }
  ULONG GetEnd() { return end_; }
  ULONG GetStartRow() { return (start_ - 1) / columns_ + 1; }
  ULONG GetStartCol() { return (start_ - 1) % columns_ + 1; }
  ULONG GetEndRow() { return (end_ - 1) / columns_ + 1; }
  ULONG GetEndCol() { return (end_ - 1) % columns_ + 1; }

 private:
  ECLPS* space_;
  int type_;
  ULONG start_, end_, columns_;
};

/// Gets an event with the part of the screen that changed.
class ECLPSListener : public ECLListener {
 public:
  virtual void NotifyEvent(ECLPSEvent* event) = 0;
  virtual void NotifyError(ECLPS* space, ECLErr error) = 0;
  virtual void NotifyStop(ECLPS* space, int reason) = 0;
};

class ECLScreenDesc;
/// Gets an event when a screen shows that the program described.
class ECLRecoNotify : public ECLNotify {
 public:
  virtual void NotifyEvent(ECLPS* space, ECLScreenDesc* screen) = 0;
  virtual void NotifyError(ECLPS*, ECLScreenDesc*, ECLErr error) { Show(error); }
  virtual void NotifyStop(ECLPS*, ECLScreenDesc*) {}
};

/// The connection of one object for events to its source. The events come
/// from a different thread.
/// @tparam Source  The class that has the events, for example ECLPS.
/// @tparam Notify  The class that gets them.
/// @tparam Send    Has the static functions Event, Error and Stop.
template <class Source, class Notify, class Send>
class OpenPcommWatch {
 public:
  OpenPcommWatch(Source* source, Notify* notify) : source_(source), notify_(notify), watch_(NULL) {}
  ~OpenPcommWatch() { eclUnwatch(watch_); }

  /// Start the events.
  /// @param kind  An ECL_WATCH value.
  void Start(EclLink* link, int kind, const EclScreen* screen = NULL) {
    OPENPCOMM_ECL(eclWatch(link, kind, screen, &Call, this, &watch_, &error));
  }
  Source* GetSource() const { return source_; }
  Notify* GetNotify() const { return notify_; }

 private:
  OpenPcommWatch(const OpenPcommWatch&);
  OpenPcommWatch& operator=(const OpenPcommWatch&);

  static int ECL_CALL Call(void* context, const EclEvent* event) {
    OpenPcommWatch* const self = static_cast<OpenPcommWatch*>(context);
    if (event->kind == ECL_EVENT) {
      return Send::Event(self->source_, self->notify_, *event);
    }
    if (event->kind == ECL_ERROR) {
      Send::Error(self->source_, self->notify_, ECLErr::Make(event->value, event->text));
    } else {
      Send::Stop(self->source_, self->notify_);
    }
    return 0;
  }

  Source* source_;
  Notify* notify_;
  EclWatch* watch_;
};

/// The events of one type that an object sends.
/// @tparam Watch  A class of OpenPcommWatch.
template <class Watch, class Source, class Notify>
class OpenPcommWatches {
 public:
  ~OpenPcommWatches() {
    while (!items_.empty()) {
      RemoveAt(items_.size() - 1);
    }
  }
  /// Add an object that gets the events.
  /// @param one  True if there can be only one.
  void Add(Source* source, Notify* notify, EclLink* link, int kind, bool one) {
    if (one && !items_.empty()) {
      throw ECLErr::Make(ECL_IN_USE, "A different object gets these events.");
    }
    Watch* const watch = new Watch(source, notify);
    try {
      watch->Start(link, kind);
    } catch (...) {
      delete watch;
      throw;
    }
    items_.push_back(watch);
  }
  /// Remove an object. If it is not there, the function does nothing.
  void Remove(Notify* notify) {
    for (size_t i = items_.size(); i-- > 0;) {
      if (items_[i]->GetNotify() == notify) {
        RemoveAt(i);
      }
    }
  }

 private:
  void RemoveAt(size_t index) {
    // The last event can use this list.
    Watch* const watch = items_[index];
    items_.erase(items_.begin() + static_cast<long>(index));
    delete watch;
  }

  std::vector<Watch*> items_;
};

// ---------------------------------------------------------------------------
// The connection to one session

/// A session. It is the base of the classes that use one session.
class ECLConnection : public ECLBase {
 public:
  /// @param name  The letter of the session.
  ECLConnection(char name) { Open(name); }
  /// @param handle  A number from GetHandle().
  ECLConnection(long handle) { Open(ConvertHandle2ShortName(handle)); }
  virtual ~ECLConnection() {
    delete communication_;
    eclClose(link_);
  }

  char GetName() { return name_; }
  long GetHandle() { return ConvertShortName2Handle(name_); }
  /// Return a HOSTTYPE value.
  int GetConnType() { return Describe().type; }
  unsigned int GetCodePage() { return static_cast<unsigned int>(Describe().code_page); }
  BOOL IsStarted() { return Describe().started; }
  BOOL IsCommStarted() { return Describe().connected; }
  BOOL IsAPIEnabled() { return Describe().enabled; }
  BOOL IsReady() {
    const EclSession now = Describe();
    return now.started && now.connected && now.enabled;
  }
  BOOL IsDBCSHost() {
    const unsigned int page = GetCodePage();
    return page == 930 || page == 933 || page == 935 || page == 937 || page == 939 || page == 1364 || page == 1371 ||
           page == 1388 || page == 1390 || page == 1399;
  }
  void StartCommunication() { OPENPCOMM_ECL(eclConnect(link_, 1, &error)); }
  void StopCommunication() { OPENPCOMM_ECL(eclConnect(link_, 0, &error)); }

  /// Start the events of the connection to the host.
  /// @param initial  TRUE to send one event now, with the state.
  void RegisterCommEvent(ECLCommNotify* notify, BOOL initial = TRUE) {
    if (communication_ == NULL) {
      communication_ = new Communications;
    }
    communication_->Add(this, notify, link_, ECL_WATCH_CONNECTION, true);
    if (initial) {
      notify->NotifyEvent(this, IsCommStarted());
    }
  }
  void UnregisterCommEvent(ECLCommNotify* notify) {
    if (communication_ != NULL) {
      communication_->Remove(notify);
    }
  }

  /// Return the handle for the functions of the DLL.
  EclLink* GetLink() { return link_; }

 protected:
  EclSession Describe() {
    EclSession out;
    eclDescribe(link_, &out);
    return out;
  }

  /// Return a time for the DLL. INFINITE becomes a number below 0.
  static int TimeOf(long time) { return static_cast<ULONG>(time) == INFINITE ? -1 : static_cast<int>(time); }

  /// Make a mark for a place.
  static EclMark MarkAt(int kind, int row = 0, int column = 0) {
    EclMark out;
    memset(&out, 0, sizeof out);
    out.kind = kind;
    out.row = row;
    out.column = column;
    return out;
  }
  /// Wait for a mark, or while it is there.
  /// @param present  True to wait for it.
  /// @param ready    TRUE to wait then until the keyboard accepts input.
  /// @return FALSE if the time ended.
  BOOL Wait(const EclMark& mark, bool present, long time, BOOL ready) {
    int found = 0;
    OPENPCOMM_ECL(eclWait(link_, &mark, present, TimeOf(time), ready, &found, &error));
    return found;
  }

  EclLink* link_;

 private:
  struct SendCommunication {
    static int Event(ECLConnection* source, ECLCommNotify* notify, const EclEvent& event) {
      notify->NotifyEvent(source, event.value);
      return 0;
    }
    static void Error(ECLConnection* source, ECLCommNotify* notify, const ECLErr& error) { notify->NotifyError(source, error); }
    static void Stop(ECLConnection* source, ECLCommNotify* notify) { notify->NotifyStop(source, 0); }
  };
  typedef OpenPcommWatch<ECLConnection, ECLCommNotify, SendCommunication> Communication;
  typedef OpenPcommWatches<Communication, ECLConnection, ECLCommNotify> Communications;

  ECLConnection(const ECLConnection&);
  ECLConnection& operator=(const ECLConnection&);

  void Open(char name) {
    link_ = NULL;
    communication_ = NULL;
    name_ = static_cast<char>(ConvertShortName2Handle(name));
    OPENPCOMM_ECL(eclOpen(name_, &link_, &error));
  }

  char name_;
  Communications* communication_;
};

/// The sessions at the time of the last Refresh().
class ECLConnList : public ECLBase {
 public:
  ECLConnList() { Refresh(); }
  ~ECLConnList() { Clear(); }

  void Refresh() {
    char letters[27];
    Clear();
    const int count = eclSessions(letters);
    for (int i = 0; i < count; ++i) {
      try {
        items_.push_back(new ECLConnection(letters[i]));
      } catch (const ECLErr&) {
        // The session stopped after the program got the list.
      }
    }
  }
  ULONG GetCount() { return static_cast<ULONG>(items_.size()); }
  ECLConnection* GetFirstConnection() { return GetNextConnection(NULL); }
  /// Return the session after a different one, or the first one for NULL.
  ECLConnection* GetNextConnection(ECLConnection* previous) {
    size_t next = 0;
    while (previous != NULL && next < items_.size() && items_[next++] != previous) {
    }
    return next < items_.size() ? items_[next] : NULL;
  }
  ECLConnection* FindConnection(long handle) {
    for (size_t i = 0; i < items_.size(); ++i) {
      if (items_[i]->GetHandle() == handle) {
        return items_[i];
      }
    }
    return NULL;
  }
  ECLConnection* FindConnection(char name) { return FindConnection(ConvertShortName2Handle(name)); }

 private:
  ECLConnList(const ECLConnList&);
  ECLConnList& operator=(const ECLConnList&);

  void Clear() {
    for (size_t i = 0; i < items_.size(); ++i) {
      delete items_[i];
    }
    items_.clear();
  }

  std::vector<ECLConnection*> items_;
};

/// Starts and stops sessions.
class ECLConnMgr : public ECLBase {
 public:
  ECLConnMgr() {}

  ECLConnList* GetConnList() { return &list_; }
  /// Start a session.
  /// @param parameters  For example `PROFILE="a b.ws" CONNNAME=E WINSTATE=MIN`.
  void StartConnection(const char* parameters) { OPENPCOMM_ECL(eclStart(parameters, &error)); }
  /// Stop a session.
  /// @param parameters  For example `SAVEPROFILE=NO`.
  void StopConnection(long handle, const char* parameters = "") {
    OPENPCOMM_ECL(eclStop(ConvertHandle2ShortName(handle), parameters, &error));
  }
  void RegisterStartEvent(ECLStartNotify* notify) { starts_.Add(this, notify, NULL, ECL_WATCH_SESSIONS, true); }
  void UnregisterStartEvent(ECLStartNotify* notify) { starts_.Remove(notify); }

 private:
  struct SendStart {
    static int Event(ECLConnMgr* source, ECLStartNotify* notify, const EclEvent& event) {
      notify->NotifyEvent(source, event.value, event.first);
      return 0;
    }
    static void Error(ECLConnMgr* source, ECLStartNotify* notify, const ECLErr& error) { notify->NotifyError(source, 0, error); }
    static void Stop(ECLConnMgr* source, ECLStartNotify* notify) { notify->NotifyStop(source, 0); }
  };

  ECLConnMgr(const ECLConnMgr&);
  ECLConnMgr& operator=(const ECLConnMgr&);

  ECLConnList list_;
  OpenPcommWatches<OpenPcommWatch<ECLConnMgr, ECLStartNotify, SendStart>, ECLConnMgr, ECLStartNotify> starts_;
};

// ---------------------------------------------------------------------------
// The fields

/// The data of a position that a function returns.
enum PS_PLANE {
  TextPlane = ECL_TEXT_PLANE,
  ColorPlane = ECL_COLOR_PLANE,
  FieldPlane = ECL_FIELD_PLANE,
  ExtendedFieldPlane = ECL_EXTENDED_PLANE,
  ExfieldPlane = ExtendedFieldPlane,
  RawTextPlane = ECL_RAW_TEXT_PLANE,
  DBCSPlane,
  GridPlane,
  AllPlanes
};
enum PS_DIR { SrchForward, SrchBackward };
/// The fields that a program wants from a list.
enum PS_FIELDS { GetAllFields, GetModified, GetUnmodified, GetProtected, GetUnprotected };

/// One field. A copy has the data of the field, but cannot change it.
class ECLField : public ECLBase {
 public:
  ECLField() : link_(NULL), picture_(NULL), columns_(1), size_(1) { memset(&data_, 0, sizeof data_); }
  ECLField(const ECLField& other) : ECLBase(other), link_(NULL), picture_(NULL) { Copy(other); }
  /// @param link   The session.
  /// @param index  The number of the field in the picture.
  ECLField(EclLink* link, EclPicture* picture, int index) : link_(link), picture_(eclShare(picture)) {
    EclPictureState state;
    eclLook(picture, &state);
    columns_ = static_cast<ULONG>(state.columns);
    size_ = columns_ * static_cast<ULONG>(state.rows);
    eclField(picture, index, &data_);
  }
  ~ECLField() { eclDrop(picture_); }

  /// A field of a list gets only the text of the other field.
  ECLField& operator=(const ECLField& other) {
    if (this != &other) {
      if (link_ != NULL) {
        SetText(other.Text().c_str());
      } else {
        Copy(other);
      }
    }
    return *this;
  }
  ECLField& operator=(const char* text) { return SetText(text), *this; }
  ECLField& operator=(long number) {
    char text[24];
    sprintf(text, "%ld", number);
    return SetText(text), *this;
  }
  ECLField& operator=(int number) { return *this = static_cast<long>(number); }

  ULONG GetStart() const { return static_cast<ULONG>(data_.start) + 1; }
  void GetStart(ULONG* row, ULONG* column) const { ConvertPos(GetStart(), row, column, columns_); }
  ULONG GetStartRow() const { return (GetStart() - 1) / columns_ + 1; }
  ULONG GetStartCol() const { return (GetStart() - 1) % columns_ + 1; }
  /// Return the last position. A field can continue at the top of the screen.
  ULONG GetEnd() const { return (GetStart() - 1 + (GetLength() > 0 ? GetLength() - 1 : 0)) % size_ + 1; }
  void GetEnd(ULONG* row, ULONG* column) const { ConvertPos(GetEnd(), row, column, columns_); }
  ULONG GetEndRow() const { return (GetEnd() - 1) / columns_ + 1; }
  ULONG GetEndCol() const { return (GetEnd() - 1) % columns_ + 1; }
  ULONG GetLength() const { return static_cast<ULONG>(data_.length); }

  /// Copy the data of the field. A zero byte follows the text.
  /// @return The number of bytes, without the zero byte.
  ULONG GetScreen(char* out, ULONG size, PS_PLANE plane = TextPlane) const {
    const ULONG room = plane == TextPlane && size > 0 ? size - 1 : size;
    const ULONG length = plane == FieldPlane || picture_ == NULL ? 0 : GetLength() < room ? GetLength() : room;
    if (length > 0) {
      eclRead(picture_, plane, data_.start, static_cast<int>(length), out);
    }
    if (plane == TextPlane && size > 0) {
      out[length] = '\0';
    }
    return length;
  }
  ULONG GetText(char* out, ULONG size) const { return GetScreen(out, size); }
  /// Write a text into the field and erase the remaining part.
  void SetText(const char* text) {
    if (link_ == NULL) {
      throw ECLErr::Make(ECL_BAD_PARAMETER, "This is a copy of a field. A program cannot change it.");
    }
    OPENPCOMM_ECL(eclFill(link_, text, data_.start, data_.length, &error));
  }

  BOOL IsModified() const { return data_.modified; }
  BOOL IsProtected() const { return data_.is_protected; }
  BOOL IsNumeric() const { return data_.numeric; }
  BOOL IsHighIntensity() const { return data_.bright; }
  BOOL IsPenDetectable() const { return data_.pen; }
  BOOL IsDisplay() const { return !data_.hidden; }
  unsigned char GetAttribute() const { return static_cast<unsigned char>(data_.attribute); }

 private:
  void Copy(const ECLField& other) {
    EclPicture* const old = picture_;
    picture_ = eclShare(other.picture_);
    eclDrop(old);
    data_ = other.data_;
    columns_ = other.columns_;
    size_ = other.size_;
  }
  std::string Text() const {
    std::vector<char> out(GetLength() + 1);
    GetScreen(&out[0], static_cast<ULONG>(out.size()));
    return &out[0];
  }

  EclLink* link_;  // A null pointer for a copy.
  EclPicture* picture_;
  EclFieldState data_;
  ULONG columns_, size_;
};

/// The fields at the time of the last Refresh().
class ECLFieldList : public ECLBase {
 public:
  /// Make an empty list. ECLPS does this.
  explicit ECLFieldList(EclLink* link) : link_(link), picture_(NULL) {}
  ~ECLFieldList() { Clear(); }

  /// Read the fields. They have all planes.
  void Refresh(PS_PLANE = TextPlane) {
    Clear();
    OPENPCOMM_ECL(eclTake(link_, &picture_, &error));
    EclPictureState state;
    eclLook(picture_, &state);
    columns_ = static_cast<ULONG>(state.columns);
    for (int i = 0; i < state.fields; ++i) {
      items_.push_back(new ECLField(link_, picture_, i));
    }
  }
  ULONG GetFieldCount() { return static_cast<ULONG>(items_.size()); }
  ECLField* GetFirstField(PS_FIELDS wanted = GetAllFields) { return GetNextField(NULL, wanted); }
  /// Return the field after a different one, or the first one for NULL.
  ECLField* GetNextField(ECLField* previous, PS_FIELDS wanted = GetAllFields) {
    size_t next = 0;
    while (previous != NULL && next < items_.size() && items_[next++] != previous) {
    }
    while (next < items_.size() && !IsWanted(*items_[next], wanted)) {
      ++next;
    }
    return next < items_.size() ? items_[next] : NULL;
  }
  /// Find the field that has a position.
  ECLField* FindField(ULONG position) {
    const int index = picture_ == NULL || position == 0 ? -1 : eclFieldAt(picture_, static_cast<int>(position - 1));
    return index < 0 || index >= static_cast<int>(items_.size()) ? NULL : items_[static_cast<size_t>(index)];
  }
  ECLField* FindField(ULONG row, ULONG column) { return FindField((row - 1) * columns_ + column); }
  /// Find the field where a text starts.
  ECLField* FindField(const char* text, PS_DIR direction = SrchForward) { return Find(text, -1, direction); }
  ECLField* FindField(const char* text, ULONG position, PS_DIR direction = SrchForward) {
    return Find(text, static_cast<int>(position) - 1, direction);
  }
  ECLField* FindField(const char* text, ULONG row, ULONG column, PS_DIR direction = SrchForward) {
    return FindField(text, (row - 1) * columns_ + column, direction);
  }

 private:
  ECLFieldList(const ECLFieldList&);
  ECLFieldList& operator=(const ECLFieldList&);

  static bool IsWanted(const ECLField& field, PS_FIELDS wanted) {
    switch (wanted) {
      case GetModified: return field.IsModified() != 0;
      case GetUnmodified: return field.IsModified() == 0;
      case GetProtected: return field.IsProtected() != 0;
      case GetUnprotected: return field.IsProtected() == 0;
      default: return true;
    }
  }
  /// @param start  The first position from 0, or -1 for the end of the screen
  ///               where the search starts.
  ECLField* Find(const char* text, int start, PS_DIR direction) {
    if (picture_ == NULL) {
      return NULL;
    }
    const bool back = direction == SrchBackward;
    const int found = eclFind(picture_, text, start >= 0 ? start : back ? 0x7fff : 0, back, 0);
    return found < 0 ? NULL : FindField(static_cast<ULONG>(found) + 1);
  }
  void Clear() {
    for (size_t i = 0; i < items_.size(); ++i) {
      delete items_[i];
    }
    items_.clear();
    eclDrop(picture_);
    picture_ = NULL;
  }

  EclLink* link_;
  EclPicture* picture_;
  ULONG columns_;
  std::vector<ECLField*> items_;
};

// ---------------------------------------------------------------------------
// The description of a screen

enum OIAStatus { DONTCARE, NOTINHIBITED };

/// The marks of a screen. All of them must be there.
class ECLScreenDesc : public ECLBase {
 public:
  ECLScreenDesc() : screen_(eclNewScreen()) {}
  ~ECLScreenDesc() { eclDeleteScreen(screen_); }

  void AddAttrib(BYTE code, int row, int column, PS_PLANE plane) {
    EclMark mark = Mark(ECL_ATTRIBUTE, row, column);
    mark.code = code;
    mark.plane = plane;
    eclAddMark(screen_, &mark);
  }
  void AddCursorPos(int row, int column) { Add(Mark(ECL_CURSOR, row, column)); }
  void AddNumFields(int count) { Add(Mark(ECL_FIELDS, count)); }
  void AddNumInputFields(int count) { Add(Mark(ECL_INPUT_FIELDS, count)); }
  void AddOIAInhibitStatus(OIAStatus status) { Add(Mark(ECL_READY, status == NOTINHIBITED)); }
  /// Add a text. Row 0 is for each place. A row or a column below 0 starts at
  /// the opposite side.
  void AddString(const char* text, int row = 0, int column = 0, BOOL caseSensitive = TRUE) {
    EclMark mark = Mark(ECL_TEXT, row, column);
    mark.text = text;
    mark.any_case = !caseSensitive;
    Add(mark);
  }
  /// Add a text in a rectangle.
  void AddStringInRect(const char* text, int top = 1, int left = 1, int bottom = 0x7fff, int right = 0x7fff,
                       BOOL caseSensitive = TRUE) {
    EclMark mark = Mark(ECL_AREA_TEXT, top, left);
    mark.bottom = bottom;
    mark.right = right;
    mark.text = text;
    mark.any_case = !caseSensitive;
    Add(mark);
  }
  void Clear() { eclClearScreen(screen_); }

  const EclScreen* GetScreen() const { return screen_; }

 private:
  ECLScreenDesc(const ECLScreenDesc&);
  ECLScreenDesc& operator=(const ECLScreenDesc&);

  static EclMark Mark(int kind, int row, int column = 0) {
    EclMark out;
    memset(&out, 0, sizeof out);
    out.kind = kind;
    out.row = row;
    out.column = column;
    return out;
  }
  void Add(const EclMark& mark) { eclAddMark(screen_, &mark); }

  EclScreen* screen_;
};

// ---------------------------------------------------------------------------
// The screen

/// The screen and the keyboard of a session.
class ECLPS : public ECLConnection {
 public:
  ECLPS(char name) : ECLConnection(name), fields_(link_) {}
  ECLPS(long handle) : ECLConnection(handle), fields_(link_) {}

  ULONG GetSize() { return GetSizeRows() * GetSizeCols(); }
  void GetSize(ULONG* rows, ULONG* columns) {
    const EclPictureState now = State();
    *rows = static_cast<ULONG>(now.rows);
    *columns = static_cast<ULONG>(now.columns);
  }
  ULONG GetSizeRows() { return static_cast<ULONG>(State().rows); }
  ULONG GetSizeCols() { return static_cast<ULONG>(State().columns); }

  ULONG GetCursorPos() { return static_cast<ULONG>(State().cursor) + 1; }
  void GetCursorPos(ULONG* row, ULONG* column) {
    const EclPictureState now = State();
    ConvertPos(static_cast<ULONG>(now.cursor) + 1, row, column, static_cast<ULONG>(now.columns));
  }
  ULONG GetCursorPosRow() { return ConvertPosToRow(GetCursorPos()); }
  ULONG GetCursorPosCol() { return ConvertPosToCol(GetCursorPos()); }
  void SetCursorPos(ULONG position) { OPENPCOMM_ECL(eclPoint(link_, static_cast<int>(position) - 1, &error)); }
  void SetCursorPos(ULONG row, ULONG column) { SetCursorPos(Place(row, column)); }

  /// Do keys.
  /// @param keys  A text with the names of keys, for example `user[tab]`.
  void SendKeys(const char* keys) { OPENPCOMM_ECL(eclKeys(link_, keys, &error)); }
  void SendKeys(const char* keys, ULONG position) {
    SetCursorPos(position);
    SendKeys(keys);
  }
  void SendKeys(const char* keys, ULONG row, ULONG column) { SendKeys(keys, Place(row, column)); }

  /// Write a text into fields. The cursor stays.
  void SetText(const char* text) { SetText(text, GetCursorPos()); }
  void SetText(const char* text, ULONG position) {
    OPENPCOMM_ECL(eclWrite(link_, text, static_cast<int>(position) - 1, &error));
  }
  void SetText(const char* text, ULONG row, ULONG column) { SetText(text, Place(row, column)); }

  /// Find a text.
  /// @param anyCase  TRUE if `a` and `A` are the same.
  /// @return The position, or 0.
  ULONG SearchText(const char* const text, PS_DIR direction = SrchForward, BOOL anyCase = FALSE) {
    return SearchText(text, direction == SrchForward ? 1 : 0x7fff, direction, anyCase);
  }
  ULONG SearchText(const char* const text, ULONG position, PS_DIR direction = SrchForward, BOOL anyCase = FALSE) {
    const Picture now(link_);
    return static_cast<ULONG>(eclFind(now.Get(), text, static_cast<int>(position) - 1, direction == SrchBackward, anyCase) + 1);
  }
  ULONG SearchText(const char* const text, ULONG row, ULONG column, PS_DIR direction = SrchForward, BOOL anyCase = FALSE) {
    return SearchText(text, Place(row, column), direction, anyCase);
  }

  /// Copy the data of the screen. A zero byte follows the text.
  /// @return The number of bytes, without the zero byte.
  ULONG GetScreen(char* out, ULONG size, PS_PLANE plane = TextPlane) { return GetScreen(out, size, 1, GetSize(), plane); }
  ULONG GetScreen(char* out, ULONG size, ULONG position, ULONG length, PS_PLANE plane = TextPlane) {
    const Picture now(link_);
    if (position == 0 || position > now.Size() || length > now.Size() - position + 1) {
      throw BadPlace();
    }
    const bool ends = plane == TextPlane;
    if (size == 0) {
      return 0;
    }
    const ULONG room = ends ? size - 1 : size;
    const ULONG count = length < room ? length : room;
    eclRead(now.Get(), plane, static_cast<int>(position) - 1, static_cast<int>(count), out);
    if (ends) {
      out[count] = '\0';
    }
    return count;
  }
  ULONG GetScreen(char* out, ULONG size, ULONG row, ULONG column, ULONG length, PS_PLANE plane = TextPlane) {
    return GetScreen(out, size, Place(row, column), length, plane);
  }

  /// Copy the data of the rectangle between two corners.
  /// @return The number of bytes, or 0 if there is not sufficient space.
  ULONG GetScreenRect(char* out, ULONG size, ULONG start, ULONG end, PS_PLANE plane = TextPlane) {
    const ULONG columns = GetSizeCols();
    if (start == 0 || end == 0) {
      throw BadPlace();
    }
    return GetScreenRect(out, size, (start - 1) / columns + 1, (start - 1) % columns + 1, (end - 1) / columns + 1,
                         (end - 1) % columns + 1, plane);
  }
  ULONG GetScreenRect(char* out, ULONG size, ULONG startRow, ULONG startColumn, ULONG endRow, ULONG endColumn,
                      PS_PLANE plane = TextPlane) {
    const Picture now(link_);
    const ULONG top = startRow < endRow ? startRow : endRow, bottom = startRow < endRow ? endRow : startRow;
    const ULONG left = startColumn < endColumn ? startColumn : endColumn;
    const ULONG right = startColumn < endColumn ? endColumn : startColumn;
    if (top == 0 || left == 0 || bottom > static_cast<ULONG>(now.State().rows) || right > static_cast<ULONG>(now.State().columns)) {
      throw BadPlace();
    }
    const ULONG width = right - left + 1, count = width * (bottom - top + 1);
    if (count > size) {
      return 0;
    }
    for (ULONG row = top; row <= bottom; ++row) {
      const ULONG first = (row - 1) * static_cast<ULONG>(now.State().columns) + left - 1;
      eclRead(now.Get(), plane, static_cast<int>(first), static_cast<int>(width), out + (row - top) * width);
    }
    return count;
  }

  void ConvertPosToRowCol(ULONG position, ULONG* row, ULONG* column) { ConvertPos(position, row, column, GetSizeCols()); }
  ULONG ConvertRowColToPos(ULONG row, ULONG column) { return (row - 1) * GetSizeCols() + column; }
  ULONG ConvertPosToRow(ULONG position) { return (position - 1) / GetSizeCols() + 1; }
  ULONG ConvertPosToCol(ULONG position) { return (position - 1) % GetSizeCols() + 1; }

  ECLFieldList* GetFieldList() { return &fields_; }

  /// Wait for the cursor at a place.
  /// @param time   The longest time in milliseconds.
  /// @param ready  TRUE to wait then until the keyboard accepts input.
  /// @return FALSE if the time ended.
  BOOL WaitForCursor(int row, int column, long time = INFINITE, BOOL ready = TRUE) {
    return Wait(MarkAt(ECL_CURSOR, row, column), true, time, ready);
  }
  BOOL WaitWhileCursor(int row, int column, long time = INFINITE, BOOL ready = TRUE) {
    return Wait(MarkAt(ECL_CURSOR, row, column), false, time, ready);
  }
  /// Wait for a text. Row 0 is for each place.
  BOOL WaitForString(const char* text, int row = 0, int column = 0, long time = INFINITE, BOOL ready = TRUE,
                     BOOL caseSensitive = TRUE) {
    return Wait(TextMark(ECL_TEXT, text, row, column, caseSensitive), true, time, ready);
  }
  BOOL WaitWhileString(const char* text, int row = 0, int column = 0, long time = INFINITE, BOOL ready = TRUE,
                       BOOL caseSensitive = TRUE) {
    return Wait(TextMark(ECL_TEXT, text, row, column, caseSensitive), false, time, ready);
  }
  BOOL WaitForStringInRect(const char* text, int top, int left, int bottom, int right, long time = INFINITE,
                           BOOL ready = TRUE, BOOL caseSensitive = TRUE) {
    return Wait(AreaMark(text, top, left, bottom, right, caseSensitive), true, time, ready);
  }
  BOOL WaitWhileStringInRect(const char* text, int top, int left, int bottom, int right, long time = INFINITE,
                             BOOL ready = TRUE, BOOL caseSensitive = TRUE) {
    return Wait(AreaMark(text, top, left, bottom, right, caseSensitive), false, time, ready);
  }
  /// Wait for a byte of a plane.
  /// @param mask  The bits to look at.
  BOOL WaitForAttrib(int row, int column, unsigned char code, unsigned char mask = 0xff, PS_PLANE plane = FieldPlane,
                     long time = INFINITE, BOOL ready = TRUE) {
    return Wait(AttributeMark(row, column, code, mask, plane), true, time, ready);
  }
  BOOL WaitWhileAttrib(int row, int column, unsigned char code, unsigned char mask = 0xff, PS_PLANE plane = FieldPlane,
                       long time = INFINITE, BOOL ready = TRUE) {
    return Wait(AttributeMark(row, column, code, mask, plane), false, time, ready);
  }
  BOOL WaitForScreen(ECLScreenDesc* screen, long time = INFINITE) { return Wait(ScreenMark(screen), true, time, FALSE); }
  BOOL WaitWhileScreen(ECLScreenDesc* screen, long time = INFINITE) { return Wait(ScreenMark(screen), false, time, FALSE); }

  void RegisterKeyEvent(ECLKeyNotify* notify) { keys_.Add(this, notify, link_, ECL_WATCH_KEYS, true); }
  void UnregisterKeyEvent(ECLKeyNotify* notify) { keys_.Remove(notify); }
  void RegisterPSEvent(ECLPSNotify* notify) { changes_.Add(this, notify, link_, ECL_WATCH_SCREEN, false); }
  void UnregisterPSEvent(ECLPSNotify* notify) { changes_.Remove(notify); }
  void RegisterPSEvent(ECLPSListener* listener) { RegisterPSEvent(listener, ALL_EVENTS); }
  /// @param type  USER_EVENTS, HOST_EVENTS or ALL_EVENTS.
  void RegisterPSEvent(ECLPSListener* listener, int type) {
    if ((type & USER_EVENTS) != 0 && (type & HOST_EVENTS) != 0) {
      all_.Add(this, listener, link_, ECL_WATCH_SCREEN, false);
    } else if (type == USER_EVENTS) {
      user_.Add(this, listener, link_, ECL_WATCH_SCREEN, false);
    } else {
      host_.Add(this, listener, link_, ECL_WATCH_SCREEN, false);
    }
  }
  void UnregisterPSEvent(ECLPSListener* listener) {
    all_.Remove(listener);
    user_.Remove(listener);
    host_.Remove(listener);
  }
  void UnregisterPSEvent(ECLPSListener* listener, int type) {
    if (type == USER_EVENTS) {
      user_.Remove(listener);
    } else if (type == HOST_EVENTS) {
      host_.Remove(listener);
    } else {
      all_.Remove(listener);
    }
  }

 private:
  /// The screen at one time.
  class Picture {
   public:
    explicit Picture(EclLink* link) : picture_(NULL) {
      OPENPCOMM_ECL(eclTake(link, &picture_, &error));
      eclLook(picture_, &state_);
    }
    ~Picture() { eclDrop(picture_); }
    const EclPicture* Get() const { return picture_; }
    const EclPictureState& State() const { return state_; }
    ULONG Size() const { return static_cast<ULONG>(state_.rows * state_.columns); }

   private:
    Picture(const Picture&);
    Picture& operator=(const Picture&);

    EclPicture* picture_;
    EclPictureState state_;
  };
  EclPictureState State() { return Picture(link_).State(); }

  static ECLErr BadPlace() { return ECLErr::Make(ECL_BAD_POSITION, "The place is not on the screen."); }
  /// Return the position for a row and a column.
  ULONG Place(ULONG row, ULONG column) {
    const EclPictureState now = State();
    if (row == 0 || column == 0 || row > static_cast<ULONG>(now.rows) || column > static_cast<ULONG>(now.columns)) {
      throw BadPlace();
    }
    return (row - 1) * static_cast<ULONG>(now.columns) + column;
  }

  static EclMark TextMark(int kind, const char* text, int row, int column, BOOL caseSensitive) {
    EclMark out = MarkAt(kind, row, column);
    out.text = text;
    out.any_case = !caseSensitive;
    return out;
  }
  static EclMark AreaMark(const char* text, int top, int left, int bottom, int right, BOOL caseSensitive) {
    EclMark out = TextMark(ECL_AREA_TEXT, text, top, left, caseSensitive);
    out.bottom = bottom;
    out.right = right;
    return out;
  }
  static EclMark AttributeMark(int row, int column, unsigned char code, unsigned char mask, PS_PLANE plane) {
    EclMark out = MarkAt(ECL_ATTRIBUTE, row, column);
    out.code = code;
    out.mask = mask;
    out.plane = plane;
    return out;
  }
  static EclMark ScreenMark(const ECLScreenDesc* screen) {
    EclMark out = MarkAt(ECL_SCREEN);
    out.screen = screen->GetScreen();
    return out;
  }

  // The functions that send the events.
  template <class Notify>
  struct SendEnd {
    static void Error(ECLPS* source, Notify* notify, const ECLErr& error) { notify->NotifyError(source, error); }
    static void Stop(ECLPS* source, Notify* notify) { notify->NotifyStop(source, 0); }
  };
  struct SendKey : SendEnd<ECLKeyNotify> {
    static int Event(ECLPS* source, ECLKeyNotify* notify, const EclEvent& event) {
      return notify->NotifyEvent(source, event.value != 0 ? "M" : "A", event.text);
    }
  };
  struct SendChange : SendEnd<ECLPSNotify> {
    static int Event(ECLPS* source, ECLPSNotify* notify, const EclEvent&) {
      notify->NotifyEvent(source);
      return 0;
    }
  };
  template <int kTypes>
  struct SendPart : SendEnd<ECLPSListener> {
    static int Event(ECLPS* source, ECLPSListener* listener, const EclEvent& event) {
      if ((event.value & kTypes) != 0) {
        ECLPSEvent out(source, event.value, static_cast<ULONG>(event.first) + 1, static_cast<ULONG>(event.last) + 1,
                       source->GetSizeCols());
        listener->NotifyEvent(&out);
      }
      return 0;
    }
  };
  template <int kTypes>
  struct Listeners : OpenPcommWatches<OpenPcommWatch<ECLPS, ECLPSListener, SendPart<kTypes> >, ECLPS, ECLPSListener> {};

  ECLFieldList fields_;
  OpenPcommWatches<OpenPcommWatch<ECLPS, ECLKeyNotify, SendKey>, ECLPS, ECLKeyNotify> keys_;
  OpenPcommWatches<OpenPcommWatch<ECLPS, ECLPSNotify, SendChange>, ECLPS, ECLPSNotify> changes_;
  Listeners<ALL_EVENTS> all_;
  Listeners<USER_EVENTS> user_;
  Listeners<HOST_EVENTS> host_;
};

// ---------------------------------------------------------------------------
// The object that looks for screens

/// Looks for the screens of some sessions.
class ECLScreenReco : public ECLBase {
 public:
  ECLScreenReco() {}
  ~ECLScreenReco() { Remove(NULL, NULL); }

  /// Look also at a session.
  void AddPS(ECLPS* space) {
    spaces_.push_back(space);
    for (size_t i = 0; i < screens_.size(); ++i) {
      Start(space, screens_[i]);
    }
  }
  void RemovePS(ECLPS* space) {
    Remove(space, NULL);
    Erase(spaces_, space);
  }
  /// Look also for a screen. The object gets a copy of the description.
  void RegisterScreen(ECLScreenDesc* screen, ECLRecoNotify* notify) {
    Entry entry;
    entry.screen = screen;
    entry.notify = notify;
    screens_.push_back(entry);
    for (size_t i = 0; i < spaces_.size(); ++i) {
      Start(spaces_[i], entry);
    }
  }
  void UnregisterScreen(ECLScreenDesc* screen) {
    Remove(NULL, screen);
    for (size_t i = screens_.size(); i-- > 0;) {
      if (screens_[i].screen == screen) {
        screens_.erase(screens_.begin() + static_cast<long>(i));
      }
    }
  }
  /// Return TRUE if a session shows a screen now.
  static BOOL IsMatch(ECLPS* space, ECLScreenDesc* screen) {
    int found = 0;
    OPENPCOMM_ECL(eclMatches(space->GetLink(), screen->GetScreen(), &found, &error));
    return found;
  }

 private:
  struct Entry {
    ECLScreenDesc* screen;
    ECLRecoNotify* notify;
  };
  /// One session and one screen.
  struct Pair {
    ECLPS* space;
    ECLScreenDesc* screen;
  };
  struct SendMatch {
    static int Event(Pair* source, ECLRecoNotify* notify, const EclEvent&) {
      notify->NotifyEvent(source->space, source->screen);
      return 0;
    }
    static void Error(Pair* source, ECLRecoNotify* notify, const ECLErr& error) {
      notify->NotifyError(source->space, source->screen, error);
    }
    static void Stop(Pair* source, ECLRecoNotify* notify) { notify->NotifyStop(source->space, source->screen); }
  };
  typedef OpenPcommWatch<Pair, ECLRecoNotify, SendMatch> Watch;

  ECLScreenReco(const ECLScreenReco&);
  ECLScreenReco& operator=(const ECLScreenReco&);

  template <class T>
  static void Erase(std::vector<T>& list, const T& item) {
    for (size_t i = list.size(); i-- > 0;) {
      if (list[i] == item) {
        list.erase(list.begin() + static_cast<long>(i));
      }
    }
  }
  void Start(ECLPS* space, const Entry& entry) {
    Pair* const pair = new Pair;
    pair->space = space;
    pair->screen = entry.screen;
    Watch* const watch = new Watch(pair, entry.notify);
    watches_.push_back(watch);
    watch->Start(space->GetLink(), ECL_WATCH_MATCH, entry.screen->GetScreen());
  }
  /// Stop the events of a session or of a screen. NULL is for all of them.
  void Remove(ECLPS* space, ECLScreenDesc* screen) {
    for (size_t i = watches_.size(); i-- > 0;) {
      Watch* const watch = watches_[i];
      Pair* const pair = watch->GetSource();
      if ((space == NULL || pair->space == space) && (screen == NULL || pair->screen == screen)) {
        watches_.erase(watches_.begin() + static_cast<long>(i));
        delete watch;
        delete pair;
      }
    }
  }

  std::vector<ECLPS*> spaces_;
  std::vector<Entry> screens_;
  std::vector<Watch*> watches_;
};

// ---------------------------------------------------------------------------
// The operator information area

/// The cause of a locked keyboard.
enum INHIBIT_REASON { NotInhibited, SystemWait, CommCheck, ProgCheck, MachCheck, OtherInhibit };

const ULONG OIAFLAG_ALPHANUM = 0x80000000;
const ULONG OIAFLAG_APL = 0x40000000;
const ULONG OIAFLAG_KATAKANA = 0x20000000;
const ULONG OIAFLAG_HIRAGANA = 0x10000000;
const ULONG OIAFLAG_DBCS = 0x08000000;
const ULONG OIAFLAG_UPSHIFT = 0x04000000;
const ULONG OIAFLAG_NUMERIC = 0x02000000;
const ULONG OIAFLAG_CAPSLOCK = 0x01000000;
const ULONG OIAFLAG_INSERT = 0x00800000;
const ULONG OIAFLAG_COMMERR = 0x00400000;
const ULONG OIAFLAG_MSGWAIT = 0x00200000;
const ULONG OIAFLAG_INHIBMASK = 0x0000000f;

/// The information line of a session.
class ECLOIA : public ECLConnection {
 public:
  ECLOIA(char name) : ECLConnection(name) {}
  ECLOIA(long handle) : ECLConnection(handle) {}

  BOOL IsAlphanumeric() { return Has(OIAFLAG_ALPHANUM); }
  BOOL IsAPL() { return Has(OIAFLAG_APL); }
  BOOL IsKatakana() { return Has(OIAFLAG_KATAKANA); }
  BOOL IsHiragana() { return Has(OIAFLAG_HIRAGANA); }
  BOOL IsDBCS() { return Has(OIAFLAG_DBCS); }
  BOOL IsUpperShift() { return Has(OIAFLAG_UPSHIFT); }
  BOOL IsNumeric() { return Has(OIAFLAG_NUMERIC); }
  BOOL IsCapsLock() { return Has(OIAFLAG_CAPSLOCK); }
  BOOL IsInsertMode() { return Has(OIAFLAG_INSERT); }
  BOOL IsCommErrorReminder() { return Has(OIAFLAG_COMMERR); }
  BOOL IsMessageWaiting() { return Has(OIAFLAG_MSGWAIT); }
  INHIBIT_REASON InputInhibited() { return static_cast<INHIBIT_REASON>(GetStatusFlags() & OIAFLAG_INHIBMASK); }
  /// Return all OIAFLAG values and the cause of a locked keyboard.
  ULONG GetStatusFlags() { return Describe().flags; }

  /// Wait until the keyboard accepts input.
  /// @param time  The longest time in milliseconds.
  /// @return FALSE if the time ended.
  BOOL WaitForInputReady(long time = INFINITE) { return Wait(MarkAt(ECL_READY), true, time, FALSE); }
  BOOL WaitForSystemAvailable(long time = INFINITE) { return Wait(MarkAt(ECL_SYSTEM), true, time, FALSE); }
  BOOL WaitForAppAvailable(long time = INFINITE) { return Wait(MarkAt(ECL_APPLICATION), true, time, FALSE); }
  /// Wait until the cause of the locked keyboard changes. The place has no
  /// effect.
  BOOL WaitForTransition(BYTE = 0xff, long time = INFINITE) { return Wait(MarkAt(ECL_TRANSITION), true, time, FALSE); }

  void RegisterOIAEvent(ECLOIANotify* notify) { changes_.Add(this, notify, link_, ECL_WATCH_LINE, false); }
  void UnregisterOIAEvent(ECLOIANotify* notify) { changes_.Remove(notify); }

 private:
  struct SendChange {
    static int Event(ECLOIA* source, ECLOIANotify* notify, const EclEvent&) {
      notify->NotifyEvent(source);
      return 0;
    }
    static void Error(ECLOIA* source, ECLOIANotify* notify, const ECLErr& error) { notify->NotifyError(source, error); }
    static void Stop(ECLOIA* source, ECLOIANotify* notify) { notify->NotifyStop(source, 0); }
  };

  BOOL Has(ULONG flag) { return (GetStatusFlags() & flag) != 0; }

  OpenPcommWatches<OpenPcommWatch<ECLOIA, ECLOIANotify, SendChange>, ECLOIA, ECLOIANotify> changes_;
};

// ---------------------------------------------------------------------------
// The window

/// The window of a session.
class ECLWinMetrics : public ECLConnection {
 public:
  ECLWinMetrics(char name) : ECLConnection(name) {}
  ECLWinMetrics(long handle) : ECLConnection(handle) {}

  /// Return the title. The pointer is good until the next call.
  const char* GetWindowTitle() { return title_ = Get().title, title_.c_str(); }
  /// @param title  The title, or an empty text for the usual one.
  void SetWindowTitle(const char* title) { OPENPCOMM_ECL(eclSetTitle(link_, title, &error)); }

  long GetXpos() { return Get().x; }
  void SetXpos(long x) { Place(ECL_MOVE, x, GetYpos(), 0, 0); }
  long GetYpos() { return Get().y; }
  void SetYpos(long y) { Place(ECL_MOVE, GetXpos(), y, 0, 0); }
  long GetWidth() { return Get().width; }
  void SetWidth(long width) { Place(ECL_SIZE, 0, 0, width, GetHeight()); }
  long GetHeight() { return Get().height; }
  void SetHeight(long height) { Place(ECL_SIZE, 0, 0, GetWidth(), height); }
  void GetWindowRect(long* left, long* top, long* right, long* bottom) {
    const EclWindow now = Get();
    *left = now.x;
    *top = now.y;
    *right = now.x + now.width;
    *bottom = now.y + now.height;
  }
  void SetWindowRect(long left, long top, long right, long bottom) {
    Place(ECL_MOVE | ECL_SIZE, left, top, right - left, bottom - top);
  }

  BOOL IsVisible() { return Has(ECL_VISIBLE); }
  void SetVisible(BOOL on) { Set(on ? ECL_VISIBLE : ECL_INVISIBLE); }
  BOOL Active() { return Has(ECL_ACTIVE); }
  BOOL IsActive() { return Active(); }
  void SetActive(BOOL on) { Set(on ? ECL_ACTIVE : ECL_INACTIVE); }
  BOOL IsMinimized() { return Has(ECL_MINIMIZED); }
  void SetMinimized() { Set(ECL_MINIMIZED); }
  BOOL IsMaximized() { return Has(ECL_MAXIMIZED); }
  void SetMaximized() { Set(ECL_MAXIMIZED); }
  BOOL IsRestored() { return Has(ECL_RESTORED); }
  void SetRestored() { Set(ECL_RESTORED); }

 private:
  EclWindow Get() {
    EclWindow out;
    OPENPCOMM_ECL(eclGetWindow(link_, &out, &error));
    return out;
  }
  BOOL Has(int flag) { return (Get().flags & flag) != 0; }
  void Set(int flags) { Place(flags, 0, 0, 0, 0); }
  /// Change the window.
  /// @param flags  The values to change.
  void Place(int flags, long x, long y, long width, long height) {
    EclWindow next;
    memset(&next, 0, sizeof next);
    next.flags = flags;
    next.x = static_cast<int>(x);
    next.y = static_cast<int>(y);
    next.width = static_cast<int>(width);
    next.height = static_cast<int>(height);
    OPENPCOMM_ECL(eclSetWindow(link_, &next, &error));
  }

  std::string title_;
};

// ---------------------------------------------------------------------------
// The files and the session

/// The file transfer of a session.
class ECLXfer : public ECLConnection {
 public:
  ECLXfer(char name) : ECLConnection(name) {}
  ECLXfer(long handle) : ECLConnection(handle) {}

  /// Move a file and wait for its end.
  /// @param options  The options of the host, for example `(ASCII CRLF`.
  /// @return The code of EHLLAPI. 3 is for a correct transfer.
  int SendFile(const char* local, const char* host, const char* options) { return Transfer(1, local, host, options); }
  int ReceiveFile(const char* local, const char* host, const char* options) { return Transfer(0, local, host, options); }

 private:
  int Transfer(int send, const char* local, const char* host, const char* options) {
    int code = 0;
    OPENPCOMM_ECL(eclTransfer(link_, send, local, host, options, &code, &error));
    return code;
  }
};

/// All objects of one session.
class ECLSession : public ECLConnection {
 public:
  ECLSession(char name) : ECLConnection(name), space_(name), line_(name), files_(name), window_(name) {}
  ECLSession(long handle) : ECLConnection(handle), space_(handle), line_(handle), files_(handle), window_(handle) {}

  ECLPS* GetPS() { return &space_; }
  ECLOIA* GetOIA() { return &line_; }
  ECLXfer* GetXfer() { return &files_; }
  ECLWinMetrics* GetWinMetrics() { return &window_; }

 private:
  ECLPS space_;
  ECLOIA line_;
  ECLXfer files_;
  ECLWinMetrics window_;
};

#undef OPENPCOMM_ECL

#endif
