#pragma once

#include "../viewport/viewport.hpp"
#include <foundation/audio.hpp>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>

namespace foundation::editor {

inline QString export_animated(Viewport& viewport, const QString& destination, const QString& encoder,
                               ObjectId clip, int width, int height, int fps, int first, int last, bool webm) {
    const QFileInfo executable(encoder), target(destination);
    if (!executable.isAbsolute() || !executable.isFile() || !executable.isExecutable())
        return "Choose an installed FFmpeg executable using its absolute path.";
    if (!clip || target.exists() || target.isSymLink() ||
        target.suffix().compare(webm ? "webm" : "png", Qt::CaseInsensitive) != 0)
        return "Choose an animation clip and a new output file with the appropriate extension.";
    QTemporaryDir stage(target.absoluteDir().filePath(".dynamo-animation-XXXXXX"));
    if (!stage.isValid()) return "Cannot stage the animation export.";
    const auto frames = stage.filePath("frames");
    const auto error = viewport.export_png_frames(frames, clip, width, height, fps, first, last, !webm);
    if (!error.isEmpty()) return error;
    QStringList args{"-hide_banner", "-loglevel", "error", "-nostdin", "-n",
                     "-framerate", QString::number(fps), "-start_number", QString::number(first),
                     "-i", QDir(frames).filePath("frame-%06d.png")};
    if (webm) {
        const auto record = viewport.document().object(clip);
        if (record && record->asset) {
            const auto asset = viewport.document().asset(record->asset);
            if (!asset) return "The clip audio reference is missing.";
            QFile input(QFileInfo(viewport.project_path()).absoluteDir().filePath(QString::fromStdString(asset->path)));
            if (!input.open(QIODevice::ReadOnly) || input.size() > 256LL * 1024 * 1024)
                return "Cannot read the clip audio reference.";
            const auto bytes = input.readAll();
            const auto wave = decode_pcm_wav(std::as_bytes(std::span(bytes.constData(), static_cast<std::size_t>(bytes.size()))));
            if (!wave) return QString::fromStdString(wave.error().detail);
            const auto start = static_cast<AnimationTick>(first) * animation_ticks_per_second / fps;
            const auto end = (static_cast<AnimationTick>(last) + 1) * animation_ticks_per_second / fps;
            const auto offset = std::get<AnimationDefinition>(record->rig).audio_offset;
            const auto wav = encode_timeline_wav(*wave, offset, start, end);
            if (!wav) return QString::fromStdString(wav.error().detail);
            QSaveFile audio(stage.filePath("audio.wav"));
            if (!audio.open(QIODevice::WriteOnly) ||
                audio.write(reinterpret_cast<const char*>(wav->data()), static_cast<qint64>(wav->size())) !=
                    static_cast<qint64>(wav->size()) || !audio.commit()) return "Cannot stage timeline audio.";
            args << "-i" << audio.fileName() << "-map" << "0:v:0" << "-map" << "1:a:0" << "-c:a" << "libopus";
        }
        args << "-c:v" << "libvpx-vp9" << "-pix_fmt" << "yuv420p" << "-vf" << "pad=ceil(iw/2)*2:ceil(ih/2)*2";
    } else {
        args << "-c:v" << "apng" << "-pix_fmt" << "rgba" << "-plays" << "0" << "-f" << "apng";
    }
    const auto output = stage.filePath(webm ? "encoded.webm" : "encoded.png");
    args << output;
    QProcess process;
    process.setStandardOutputFile(QProcess::nullDevice());
    const auto diagnostics = stage.filePath("encoder.log");
    process.setStandardErrorFile(diagnostics);
    process.start(executable.absoluteFilePath(), args);
    if (!process.waitForStarted(3000)) return "Cannot start FFmpeg: " + process.errorString();
    if (!process.waitForFinished(60000)) {
        process.kill();
        process.waitForFinished(3000);
        return "FFmpeg encoding timed out.";
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || QFileInfo(output).size() == 0) {
        QFile log(diagnostics);
        return "FFmpeg could not encode the animation. " +
               (log.open(QIODevice::ReadOnly) ? QString::fromUtf8(log.read(4096)) : QString{});
    }
    if (!QFile::rename(output, target.absoluteFilePath())) return "Cannot publish the encoded file.";
    return {};
}

} // namespace foundation::editor
