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
// Whether words that were just sent are now among what a window lists, and no longer in one of its fields.
bool landed(const QString &words, const QString &listing);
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
