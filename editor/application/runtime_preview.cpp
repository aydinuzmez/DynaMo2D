#include "runtime_preview.hpp"
#include "../viewport/offline_render.hpp"
#include "../viewport/viewport_scene.hpp"
#include "renderer/png.hpp"
#include <foundation/runtime_package.hpp>
#include <foundation/project_format.hpp>

#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSlider>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <expected>

namespace foundation::editor {
namespace {

constexpr qint64 file_limit = 64 * 1024 * 1024;
constexpr std::uint64_t image_limit = 128ULL * 1024 * 1024;

QByteArray read_bytes(const QString& path) {
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly) || file.size() > file_limit) return {};
    const auto bytes = file.read(file_limit + 1);
    return file.error() == QFile::NoError && bytes.size() <= file_limit ? bytes : QByteArray{};
}

QString contained_file(const QDir& root, const QString& relative) {
    const auto prefix = root.canonicalPath();
    const auto actual = QFileInfo(root.filePath(relative)).canonicalFilePath();
    if (prefix.isEmpty() || actual.isEmpty()) return {};
    return actual.startsWith(prefix.endsWith('/') ? prefix : prefix + '/') ? actual : QString{};
}

struct PreviewData {
    std::unique_ptr<ViewportScene> scene;
    std::vector<std::shared_ptr<const CompiledAnimation>> clips;
    QString summary;
};

std::expected<PreviewData, QString> load_preview(const QString& path) {
    const auto bytes = read_bytes(path);
    if (bytes.isEmpty()) return std::unexpected(QStringLiteral("Cannot read the runtime package."));
    const bool binary = bytes.startsWith("DYNRT");
    auto package = RuntimePackage::decode({bytes.constData(), static_cast<std::size_t>(bytes.size())},
        binary ? RuntimeEncoding::binary : RuntimeEncoding::json);
    if (!package) return std::unexpected(QString::fromStdString(package.error().detail));
    const auto root = QFileInfo(path).absoluteDir();
    std::uint64_t decoded_bytes{};
    const auto read_image = [&](const QDir& directory, const QString& filename) -> std::shared_ptr<const render::Image> {
        const auto contents = read_bytes(contained_file(directory, filename));
        auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(contents.constData()),
                                         static_cast<std::size_t>(contents.size())});
        if (image) {
            decoded_bytes += image->rgba.size();
            if (decoded_bytes > image_limit) return {};
        }
        return image;
    };

    ViewportScene::TextureSources textures;
    if (!package->atlas.empty()) {
        const auto manifest_path = contained_file(root, QString::fromStdString(package->atlas));
        const auto manifest = read_bytes(manifest_path);
        if (manifest.isEmpty()) return std::unexpected(QStringLiteral("Cannot read the package atlas manifest."));
        const auto atlas_root = QFileInfo(manifest_path).absoluteDir();
        ViewportScene::TextureSources pages;
        QString failed_page;
        const auto regions = package->resolve_atlas({manifest.constData(), static_cast<std::size_t>(manifest.size())},
            [&](std::string_view page) -> std::optional<std::pair<std::uint32_t, std::uint32_t>> {
                const auto name = QString::fromUtf8(page.data(), static_cast<qsizetype>(page.size()));
                auto image = read_image(atlas_root, name);
                if (!image) {
                    failed_page = name;
                    return {};
                }
                const auto dimensions = std::pair{image->width, image->height};
                pages.emplace(name, std::move(image));
                return dimensions;
            });
        if (!regions) return std::unexpected(QString::fromStdString(regions.error().detail) +
            (failed_page.isEmpty() ? QString{} : QStringLiteral(": ") + failed_page));
        for (const auto& [asset_id, region] : *regions) {
            const auto& page = *pages.at(QString::fromStdString(region.page));
            const auto count = std::uint64_t{region.source_width} * region.source_height * 4;
            if (!count || region.source_width > 4096 || region.source_height > 4096 ||
                count > image_limit - decoded_bytes)
                return std::unexpected(QStringLiteral("Reconstructed atlas textures exceed preview limits."));
            decoded_bytes += count;
            auto image = std::make_shared<render::Image>(render::Image{region.source_width, region.source_height,
                std::vector<std::uint8_t>(static_cast<std::size_t>(count))});
            for (std::uint32_t y = 0; y < region.trim_height; ++y) {
                for (std::uint32_t x = 0; x < region.trim_width; ++x) {
                    const auto px = region.x + (region.rotated_clockwise ? region.trim_height - 1 - y : x);
                    const auto py = region.y + (region.rotated_clockwise ? x : y);
                    const auto from = (std::size_t{py} * page.width + px) * 4;
                    const auto to = (std::size_t{region.trim_y + y} * image->width + region.trim_x + x) * 4;
                    std::memcpy(image->rgba.data() + to, page.rgba.data() + from, 4);
                }
            }
            textures.emplace(QString::fromStdString(package->project->asset(asset_id)->path), std::move(image));
        }
    } else {
        for (const auto id : package->project->asset_ids()) {
            const auto name = QString::fromStdString(package->project->asset(id)->path);
            if (textures.contains(name)) continue;
            auto image = read_image(root, name);
            if (!image) return std::unexpected(QStringLiteral("Missing, invalid or oversized PNG: ") + name);
            textures.emplace(name, std::move(image));
        }
    }

    PreviewData preview;
    for (const auto id : package->clips) {
        const auto clip = compile_animation(*package->project, id);
        if (!clip) return std::unexpected(QString::fromStdString(clip.error().detail));
        preview.clips.push_back(*clip);
    }
    preview.summary = QStringLiteral("%1 · %2 · %3 clips · %4 textures")
        .arg(QString::fromStdString(package->project->object(package->rig)->name),
             binary ? QStringLiteral("Binary v1") : QStringLiteral("JSON v1"))
        .arg(preview.clips.size()).arg(textures.size());
    preview.scene = std::make_unique<ViewportScene>(std::move(package->project), QString{}, std::move(textures));
    return preview;
}

