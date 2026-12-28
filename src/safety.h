#pragma once

#include <QImage>
#include <QString>

// Decides what needs the user's OK. This runs in code, not in the prompt, so
// text on screen that tricks the model still can't make it send, buy or run
// something silently.
namespace Safety {

// A control whose name says it commits to something.
bool riskyLabel(const QString &label);

// A field where Enter only looks something up.
bool searchField(const QString &label);

bool terminal(const QString &windowClass);
bool browser(const QString &windowClass);

// Windows that must never be operated: our own, where the approvals are.
// Where some words are in what a window lists, as hypruse gives it.
struct Places {
    int fields = 0; // boxes to type in that hold them
    int others = 0;
    bool trouble = false; // something there says that a message didn't go, or hasn't yet
};
Places places(const QString &words, const QString &listing);
// Whether words that were just sent have left the box, with one more of them in the chat than there was.
bool landed(const QString &words, const Places &before, const Places &after);
// Where Enter only works out a sum.
bool calculator(const QString &windowClass);
bool ours(const QString &windowClass);

struct Key {
    bool valid = false;
    bool enter = false;    // may send, run or press what has the focus
    bool harmless = false; // only moves about, edits text or opens a tab
    bool search = false;   // moves to a browser's address or find bar
};
Key key(const QString &combo, const QString &windowClass);

// Whether two pictures of a window show something else around a point. Lists move
// while an app loads, and a click must not land on what took the old one's place.
bool changed(const QImage &before, const QImage &now, const QPoint &spot);

} // namespace Safety
