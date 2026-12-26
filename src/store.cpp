#include "store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>

Store::Store(const QString &path)
    : m_path(path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/fingerless/settings.json" : path) {
    QFile file(m_path);
    if (file.open(QIODevice::ReadOnly))
        m_values = QJsonDocument::fromJson(file.readAll()).object();
}

void Store::set(const QString &key, const QJsonValue &value) { set(QJsonObject{{key, value}}); }

void Store::set(const QJsonObject &values) {
    for (auto it = values.begin(); it != values.end(); ++it)
        m_values[it.key()] = it.value();
    save();
}

void Store::save() {
    const QString folder = QFileInfo(m_path).absolutePath();
    QDir().mkpath(folder);
    // The keys to the user's AI account and phone are in here.
    QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QSaveFile file(m_path);
    file.setDirectWriteFallback(false);
    m_problem.clear();
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(QJsonDocument(m_values).toJson()) < 0 || !file.commit())
        m_problem = file.errorString();
}

QString Store::randomKey() {
    quint32 words[8];
    QRandomGenerator::system()->fillRange(words);
    return QByteArray(reinterpret_cast<const char *>(words), sizeof words).toHex();
}

QString Store::hash(const QString &key) {
    return QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex();
}
