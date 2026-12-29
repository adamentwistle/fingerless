#include "links.h"

#include <QRegularExpression>

namespace Links {

QString linked(const QString &text, const QString &color) {
    // The whole address is on show, so a link can't say one thing and open another. One with a name before an @ looks like it does.
    static const QRegularExpression address("\\bhttps?://[a-z0-9.-]+(?::\\d+)?(?![\\w@:.-])(?:[/?#][^\\s<>\"“”]*)?", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression after("[.,;:!?'’*]+$");
    QString html;
    qsizetype at = 0;
    bool any = false;
    for (auto it = address.globalMatch(text); it.hasNext();) {
        const auto match = it.next();
        QString link = match.captured();
        // What ends the sentence isn't part of the address, and neither is a bracket opened before it.
        for (qsizetype before = -1; before != link.size();) {
            before = link.size();
            link.remove(after);
            if ((link.endsWith(')') && link.count(')') > link.count('(')) || (link.endsWith(']') && link.count(']') > link.count('[')))
                link.chop(1);
        }
        html += text.mid(at, match.capturedStart() - at).toHtmlEscaped() + "<a href=\"" + link.toHtmlEscaped() + "\" style=\"color: " + color + "\">" + link.toHtmlEscaped() + "</a>";
        at = match.capturedStart() + link.size();
        any = true;
    }
    return any ? "<span style=\"white-space: pre-wrap\">" + (html + text.mid(at).toHtmlEscaped()).replace('\n', "<br>") + "</span>" : QString();
}

} // namespace Links
