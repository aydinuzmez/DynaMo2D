#pragma once

#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QXmlStreamWriter>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace foundation::editor {

struct OraLayer {
    QString name;
    QByteArray png;
    QString composite = "svg:src-over";
};

/// Write full-canvas layers in top-first order, without replacing an existing file.
inline QString write_openraster(const QString& destination, int width, int height,
                               std::span<const OraLayer> layers, const QByteArray& merged,
                               const QByteArray& thumbnail) {
    constexpr std::uint32_t maximum_bytes = 512U * 1024U * 1024U;
    if (destination.trimmed().isEmpty() || width <= 0 || height <= 0 || layers.size() > 4096 ||
        merged.isEmpty() || thumbnail.isEmpty())
        return "Invalid OpenRaster output.";
    QTemporaryFile file(destination + ".XXXXXX");
    if (!file.open()) return "Cannot stage the OpenRaster archive.";

    struct Entry {
        QByteArray path;
        std::uint32_t crc, size, offset;
    };
    std::vector<Entry> entries;
    const auto append = [](QByteArray& bytes, std::uint32_t value, unsigned count) {
        for (unsigned i = 0; i < count; ++i) bytes.append(static_cast<char>((value >> (8 * i)) & 255U));
    };
    const auto write = [&](const QByteArray& data) { return file.write(data) == data.size(); };
    static constexpr auto crc_table = [] {
        std::array<std::uint32_t, 256> result{};
        for (std::uint32_t i = 0; i < result.size(); ++i) {
            auto value = i;
            for (unsigned bit = 0; bit < 8; ++bit)
                value = (value >> 1) ^ ((value & 1U) ? 0xedb88320U : 0U);
            result[i] = value;
        }
        return result;
    }();
    const auto add = [&](const QByteArray& path, const QByteArray& data) {
        if (data.isEmpty() || file.pos() + data.size() > maximum_bytes) return false;
        std::uint32_t crc = 0xffffffffU;
        for (const char byte : data)
            crc = (crc >> 8) ^ crc_table[(crc ^ static_cast<unsigned char>(byte)) & 255U];
        const Entry entry{path, crc ^ 0xffffffffU, static_cast<std::uint32_t>(data.size()),
                          static_cast<std::uint32_t>(file.pos())};
        QByteArray header;
        append(header, 0x04034b50, 4);
        append(header, 20, 2); // ZIP version needed.
        append(header, 0, 6); // Flags, stored compression and time.
        append(header, 33, 2); // DOS date 1980-01-01.
        append(header, entry.crc, 4);
        append(header, entry.size, 4);
        append(header, entry.size, 4);
        append(header, static_cast<std::uint32_t>(path.size()), 2);
        append(header, 0, 2); // Extra field length.
        entries.push_back(entry);
        return write(header) && write(path) && write(data);
    };
    if (!add("mimetype", "image/openraster")) return "Cannot write OpenRaster mimetype.";
    QByteArray stack;
    QXmlStreamWriter xml(&stack);
    xml.writeStartDocument();
    xml.writeStartElement("image");
    xml.writeAttribute("version", "0.0.3");
    xml.writeAttribute("w", QString::number(width));
    xml.writeAttribute("h", QString::number(height));
    xml.writeStartElement("stack");
    for (std::size_t i = 0; i < layers.size(); ++i) {
        const auto path = "data/layer" + QByteArray::number(static_cast<qulonglong>(i)) + ".png";
        if (!add(path, layers[i].png)) return "Cannot write OpenRaster layer.";
        xml.writeEmptyElement("layer");
        xml.writeAttribute("name", layers[i].name);
        xml.writeAttribute("src", QString::fromLatin1(path));
        xml.writeAttribute("x", "0");
        xml.writeAttribute("y", "0");
        xml.writeAttribute("opacity", "1.0");
        xml.writeAttribute("visibility", "visible");
        xml.writeAttribute("composite-op", layers[i].composite);
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError() || !add("stack.xml", stack) || !add("mergedimage.png", merged) ||
        !add("Thumbnails/thumbnail.png", thumbnail)) return "Cannot write OpenRaster metadata or composite.";

    const auto central_offset = static_cast<std::uint32_t>(file.pos());
    for (const auto& entry : entries) {
        QByteArray header;
        append(header, 0x02014b50, 4);
        append(header, 20, 2); // ZIP version made by.
        append(header, 20, 2);
        append(header, 0, 6);
        append(header, 33, 2);
        append(header, entry.crc, 4);
        append(header, entry.size, 4);
        append(header, entry.size, 4);
        append(header, static_cast<std::uint32_t>(entry.path.size()), 2);
        append(header, 0, 12); // Extra/comment lengths, disk and file attributes.
        append(header, entry.offset, 4);
        if (!write(header) || !write(entry.path)) return "Cannot index the OpenRaster archive.";
    }
    const auto count = static_cast<std::uint32_t>(entries.size());
    QByteArray end;
    append(end, 0x06054b50, 4);
    append(end, 0, 4);
    append(end, count, 2);
    append(end, count, 2);
    append(end, static_cast<std::uint32_t>(file.pos()) - central_offset, 4);
    append(end, central_offset, 4);
    append(end, 0, 2);
    if (!write(end) || !file.flush()) return "Cannot finish the OpenRaster archive.";
    file.close();
    if (QFileInfo::exists(destination) || QFileInfo(destination).isSymLink() || !file.rename(destination))
        return "Cannot publish the OpenRaster archive. Choose a new output file.";
    file.setAutoRemove(false);
    return {};
}

} // namespace foundation::editor
