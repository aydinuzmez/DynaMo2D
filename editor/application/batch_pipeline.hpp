#pragma once

#include "animated_export.hpp"
#include "atlas_export.hpp"
#include "psd_import.hpp"
#include <foundation/runtime_package.hpp>
#include <QJsonDocument>
#include <QRegularExpression>
#include <cmath>
#include <cstdio>
#include <limits>

namespace foundation::editor {

inline int run_batch_pipeline(const QStringList& arguments) {
    const auto report = [](const char* code, const QString& message, int status) {
        const auto output = QJsonDocument(QJsonObject{{"ok", status == 0}, {"code", QString::fromLatin1(code)},
            {"message", message}}).toJson(QJsonDocument::Compact);
        auto* stream = status == 0 ? stdout : stderr;
        std::fputs(output.constData(), stream);
        std::fputc('\n', stream);
        return status;
    };
    if (arguments.size() != 4 && arguments.size() != 5)
        return report("usage", "Expected --batch SETTINGS OUTPUT [FFMPEG_ABSOLUTE_PATH].", 2);

    QFile settings(arguments[2]);
    if (!settings.open(QIODevice::ReadOnly) || settings.size() > 65536)
        return report("settings", "Cannot read settings or settings exceed 64 KiB.", 2);
    QJsonParseError parse_error;
    const auto parsed = QJsonDocument::fromJson(settings.read(65537), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !parsed.isObject())
        return report("settings", "Expected a versioned JSON object.", 2);
    const auto config = parsed.object();
    const auto known = [](const QJsonObject& object, const QStringList& keys) {
        for (auto field = object.begin(); field != object.end(); ++field)
            if (!keys.contains(field.key())) return false;
        return true;
    };
    if (!known(config, {"version", "project", "importPSD", "atlas", "runtime", "media"}) ||
        config.value("version") != QJsonValue(1))
        return report("settings", "Unknown field or unsupported settings version.", 2);
    const bool imports = config.contains("importPSD");
    if (imports == config.contains("project") ||
        (imports && !config.value("importPSD").isArray()) ||
        (!imports && (!config.value("project").isString() || config.value("project").toString().isEmpty())) ||
        (config.contains("atlas") && !config.value("atlas").isObject()) ||
        (config.contains("runtime") && !config.value("runtime").isObject()) ||
        (config.contains("media") && !config.value("media").isObject()))
        return report("settings", "Choose one source: project or importPSD. Export settings must be objects.", 2);

    const auto base = QFileInfo(settings).absoluteDir();
    const auto sources = config.value("importPSD").toArray();
    if (imports && (sources.isEmpty() || sources.size() > 32))
        return report("settings", "Choose between one and 32 PSD inputs.", 2);
    for (const auto& source : sources)
        if (!source.isString() || source.toString().isEmpty())
            return report("settings", "PSD inputs must be nonempty file paths.", 2);

    const auto atlas = config.value("atlas").toObject();
    const auto runtime = config.value("runtime").toObject();
    const auto media = config.value("media").toObject();
    const bool atlas_enabled = config.contains("atlas");
    const bool runtime_enabled = config.contains("runtime");
    const bool media_enabled = config.contains("media");
    const auto integer = [](const QJsonObject& object, const QString& field, int fallback, int min, int max) {
        const auto value = object.value(field);
        if (value.isUndefined()) return fallback;
        const auto parsed = value.toInt(std::numeric_limits<int>::min());
        return parsed >= min && parsed <= max ? parsed : -1;
    };
    const auto boolean = [](const QJsonObject& object, const QString& name) {
        return !object.contains(name) || object.value(name).isBool();
    };
    const auto number = [](const QJsonObject& object, const QString& name, double fallback) {
        const auto value = object.value(name);
        return value.isUndefined() ? fallback : value.toDouble(std::numeric_limits<double>::quiet_NaN());
    };
    const auto page_size = integer(atlas, "size", 2048, 64, 4096);
    const auto padding = integer(atlas, "padding", 2, 0, 32);
    const auto pages = integer(atlas, "maxPages", 8, 1, 32);
    const auto width = integer(media, "width", 512, 1, 4096);
    const auto height = integer(media, "height", 512, 1, 4096);
    const auto fps = integer(media, "fps", 24, 1, 240);
    const auto first = integer(media, "first", 0, 0, 1000000);
    const auto last = integer(media, "last", first, 0, 1000000);
    const auto zoom = number(media, "zoom", 1);
    const Vector2 center{number(media, "centerX", 0), number(media, "centerY", 0)};
    const QRegularExpression object_id("^[a-fA-F0-9]{32}$");
    const auto id_field = [&](const QJsonObject& object, const QString& key) {
        return !object.contains(key) || (object.value(key).isString() &&
            object_id.match(object.value(key).toString()).hasMatch() &&
            static_cast<bool>(parse_object_id(object.value(key).toString().toStdString())));
    };
    const auto format = media.value("format").toString("png");
    if (!known(atlas, {"size", "padding", "maxPages", "trim", "rotate"}) || page_size < 0 ||
        padding < 0 || pages < 0 || !boolean(atlas, "trim") || !boolean(atlas, "rotate") ||
        !known(runtime, {"rig"}) || !id_field(runtime, "rig") ||
        !known(media, {"format", "clip", "width", "height", "fps", "first", "last",
                      "transparent", "centerX", "centerY", "zoom"}) ||
        !id_field(media, "clip") || width < 0 || height < 0 || fps < 0 || first < 0 ||
        last < first || last - first >= 1000 || !std::isfinite(center.x) || !std::isfinite(center.y) ||
        !std::isfinite(zoom) || zoom <= 0 || zoom > 1000000 || !boolean(media, "transparent") ||
        (media.contains("format") && !media.value("format").isString()) ||
        !QStringList{"png", "ora", "apng", "webm"}.contains(format) ||
        (format == "ora" && first != last) || (!imports && !atlas_enabled && !runtime_enabled && !media_enabled))
        return report("settings", "Invalid export fields, camera, format or range.", 2);
    const bool animated_media = media_enabled && (format == "apng" || format == "webm");
    if (animated_media != (arguments.size() == 5))
        return report("settings", "APNG and WebM require an explicit FFmpeg executable argument.", 2);
    const QFileInfo destination(arguments[3]);
    auto parent = destination.absoluteDir();
    if (arguments[3].trimmed().isEmpty() || destination.fileName().isEmpty() ||
        destination.exists() || destination.isSymLink())
        return report("output", "Choose a new output directory.", 2);
    QTemporaryDir stage(parent.filePath(".dynamo-batch-XXXXXX"));
    if (!stage.isValid()) return report("output", "Cannot stage batch output.", 1);

    const auto imported_project = stage.filePath("imported.dynamo");
    const auto project_path = imports ? imported_project : base.absoluteFilePath(config.value("project").toString());
    Viewport viewport({}, {}, false, project_path);
    if (imports) {
        viewport.new_project();
        if (!viewport.save_project(imported_project)) return report("import", viewport.file_message(), 1);
        for (qsizetype index = 0; index < sources.size(); ++index) {
            const auto error = import_psd(viewport, base.absoluteFilePath(sources[index].toString()));
            if (!error.isEmpty()) return report("import", QString("Input %1: %2").arg(index + 1).arg(error), 1);
        }
        if (!viewport.save_project(imported_project)) return report("import", viewport.file_message(), 1);
    } else if (viewport.project_path().isEmpty()) {
        return report("project", viewport.file_message(), 1);
    }

    if (atlas_enabled) {
        const auto error = export_atlas(viewport, {}, stage.filePath("atlas"),
            {static_cast<std::uint32_t>(page_size), static_cast<std::uint32_t>(page_size),
             static_cast<std::uint32_t>(padding), static_cast<std::uint32_t>(pages),
             atlas.value("trim").toBool(true), atlas.value("rotate").toBool(false)});
        if (!error.isEmpty()) return report("atlas", error, 1);
    }
    if (runtime_enabled) {
        auto rig = parse_object_id(runtime.value("rig").toString().toStdString());
        if (!rig) {
            for (auto id : viewport.document().traversal()) {
                if (!std::holds_alternative<SkeletonDefinition>(viewport.document().object(id)->rig)) continue;
                if (rig) return report("runtime", "Specify the rig ID for a multi-rig project.", 1);
                rig = id;
            }
        }
        QFile manifest(stage.filePath("atlas/atlas.json"));
        if (atlas_enabled && !manifest.open(QIODevice::ReadOnly))
            return report("runtime", "Cannot open the staged atlas manifest.", 1);
        const auto manifest_data = atlas_enabled ? manifest.readAll() : QByteArray{};
        for (const auto encoding : {RuntimeEncoding::json, RuntimeEncoding::binary}) {
            const auto package = RuntimePackage::encode(viewport.document(), rig,
                atlas_enabled ? "atlas/atlas.json" : "", encoding);
            if (!package) return report("runtime", QString::fromStdString(package.error().detail), 1);
            const auto decoded = RuntimePackage::decode(*package, encoding);
            if (!decoded) return report("runtime", QString::fromStdString(decoded.error().detail), 1);
            if (!decoded->project->asset_ids().empty() && !atlas_enabled)
                return report("runtime", "Enable atlas export for a textured runtime package.", 1);
            if (atlas_enabled) {
                const auto binding = decoded->resolve_atlas(std::string_view(
                    manifest_data.constData(), static_cast<std::size_t>(manifest_data.size())));
                if (!binding) return report("runtime", QString::fromStdString(binding.error().detail), 1);
            }
            QSaveFile output(stage.filePath(encoding == RuntimeEncoding::json ? "runtime.json" : "runtime.bytes"));
            const auto length = static_cast<qint64>(package->size());
            if (!output.open(QIODevice::WriteOnly) || output.write(package->data(), length) != length || !output.commit())
                return report("runtime", "Cannot write runtime export.", 1);
        }
    }
    if (media_enabled) {
        const auto clip = parse_object_id(media.value("clip").toString().toStdString());
        if (!viewport.prepare_batch_export(center, zoom, width, height))
            return report("media", "Cannot initialize an offscreen graphics device.", 1);
        const auto error = format == "png" ? viewport.export_png_frames(stage.filePath("frames"), clip,
                width, height, fps, first, last, media.value("transparent").toBool(true)) :
            format == "ora" ? viewport.export_openraster(stage.filePath("frame.ora"), clip, width, height, fps, first) :
            export_animated(viewport, stage.filePath(format == "webm" ? "animation.webm" : "animation.png"),
                arguments[4], clip, width, height, fps, first, last, format == "webm");
        if (!error.isEmpty()) return report("media", error, 1);
    }
    if (QFileInfo(destination.absoluteFilePath()).exists() || QFileInfo(destination.absoluteFilePath()).isSymLink() ||
        !parent.rename(QFileInfo(stage.path()).fileName(), destination.fileName()))
        return report("output", "Cannot publish batch output directory.", 1);
    return report("complete", "Batch output saved.", 0);
}

} // namespace foundation::editor
