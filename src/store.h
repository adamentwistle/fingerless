#pragma once

#include <QJsonObject>
#include <QString>

// Settings, kept in one file only the user can read.
class Store {
public:
    explicit Store(const QString &path = {});

    QString text(const QString &key) const { return m_values[key].toString(); }
    bool flag(const QString &key) const { return m_values[key].toBool(); }
    void set(const QString &key, const QJsonValue &value);
    void set(const QJsonObject &values);

    // Empty when the last save worked.
    QString problem() const { return m_problem; }

    static QString randomKey();
    static QString hash(const QString &key);
    // What both devices show, so the user knows they match.
    static QString code(const QString &key) { return hash(key).left(6).toUpper(); }

private:
    void save();

    QString m_path;
    QJsonObject m_values;
    QString m_problem;
};