class RuntimePreview final : public QDialog {
public:
    RuntimePreview(QWidget* owner, PreviewData data, std::unique_ptr<SceneRenderer> renderer)
        : QDialog(owner), data_(std::move(data)), renderer_(std::move(renderer)) {
        setWindowTitle("Runtime Package Preview");
        auto* layout = new QVBoxLayout(this);
        auto* summary = new QLabel(data_.summary, this);
        summary->setTextFormat(Qt::PlainText);
        summary->setWordWrap(true);
        layout->addWidget(summary);
        image_ = new QLabel(this);
        image_->setAccessibleName("Rendered runtime pose");
        image_->setAlignment(Qt::AlignCenter);
        image_->setMinimumSize(width, height);
        layout->addWidget(image_);
        auto* controls = new QHBoxLayout;
        layout->addLayout(controls);
        clips_ = new QComboBox(this);
        clips_->setAccessibleName("Runtime clip");
        clips_->addItem("Setup pose");
        for (const auto& clip : data_.clips) {
            const auto record = data_.scene->document()->object(clip->id());
            clips_->addItem(QString::fromStdString(record ? record->name : std::string("Clip")));
        }
        controls->addWidget(clips_);
        play_ = new QPushButton("Play", this);
        controls->addWidget(play_);
        slider_ = new QSlider(Qt::Horizontal, this);
        slider_->setAccessibleName("Scrub animation");
        slider_->setRange(0, 1000);
        controls->addWidget(slider_, 1);
        auto* tick_label = new QLabel("&Tick", this);
        tick_ = new QLineEdit("0", this);
        tick_->setMaximumWidth(140);
        tick_label->setBuddy(tick_);
        controls->addWidget(tick_label);
        controls->addWidget(tick_);
        auto* frame = new QPushButton("Frame Pose", this);
        controls->addWidget(frame);
        status_ = new QLabel(this);
        status_->setTextFormat(Qt::PlainText);
        layout->addWidget(status_);
        auto* close = new QDialogButtonBox(QDialogButtonBox::Close, this);
        layout->addWidget(close);
        connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(clips_, &QComboBox::currentIndexChanged, this, [this] {
            stop();
            set_tick(0);
        });
        connect(slider_, &QSlider::valueChanged, this, [this](int value) {
            stop();
            set_tick(duration() * value / 1000);
        });
        connect(tick_, &QLineEdit::editingFinished, this, [this] {
            bool ok = false;
            const auto value = tick_->text().toLongLong(&ok);
            if (ok && value >= 0 && value <= duration()) {
                if (value != current_) {
                    stop();
                    set_tick(value);
                }
            } else {
                tick_->setText(QString::number(current_));
                status_->setText(QStringLiteral("Enter a tick between 0 and %1.").arg(duration()));
            }
        });
        connect(frame, &QPushButton::clicked, this, [this] { render(true); });
        connect(play_, &QPushButton::clicked, this, [this] {
            if (timer_.isActive()) stop();
            else {
                if (current_ >= duration()) set_tick(0);
                playback_start_ = current_;
                clock_.start();
                timer_.start(33);
                play_->setText("Pause");
            }
        });
        connect(&timer_, &QTimer::timeout, this, [this] {
            const auto next = std::min<AnimationTick>(duration(), playback_start_ + clock_.elapsed() * (animation_ticks_per_second / 1000));
            if (next >= duration()) stop();
            set_tick(next);
        });
        set_tick(0);
        if (!data_.clips.empty()) clips_->setCurrentIndex(1);
    }

