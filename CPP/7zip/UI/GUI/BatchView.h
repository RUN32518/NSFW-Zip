// NSFW-Zip desktop batch extraction. The dialog owns the board across retry passes.
#pragma once
#include "../../../Common/MyString.h"

class CProgressSync;
namespace NBatch {
void GroupContinuations(const UStringVector &paths,CBoolVector &grouped);
UString ContinuationHint(const UString &path);
class Task;
class Board {
  struct State;
  State *s;
  Board(const Board &);
  Board &operator=(const Board &);
public:
  Board();
  ~Board();
  bool Init(const UStringVector &paths, bool remove);
  bool Included(unsigned i, UInt64 *size = NULL);
  bool PasswordFor(unsigned index, UString &password, UInt32 &cp);
  void ForgetPassword(unsigned index);
  void Merge(unsigned index);
  void Start(unsigned i, UInt64 offset, UInt64 bytes);
  void Record(unsigned i, const Task &task, const UString &reason);
  void Attach(HWND parent, HWND anchor, int unit);
  void Layout(int x, int y, int width, int height);
  void Refresh(CProgressSync &sync);
  bool Finish(CProgressSync &sync);
  bool Click(unsigned id);
  bool ContextMenu(HWND control, LPARAM point);
  void Wait(bool enter);
  UInt64 Sample(UInt64 completed, UInt64 &speed);
  void Completed();
  bool Notify(LPNMHDR hdr);
  bool Retry = false;
  bool HasProblems() const;
  void PrepareRetry();
};

// Nested modal prompts and a manual pause may overlap.
struct Interaction {
  Board *board;
  explicit Interaction(Board *b):board(b) { if (board) board->Wait(true); }
  ~Interaction() { if (board) board->Wait(false); }
};

// A task can leave the extraction loop via multiple continue and return paths.
class Task {
  Board *board;
  unsigned index;
  CProgressSync &sync;
  const UString &errors;
  unsigned offset, firstMessage;
public:
  bool ok = false, skipped = false, retained = false;
  bool passwordSkip = false, singleFile = false;
  UString output;
  Task(Board *b, unsigned i, UInt64 start, UInt64 size, CProgressSync &log, const UString &messages);
  ~Task();
};
}
