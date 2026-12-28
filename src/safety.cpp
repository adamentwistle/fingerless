#include "safety.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace Safety {

bool riskyLabel(const QString &label) {
    static const QRegularExpression risky(
        "\\b(send|reply|post|publish|tweet|share|pay|buy|purchase|order|checkout|check out|book|subscribe|transfer|"
        "donate|delete|remove|erase|trash|discard|uninstall|reset|format|block|call|confirm|submit|install|sign out|"
        "log out|allow|grant|authori[sz]e|approve|merge|deploy|push|commit|run|execute|empty|shut down|power off|"
        "restart|reboot|don't save|overwrite|replace|rename)\\b",
        QRegularExpression::CaseInsensitiveOption);
    // A long label is content (a message, an article), not a button's name.
    return label.size() <= 60 && risky.match(label).hasMatch();
}

bool searchField(const QString &label) {
    static const QRegularExpression search("\\b(search|find|filter|address|url|location|look up)\\b",
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression other("\\b(e-?mail|street|delivery|billing|shipping|home|postal|message|comment)\\b",
                                          QRegularExpression::CaseInsensitiveOption);
    return label.size() <= 60 && search.match(label).hasMatch() && !other.match(label).hasMatch();
}

bool terminal(const QString &windowClass) {
    static const QRegularExpression terminals(
        "(alacritty|kitty|ghostty|foot|wezterm|konsole|xterm|urxvt|tilix|terminal|console|ptyxis|org\\.omarchy)",
        QRegularExpression::CaseInsensitiveOption);
    return terminals.match(windowClass).hasMatch();
}

bool browser(const QString &windowClass) {
    static const QRegularExpression browsers(
        "^(brave-browser|chromium|google-chrome|chrome|firefox|librewolf|zen|vivaldi.*|microsoft-edge|org\\.mozilla\\..*)$",
        QRegularExpression::CaseInsensitiveOption);
    return browsers.match(windowClass).hasMatch();
}

Places places(const QString &words, const QString &listing) {
    static const QRegularExpression trouble("\\b(not sent|not delivered|failed|couldn['’]?t send|sending|pending|queued|retry|resend|try again)\\b", QRegularExpression::CaseInsensitiveOption);
    Places found;
    const QString wanted = words.simplified();
    if (wanted.isEmpty())
        return found;
    for (const auto &value : QJsonDocument::fromJson(listing.toUtf8()).array()) {
        const QJsonObject one = value.toObject();
        const QString role = one["role"].toString();
        QString text = (one["name"].toString() + ' ' + one["value"].toVariant().toString()).simplified();
        if (text.contains(wanted))
            ++(role.contains("entry") || role.contains("text") ? found.fields : found.others);
        found.trouble = found.trouble || trouble.match(text.remove(wanted)).hasMatch();
    }
    return found;
}

bool landed(const QString &words, const Places &before, const Places &after) {
    return !words.simplified().isEmpty() && before.fields > 0 && after.fields == 0 && after.others > before.others && !after.trouble;
}

bool calculator(const QString &windowClass) {
    static const QRegularExpression calculators("^(omacalc|gnome-calculator|org\\.gnome\\.calculator|kcalc|org\\.kde\\.(kcalc|kalk)|qalculate.*|galculator|speedcrunch)$",
                                                QRegularExpression::CaseInsensitiveOption);
    return calculators.match(windowClass).hasMatch();
}

bool ours(const QString &windowClass) { return windowClass.compare("fingerless", Qt::CaseInsensitive) == 0; }

Key key(const QString &combo, const QString &windowClass) {
    Key result;
    QStringList parts = combo.toLower().remove(' ').split('+', Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return result;
    const QString last = parts.takeLast();
    QSet<QString> mods;
    for (const QString &part : parts) {
        if (part == "ctrl" || part == "control")
            mods << "ctrl";
        else if (part == "shift" || part == "alt")
            mods << part;
        else // Super belongs to the desktop, and anything else isn't a modifier.
            return result;
    }
    result.valid = true;
    static const QSet<QString> enters{"enter", "return", "kp_enter", "linefeed", "space", "iso_enter", "execute"};
    static const QSet<QString> moves{"esc",    "escape", "tab",  "iso_left_tab", "up",     "down",     "left",
                                     "right",  "home",   "end",  "pgup",         "pgdn",   "pageup",   "pagedown",
                                     "prior",  "next",   "page_up", "page_down", "backspace"};
    if (enters.contains(last) && mods.isEmpty() && calculator(windowClass)) {
        result.harmless = true;
        return result;
    }
    result.enter = enters.contains(last);
    if (result.enter)
        return result;
    const bool plain = mods.isEmpty() || mods == QSet<QString>{"shift"};
    if (moves.contains(last) && plain) {
        result.harmless = true;
        return result;
    }
    // In a terminal every other combination can mean anything at all.
    if (terminal(windowClass))
        return result;
    if ((last == "f5" || last == "f2") && plain) // reload, and rename, which only Enter carries out
        result.harmless = true;
    if (moves.contains(last))
        result.harmless = !mods.contains("alt") || last == "left" || last == "right";
    if (mods == QSet<QString>{"ctrl"}) {
        static const QSet<QString> edits{"a", "c", "v", "x", "z", "y", "f", "l", "t", "0", "plus", "minus", "="};
        result.harmless = result.harmless || edits.contains(last);
        result.search = browser(windowClass) && (last == "l" || last == "t" || last == "f");
    }
    // A new window, or a private one.
    if (last == "n" && browser(windowClass) && mods.contains("ctrl") && !mods.contains("alt"))
        result.harmless = true;
    return result;
}

bool changed(const QImage &before, const QImage &now, const QPoint &spot) {
    if (before.isNull() || now.isNull())
        return false; // Nothing to go by.
    if (before.size() != now.size())
        return true;
    const QRect around = QRect(spot - QPoint(48, 12), QSize(97, 25)).intersected(before.rect());
    int differ = 0;
    for (int y = around.top(); y <= around.bottom(); ++y)
        for (int x = around.left(); x <= around.right(); ++x)
            differ += qAbs(qGray(before.pixel(x, y)) - qGray(now.pixel(x, y))) > 40;
    // A blinking cursor is far less than this, and another line of text is more.
    return differ * 100 > around.width() * around.height() * 5;
}

} // namespace Safety