    // The native fixture exercises the same controls and rendered frame as the dialog.
    QComboBox& clips() { return *clips_; }
    QSlider& timeline() { return *slider_; }
    QPushButton& play() { return *play_; }
    const QImage& pixels() const { return pixels_; }
    AnimationTick current_tick() const { return current_; }

private:
    static constexpr int width = 640, height = 360;

    AnimationTick duration() const {
        return clips_->currentIndex() > 0 ? data_.clips.at(static_cast<std::size_t>(clips_->currentIndex() - 1))->clip().duration : 0;
    }
    void stop() {
        timer_.stop();
        play_->setText("Play");
    }
    void set_tick(AnimationTick value) {
        current_ = value;
        const auto end = duration();
        const QSignalBlocker block(slider_);
        slider_->setValue(end ? static_cast<int>(value * 1000 / end) : 0);
        slider_->setEnabled(end > 0);
        play_->setEnabled(end > 0);
        tick_->setEnabled(end > 0);
        tick_->setText(QString::number(value));
        render(!framed_);
    }
    void render(bool reframe) {
        const auto index = clips_->currentIndex();
        data_.scene->animate_clip(index > 0 ? data_.clips.at(static_cast<std::size_t>(index - 1)) : nullptr, current_);
        data_.scene->prepare();
        if (!data_.scene->animation_error().isEmpty()) {
            failure(data_.scene->animation_error());
            return;
        }
        if (reframe) {
            BoundingBox2D bounds;
            for (const auto& item : data_.scene->items) {
                const auto item_bounds = render::bounds(item);
                if (!item_bounds.empty()) {
                    bounds.expand(item_bounds.minimum);
                    bounds.expand(item_bounds.maximum);
                }
            }
            camera_.frame(bounds);
            framed_ = !bounds.empty();
        }
        geometry_.rebuild(data_.scene->items);
        const auto result = offline_frame(*renderer_, geometry_, camera_, data_.scene->images, width, height, {0, 0, 0, 0});
        if (!result) {
            failure("Runtime frame render or readback failed.");
            return;
        }
        pixels_ = QImage(result->rgba.data(), width, height, QImage::Format_RGBA8888).copy();
        image_->setPixmap(QPixmap::fromImage(pixels_));
        status_->setText(data_.scene->items.empty() ? QStringLiteral("No drawable attachments at this tick.") :
            QStringLiteral("Tick %1 / %2 · %3 drawables").arg(current_).arg(duration()).arg(data_.scene->items.size()));
    }
    void failure(const QString& error) {
        stop();
        pixels_ = {};
        image_->clear();
        status_->setText(error);
    }

    PreviewData data_;
    std::unique_ptr<SceneRenderer> renderer_;
    render::Camera camera_{{}, {width, height}};
    render::Geometry geometry_;
    QImage pixels_;
    QComboBox* clips_{};
    QLabel* image_{};
    QLabel* status_{};
    QPushButton* play_{};
    QSlider* slider_{};
    QLineEdit* tick_{};
    QTimer timer_;
    QElapsedTimer clock_;
    AnimationTick current_{}, playback_start_{};
    bool framed_{};
};

} // namespace

void choose_runtime_preview(QWidget& owner) {
    const auto path = QFileDialog::getOpenFileName(&owner, "Preview Runtime Package", {},
        "Runtime packages (*.dynrt *.json *.bytes *.bin);;All files (*)");
    if (path.isEmpty()) return;
    auto preview = load_preview(path);
    if (!preview) {
        QMessageBox::warning(&owner, "Runtime Package Preview", preview.error());
        return;
    }
    auto renderer = make_offscreen_renderer();
    if (!renderer) {
        QMessageBox::warning(&owner, "Runtime Package Preview", "Cannot initialize an offscreen graphics device.");
        return;
    }
    RuntimePreview dialog(&owner, std::move(*preview), std::move(renderer));
    dialog.exec();
}

} // namespace foundation::editor

