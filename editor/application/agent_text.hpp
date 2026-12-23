#pragma once

#include <QString>
#include <string>

namespace foundation {

/// Text of another program or file on one line, without signs that change how the text around it looks.
inline QString one_line(const std::string& text, qsizetype length) {
    QString result;
    for (const auto sign : QString::fromStdString(text).simplified())
        if (sign.isPrint() || sign.isSurrogate()) result += sign;
    return result.size() > length ? result.left(length - 1) + QChar(0x2026) : result;
}

} // namespace foundation
