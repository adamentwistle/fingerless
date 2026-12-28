#include "history.h"

#include <QRegularExpression>

void History::follow(const QVector<Agent::Exchange> &log) {
    // They only ever go from the front, and arrive at the end.
    int gone = 0;
    while (gone < m_rows.size() && (log.isEmpty() || m_rows[gone].id < log.first().id))
        ++gone;
    if (gone > 0) {
        beginRemoveRows({}, 0, gone - 1);
        m_rows.remove(0, gone);
        endRemoveRows();
    }
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows[i] != log[i]) {
            m_rows[i] = log[i];
            emit dataChanged(index(i), index(i));
        }
    if (log.size() > m_rows.size()) {
        beginInsertRows({}, int(m_rows.size()), int(log.size()) - 1);
        m_rows += log.mid(m_rows.size());
        endInsertRows();
    }
}

QVariant History::data(const QModelIndex &index, int role) const {
    if (role != Qt::UserRole || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Agent::Exchange &one = m_rows[index.row()];
    return QVariantMap{{"id", one.id}, {"command", one.command}, {"added", one.added}, {"answer", one.answer}, {"fromPhone", one.fromPhone},
                       {"step", one.steps.isEmpty() ? tr("Starting") : one.steps.last()}, {"steps", one.steps}, {"seconds", one.seconds}};
}

QString History::linked(const QString &text, const QString &color) {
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