namespace foundation::editor {

int run_runtime_preview_smoke() {
    const auto fail = [](const char* detail) {
        qCritical("Runtime preview smoke: %s", detail);
        return 1;
    };
    QTemporaryDir files;
    if (!files.isValid()) return fail("temporary directory");
    const auto write = [&](const QString& name, QByteArrayView bytes) {
        QSaveFile file(files.filePath(name));
        return file.open(QIODevice::WriteOnly) && file.write(bytes.data(), bytes.size()) == bytes.size() && file.commit();
    };

    Project project;
    RegionDefinition region;
    region.dimensions = {30, 40};
    const auto ref = rig_transaction_ref;
    const auto result = project.execute(std::vector<ProjectCommand>{
        RegisterAsset{"missing-source.png", {}},
        CreateObject{"Preview rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", ref(1), {}, {}, BoneDefinition{}},
        CreateObject{"Slot", ref(2), {}, {}, SlotDefinition{0, "Art"}},
        CreateObject{"Art", ref(3), {}, {}, region, {}, 0},
        CreateObject{"Skin", ref(1), {}, {}, SkinDefinition{true, {{ref(3), "Art", ref(4)}}}},
        CreateObject{"Move", {}, {}, {}, AnimationDefinition{ref(1), 24000, 24, {}, {
            {ref(2), AnimationChannel::translation_x, {{1, 0, -8.}, {2, 24000, 8.}}}}}}});
    if (!result) return fail("independent authoring fixture");
    const auto asset = id_string(result->created_assets.front());
    const auto key = QString::fromStdString(asset.substr(0, 16) + ":" + asset.substr(16));
    const auto manifest = QStringLiteral(R"({"version":1,"pages":["page.png"],"regions":[
        {"asset":"%1","page":0,"x":1,"y":1,"width":4,"height":2,"sourceWidth":6,"sourceHeight":8,
         "trimX":2,"trimY":2,"trimWidth":2,"trimHeight":4,"rotatedClockwise":true}]})").arg(key).toUtf8();
    // Each solid 2x2 swatch has an opaque interior under linear filtering.
    // After unrotation red is above green. Blue is padding outside the crop.
    render::Image page{6, 4, std::vector<std::uint8_t>(96)};
    for (std::size_t i = 0; i < page.rgba.size(); i += 4) {
        page.rgba[i + 2] = 255;
        page.rgba[i + 3] = 255;
    }
    for (std::size_t y = 1; y <= 2; ++y) {
        for (std::size_t x = 1; x <= 4; ++x) {
            const auto at = (y * page.width + x) * 4;
            page.rgba[at] = x >= 3 ? 255 : 0;
            page.rgba[at + 1] = x < 3 ? 255 : 0;
            page.rgba[at + 2] = 0;
        }
    }
    const auto png = render::encode_png(page);
    if (png.empty() || !write("page.png", {reinterpret_cast<const char*>(png.data()), static_cast<qsizetype>(png.size())}) ||
        !write("atlas.json", manifest)) return fail("atlas fixture");

    auto renderer = make_offscreen_renderer();
    if (!renderer) return fail("native offscreen graphics device");
    std::array<QImage, 3> reference;
    for (const auto encoding : {RuntimeEncoding::json, RuntimeEncoding::binary}) {
        const bool binary = encoding == RuntimeEncoding::binary;
        const auto package = RuntimePackage::encode(project, result->created_objects.front(), "atlas.json", encoding);
        const auto name = binary ? "scene.bytes" : "scene.json";
        if (!package || !write(name, {package->data(), static_cast<qsizetype>(package->size())}))
            return fail("package export");
        auto preview = load_preview(files.filePath(name));
        if (!preview || preview->clips.size() != 1) return fail("package load");
        RuntimePreview dialog(nullptr, std::move(*preview), std::move(renderer));
        bool ok = false;
        const auto pixel_center = [](const QImage& image) -> std::optional<QPointF> {
            if (image.isNull()) { qCritical("Missing runtime framebuffer"); return {}; }
            qint64 sum_x{}, sum_y_red{}, sum_y_green{}, red{}, green{};
            int peak_alpha = 0;
            for (int y = 0; y < image.height(); ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    const auto pixel = image.pixelColor(x, y);
                    peak_alpha = std::max(peak_alpha, pixel.alpha());
                    if (pixel.blue() > 32 && pixel.alpha() > 32) {
                        qCritical() << "Unexpected atlas padding" << x << y << pixel;
                        return {};
                    }
                    if (pixel.red() > 240 && pixel.green() < 16 && pixel.alpha() == 255) {
                        sum_x += x;
                        sum_y_red += y;
                        ++red;
                    }
                    if (pixel.green() > 240 && pixel.red() < 16 && pixel.alpha() == 255) {
                        sum_y_green += y;
                        ++green;
                    }
                }
            }
            if (!red || !green || sum_y_red * green >= sum_y_green * red ||
                image.pixelColor(0, 0).alpha() != 0) {
                qCritical() << "Runtime texture oracle" << red << green << sum_y_red << sum_y_green
                            << image.pixelColor(0, 0) << "peak alpha" << peak_alpha;
                return {};
            }
            return QPointF(static_cast<double>(sum_x) / static_cast<double>(red),
                           static_cast<double>(sum_y_red) / static_cast<double>(red));
        };
        QTimer::singleShot(0, &dialog, [&] {
            std::array<QPointF, 3> centers;
            dialog.clips().setCurrentIndex(0);
            if (!pixel_center(dialog.pixels()) || !dialog.isVisible()) {
                qCritical() << "Runtime Setup preview visibility" << dialog.isVisible();
                dialog.reject();
                return;
            }
            dialog.clips().setCurrentIndex(1);
            for (std::size_t index = 0; index < centers.size(); ++index) {
                dialog.timeline().setValue(static_cast<int>(index) * 500);
                const auto center = pixel_center(dialog.pixels());
                if (!center || dialog.current_tick() != static_cast<AnimationTick>(index) * 12000) {
                    qCritical() << "Runtime tick expected/actual" << index * 12000 << dialog.current_tick();
                    dialog.reject();
                    return;
                }
                centers[index] = *center;
                if (binary && reference[index] != dialog.pixels()) {
                    qCritical() << "Binary/JSON framebuffer mismatch at tick" << dialog.current_tick();
                    dialog.reject();
                    return;
                }
                if (!binary) reference[index] = dialog.pixels();
            }
            // Setup bounds are 30x40, so framing at 360 pixels yields 7.38 px per world unit.
            for (std::size_t index = 1; index < centers.size(); ++index) {
                const auto dx = centers[index].x() - centers[index - 1].x();
                if (std::abs(dx - 59.04) > 1.0 || std::abs(centers[index].y() - centers[0].y()) > 0.1) {
                    qCritical() << "Unexpected runtime displacement" << dx << centers[index];
                    dialog.reject();
                    return;
                }
            }
            dialog.timeline().setValue(0);
            dialog.play().click();
            QTimer::singleShot(180, &dialog, [&] {
                ok = dialog.current_tick() > 0 && pixel_center(dialog.pixels()).has_value();
                if (!ok) qCritical() << "Runtime playback failed to advance" << dialog.current_tick();
                dialog.play().click();
                dialog.accept();
            });
        });
        dialog.exec();
        if (!ok || read_bytes(files.filePath(name)) != QByteArrayView(package->data(), static_cast<qsizetype>(package->size())))
            return fail(binary ? "binary preview or immutable bytes" : "JSON preview or immutable bytes");
        qInfo("Runtime preview %s Setup, scrub, rendered texture and playback verified", binary ? "binary" : "JSON");
        if (!binary) {
            renderer = make_offscreen_renderer();
            if (!renderer) return fail("second graphics device");
        }
    }
    if (!write("broken.bytes", "DYNRT1\ninvalid") || load_preview(files.filePath("broken.bytes")))
        return fail("malformed package accepted");
    auto invalid_manifest = manifest;
    invalid_manifest.replace("\"x\":1", "\"x\":5");
    if (!write("atlas.json", invalid_manifest) || load_preview(files.filePath("scene.json")) ||
        !write("atlas.json", manifest)) return fail("out-of-page atlas region accepted");
    if (!QFile::remove(files.filePath("page.png")) || load_preview(files.filePath("scene.json")))
        return fail("missing atlas page accepted");
    if (QFileInfo::exists(files.filePath("missing-source.png"))) return fail("wrote source artwork");
    qInfo("PRO-069 independent runtime preview verified");
    return 0;
}

} // namespace foundation::editor
