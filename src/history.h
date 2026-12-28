#pragma once

#include <QAbstractListModel>

#include "agent.h"

// What was asked and answered, as the window lists it. Only what changed is
// redrawn, so a step doesn't move what someone is reading or drop what they selected.
class History : public QAbstractListModel {
    Q_OBJECT

public:
    using QAbstractListModel::QAbstractListModel;
    void follow(const QVector<Agent::Exchange> &log);
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{Qt::UserRole, "exchange"}}; }

    // An answer with the web addresses in it made into links, or nothing if it has none.
    static QString linked(const QString &text, const QString &color);

private:
    QVector<Agent::Exchange> m_rows;
};
