#pragma once

#include <QString>

namespace Links {

// An answer with the web addresses in it made into links, or nothing if it has none.
QString linked(const QString &text, const QString &color);

} // namespace Links
