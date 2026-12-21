#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QMetaType>
#include <algorithm>

namespace foundation {

enum class DiagnosticCategory { General, Save, Project, Media, Input, Preferences };

inline QString diagnostic_category_name(DiagnosticCategory category) {
    switch (category) {
        case DiagnosticCategory::Save: return QStringLiteral("Save");
        case DiagnosticCategory::Project: return QStringLiteral("Project");
        case DiagnosticCategory::Media: return QStringLiteral("Media");
        case DiagnosticCategory::Input: return QStringLiteral("Input");
        case DiagnosticCategory::Preferences: return QStringLiteral("Preferences");
        case DiagnosticCategory::General: break;
    }
    return QStringLiteral("General");
}

struct DiagnosticEntry {
    QDateTime timestamp = QDateTime::currentDateTimeUtc();
    DiagnosticCategory category = DiagnosticCategory::General;
    QString severity = QStringLiteral("Warning");
    QString detail;
    quint64 count = 1;
};

/// Bounded structured log, newest entries last; consecutive duplicates coalesce with a count.
class DiagnosticsModel {
  public:
    static constexpr int default_limit = 200;
    explicit DiagnosticsModel(int limit = default_limit) : limit_(std::max(1, limit)) {}

    void add(DiagnosticCategory category, const QString& severity, const QString& detail) {
        if (detail.trimmed().isEmpty()) return;
        if (!entries_.isEmpty() && entries_.back().detail == detail && entries_.back().category == category) {
            entries_.back().count += 1;
            entries_.back().timestamp = QDateTime::currentDateTimeUtc();
            return;
        }
        if (entries_.size() >= limit_) entries_.removeFirst();
        entries_.append(DiagnosticEntry{QDateTime::currentDateTimeUtc(), category, severity, detail, 1});
    }

    [[nodiscard]] QList<DiagnosticEntry> matching(const QString& query, const QString& category = {}) const {
        QList<DiagnosticEntry> result;
        for (const auto& entry : entries_) {
            const bool category_matches = category.isEmpty() || category == QStringLiteral("All") ||
                                          diagnostic_category_name(entry.category) == category;
            const bool text_matches = query.isEmpty() || entry.detail.contains(query, Qt::CaseInsensitive) ||
                                      diagnostic_category_name(entry.category).contains(query, Qt::CaseInsensitive) ||
                                      entry.severity.contains(query, Qt::CaseInsensitive);
            if (category_matches && text_matches) result.append(entry);
        }
        return result;
    }

    [[nodiscard]] const QList<DiagnosticEntry>& entries() const { return entries_; }
    [[nodiscard]] int limit() const { return limit_; }
    void clear() { entries_.clear(); }

    [[nodiscard]] QStringList categories() const {
        QStringList names{QStringLiteral("All")};
        for (int value = 0; value < 6; ++value)
            names.append(diagnostic_category_name(static_cast<DiagnosticCategory>(value)));
        return names;
    }

  private:
    QList<DiagnosticEntry> entries_;
    int limit_;
};

} // namespace foundation
