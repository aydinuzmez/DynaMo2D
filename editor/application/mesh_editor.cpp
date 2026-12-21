#include "dock_tab_header.hpp"
#include "mesh_editor.hpp"

#include "animation_panel.hpp"
#include "menu_organizer.hpp"
#include "renderer/png.hpp"
#include <foundation/deformation.hpp>
#include <foundation/skeleton.hpp>
#include <QPainterPath>
#include <foundation/project_format.hpp>
#include <QCheckBox>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDockWidget>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFile>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QPointer>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QTimer>
#include <QTemporaryDir>
#include <QToolButton>
#include <QSlider>
#include <algorithm>

namespace foundation {
namespace {

enum class MeshCanvasTool { weights, vertex, edge, face, uv, ffd_move, ffd_rotate, ffd_scale };

class WeightCanvas final : public QWidget {
  public:
    WeightCanvas(QWidget& parent, Viewport& viewport, ObjectId mesh, QLabel& status)
        : QWidget(&parent), viewport_(viewport), mesh_(mesh), status_(status) {
        setMinimumSize(360, 280);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
    }

    ObjectId bone;
    WeightPaintMode mode{};
    MeshCanvasTool tool{};
    std::optional<MeshFaceId> selected_face;
    std::map<MeshVertexId, std::pair<ObjectId, Vector2>> ffd;
    std::function<void(std::vector<AnimationPreviewValue>)> deform;
    bool soft_selection = false;
    bool weights_only = false;
    [[nodiscard]] bool ffd_tool() const { return tool >= MeshCanvasTool::ffd_move; }
    double brush_size = 18;
    double strength = 0.25;
    double falloff = 1;
    std::set<ObjectId> locked;
    std::function<void()> committed;
    std::function<void(EditMeshVertices, EditContext)> commit_weights;
    std::set<MeshVertexId> selected;

    QPointF location(MeshVertexId id) const {
        const auto vertex = std::ranges::find(geometry_.vertices, id, &MeshVertex::id);
        return vertex == geometry_.vertices.end() ? QPointF{} : display(position(*vertex), view());
    }
    void geometry(MeshDefinition value) {
        geometry_ = std::move(value);
        selected_face.reset();
        cancel();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(31, 35, 43));
        painter.setRenderHint(QPainter::Antialiasing);
        std::map<MeshVertexId, const MeshVertex*> vertices;
        for (const auto& vertex : geometry_.vertices)
            vertices.emplace(vertex.id, &vertex);
        const auto mapping = view();
        const auto location = [&](const MeshVertex& vertex) {
            return display(position(vertex) + preview_delta(vertex), mapping);
        };
        painter.setPen(QColor(119, 130, 143));
        for (const auto& face : geometry_.triangles) {
            QPolygonF triangle;
            for (const auto corner : face.vertices)
                triangle << location(*vertices.at(corner));
            painter.setBrush(selected_face && face.id == *selected_face ? QColor(75, 145, 193, 100) : QColor(Qt::transparent));
            painter.drawPolygon(triangle);
            if (tool == MeshCanvasTool::edge) {
                painter.setPen(QPen(QColor(222, 181, 90), 2));
                for (std::size_t edge = 0; edge < face.vertices.size(); ++edge)
                    if (selected.contains(face.vertices[edge]) && selected.contains(face.vertices[(edge + 1) % 3]))
                        painter.drawLine(triangle[static_cast<qsizetype>(edge)],
                                         triangle[static_cast<qsizetype>((edge + 1) % 3)]);
                painter.setPen(QColor(119, 130, 143));
            }
        }
        for (const auto& vertex : geometry_.vertices) {
            const auto* values = &vertex.influences;
            if (const auto edit = stroke_edits_.find(vertex.id); edit != stroke_edits_.end())
                values = &edit->second;
            double sum = 0, value = 0;
            for (const auto& influence : *values) {
                sum += influence.weight;
                if (influence.bone == bone)
                    value = influence.weight;
            }
            const auto intensity = sum > 0 ? std::clamp(value / sum, 0.0, 1.0) : 0;
            painter.setBrush(QColor::fromHsvF(static_cast<float>(0.66 * (1 - intensity)), 0.8F, 0.95F));
            painter.setPen(selected.contains(vertex.id) ? Qt::white : Qt::black);
            const auto radius = selected.contains(vertex.id) ? 5 : 3;
            painter.drawEllipse(location(vertex), radius, radius);
        }
        if (hover_ && tool == MeshCanvasTool::weights) {
            painter.setPen(QColor(224, 231, 235, 180));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(*hover_, brush_size * mapping.scale, brush_size * mapping.scale);
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton)
            return;
        setFocus();
        context_ = {viewport_.document().id(), viewport_.document().revision()};
        if (tool != MeshCanvasTool::weights) {
            select_at(event->position(), event->modifiers().testFlag(Qt::ShiftModifier));
            if (!selected.empty() && !weights_only) {
                drag_begin_ = event->position();
                drag_scale_ = view().scale;
                for (const auto& vertex : geometry_.vertices)
                    if (selected.contains(vertex.id))
                        drag_selected_.push_back(position(vertex));
            }
            update();
        } else if (bone) {
            stroke_ = geometry_;
            dab(event->position());
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        hover_ = event->position();
        if (event->buttons().testFlag(Qt::LeftButton)) {
            if (stroke_)
                dab(event->position());
            if (drag_begin_) {
                const auto delta = event->position() - *drag_begin_;
                const auto scale = drag_scale_;
                if (drag_delta_ != Vector2{} || std::hypot(delta.x(), delta.y()) >= 3)
                    drag_delta_ = {delta.x() / scale, y_sign() * delta.y() / scale};
            }
        }
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || (!stroke_ && !drag_begin_))
            return;
        if (ffd_tool()) {
            std::vector<AnimationPreviewValue> changed;
            for (const auto& vertex : geometry_.vertices) {
                const auto binding = ffd.find(vertex.id);
                if (binding == ffd.end())
                    continue;
                const auto offset = binding->second.second + preview_delta(vertex);
                if (offset.x != binding->second.second.x)
                    changed.push_back({binding->second.first, AnimationChannel::ffd_x, offset.x});
                if (offset.y != binding->second.second.y)
                    changed.push_back({binding->second.first, AnimationChannel::ffd_y, offset.y});
            }
            cancel();
            if (!changed.empty() && deform)
                deform(std::move(changed));
            return;
        }
        EditMeshVertices command{mesh_, geometry_.topology_revision, {}};
        if (stroke_) {
            for (const auto& [vertex, weights] : stroke_edits_)
                command.edits.push_back({vertex, {}, {}, weights});
        } else if (drag_delta_ != Vector2{}) {
            for (const auto& vertex : geometry_.vertices) {
                if (!selected.contains(vertex.id))
                    continue;
                if (tool == MeshCanvasTool::uv)
                    command.edits.push_back({vertex.id, {}, vertex.uv + drag_delta_, {}});
                else
                    command.edits.push_back({vertex.id, vertex.position + drag_delta_, {}, {}});
            }
        }
        cancel();
        if (command.edits.empty())
            return;
        if (commit_weights) {
            commit_weights(std::move(command), context_);
            return;
        }
        const auto result = viewport_.document().execute(command, context_);
        if (!result)
            status_.setText(QString::fromStdString(result.error().detail));
        else {
            status_.clear();
            viewport_.redraw();
            committed();
        }
    }
    void leaveEvent(QEvent*) override {
        hover_.reset();
        update();
    }
    void focusOutEvent(QFocusEvent* event) override {
        cancel();
        QWidget::focusOutEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape && (stroke_ || drag_begin_)) {
            cancel();
            event->accept();
        } else {
            QWidget::keyPressEvent(event);
        }
    }

  private:
    struct Mapping { Vector2 center; double scale; };
    Vector2 position(const MeshVertex& vertex) const {
        if (tool == MeshCanvasTool::uv)
            return vertex.uv;
        if (ffd_tool())
            if (const auto found = ffd.find(vertex.id); found != ffd.end())
                return vertex.position + found->second.second;
        return vertex.position;
    }
    Vector2 preview_delta(const MeshVertex& vertex) const {
        if (!ffd_tool())
            return selected.contains(vertex.id) ? drag_delta_ : Vector2{};
        if (drag_delta_ == Vector2{} || !ffd.contains(vertex.id))
            return {};
        double factor = selected.contains(vertex.id) ? 1 : 0;
        if (soft_selection && factor == 0)
            for (const auto nearby : drag_selected_) {
                const auto d = position(vertex) - nearby;
                factor = std::max(factor, std::pow(std::max(0.0, 1 - std::hypot(d.x, d.y) / brush_size), falloff));
            }
        if (factor == 0 || tool == MeshCanvasTool::ffd_move)
            return drag_delta_ * factor;
        if (drag_selected_.empty())
            return {};
        Vector2 pivot{};
        for (const auto& selected_position : drag_selected_)
            pivot = pivot + selected_position;
        pivot = pivot * (1.0 / static_cast<double>(drag_selected_.size()));
        const auto relative = position(vertex) - pivot;
        const auto mouse = drag_delta_.x * drag_scale_;
        Matrix2 matrix;
        if (tool == MeshCanvasTool::ffd_rotate)
            matrix = Transform2D::from_components({}, mouse / 70).linear;
        else {
            const auto scale = std::exp(std::clamp(mouse / 100, -3.0, 3.0));
            matrix = {scale, 0, 0, scale};
        }
        return (matrix * relative - relative) * factor;
    }
    double y_sign() const { return tool == MeshCanvasTool::uv ? 1 : -1; }
    Mapping view() const {
        if (tool == MeshCanvasTool::uv)
            return {{0.5, 0.5}, static_cast<double>(std::min(width(), height()) - 24)};
        BoundingBox2D bounds;
        for (const auto& vertex : geometry_.vertices)
            bounds.expand(position(vertex));
        const auto size = bounds.maximum - bounds.minimum;
        return {(bounds.minimum + bounds.maximum) * 0.5,
                std::min((width() - 24) / std::max(1.0, size.x), (height() - 24) / std::max(1.0, size.y))};
    }
    QPointF display(Vector2 point, Mapping mapping) const {
        const auto local = (point - mapping.center) * mapping.scale;
        return {width() * 0.5 + local.x, height() * 0.5 + y_sign() * local.y};
    }
    void select_at(QPointF at, bool additive) {
        if (!additive)
            selected.clear();
        selected_face.reset();
        const auto mapping = view();
        std::map<MeshVertexId, QPointF> points;
        for (const auto& vertex : geometry_.vertices)
            points.emplace(vertex.id, display(position(vertex), mapping));
        const auto squared = [](QPointF p) { return QPointF::dotProduct(p, p); };
        double best = 8 * 8;
        if (tool == MeshCanvasTool::vertex || tool == MeshCanvasTool::uv || ffd_tool()) {
            MeshVertexId pick;
            for (const auto& [id, point] : points) {
                if (ffd_tool() && !ffd.contains(id)) continue;
                const auto distance = squared(point - at);
                if (distance < best) {
                    best = distance;
                    pick = id;
                }
            }
            if (pick) {
                if (additive && selected.contains(pick)) selected.erase(pick);
                else selected.insert(pick);
            }
        } else if (tool == MeshCanvasTool::edge) {
            std::array<MeshVertexId, 2> pick{};
            for (const auto& face : geometry_.triangles)
                for (std::size_t i = 0; i < face.vertices.size(); ++i) {
                    const auto a = face.vertices[i], b = face.vertices[(i + 1) % 3];
                    const auto line = points.at(b) - points.at(a);
                    if (squared(line) == 0) continue;
                    const auto relative = at - points.at(a);
                    const auto t = std::clamp(QPointF::dotProduct(relative, line) / squared(line), 0.0, 1.0);
                    const auto distance = squared(relative - line * t);
                    if (distance < best) {
                        best = distance;
                        pick = {a, b};
                    }
                }
            if (pick[0]) {
                selected.insert(pick[0]);
                selected.insert(pick[1]);
            }
        } else {
            for (auto face = geometry_.triangles.rbegin(); face != geometry_.triangles.rend(); ++face) {
                QPolygonF polygon;
                for (const auto vertex : face->vertices)
                    polygon << points.at(vertex);
                if (polygon.containsPoint(at, Qt::OddEvenFill)) {
                    selected_face = face->id;
                    selected.insert(face->vertices.begin(), face->vertices.end());
                    break;
                }
            }
        }
    }
    void dab(QPointF at) {
        const auto mapping = view();
        const auto center = mapping.center + Vector2{(at.x() - width() * 0.5) / mapping.scale,
                                                     (height() * 0.5 - at.y()) / mapping.scale};
        if (last_center_) {
            const auto delta = center - *last_center_;
            if (std::hypot(delta.x, delta.y) < std::max(brush_size * 0.12, 0.01))
                return;
        }
        last_center_ = center;
        const std::array dabs{WeightDab{center, brush_size, strength, falloff}};
        const std::vector<ObjectId> locks(locked.begin(), locked.end());
        auto edit = paint_mesh_weights(mesh_, *stroke_, bone, mode, dabs, locks);
        if (edit) {
            for (auto& vertex : edit->edits) {
                const auto at_vertex = std::ranges::find(stroke_->vertices, vertex.vertex, &MeshVertex::id);
                at_vertex->influences = *vertex.influences;
                stroke_edits_.insert_or_assign(vertex.vertex, std::move(*vertex.influences));
            }
            viewport_.preview_weights(mesh_, geometry_.topology_revision, bone, center, brush_size, stroke_edits_);
            status_.clear();
        } else {
            cancel();
            status_.setText(QString::fromStdString(edit.error().detail));
        }
        update();
    }
    void cancel() {
        if (stroke_) viewport_.clear_weight_preview();
        stroke_.reset();
        stroke_edits_.clear();
        last_center_.reset();
        drag_begin_.reset();
        drag_delta_ = {};
        drag_selected_.clear();
        update();
    }
    Viewport& viewport_;
    ObjectId mesh_;
    QLabel& status_;
    MeshDefinition geometry_;
    EditContext context_;
    std::optional<QPointF> hover_, drag_begin_;
    Vector2 drag_delta_;
    double drag_scale_ = 1;
    std::vector<Vector2> drag_selected_;
    std::optional<Vector2> last_center_;
    std::optional<MeshDefinition> stroke_;
    std::map<MeshVertexId, std::vector<MeshInfluence>> stroke_edits_;
};

class PropertyDialog {
  public:
    PropertyDialog(QMainWindow& owner, QString title) : dialog_(&owner), form_(&dialog_) {
        dialog_.setWindowTitle(std::move(title));
    }
    QDoubleSpinBox* number(QString label, double value, double minimum = -1000000, double maximum = 1000000) {
        auto* field = new QDoubleSpinBox(&dialog_);
        field->setDecimals(5);
        field->setRange(minimum, maximum);
        field->setValue(value);
        form_.addRow(std::move(label), field);
        return field;
    }
    QSpinBox* integer(QString label, int value, int minimum, int maximum) {
        auto* field = new QSpinBox(&dialog_);
        field->setRange(minimum, maximum);
        field->setValue(value);
        form_.addRow(std::move(label), field);
        return field;
    }
    QCheckBox* check(QString label, bool value) {
        auto* field = new QCheckBox(&dialog_);
        field->setChecked(value);
        form_.addRow(std::move(label), field);
        return field;
    }
    QComboBox* options(QString label, QStringList values, int index) {
        auto* field = new QComboBox(&dialog_);
        field->addItems(values);
        field->setCurrentIndex(index);
        form_.addRow(std::move(label), field);
        return field;
    }
    QLineEdit* text(QString label, QString value) {
        auto* field = new QLineEdit(std::move(value), &dialog_);
        form_.addRow(std::move(label), field);
        return field;
    }
    void add(QWidget* widget) { form_.addRow(widget); }
    void show_row(QWidget* widget, bool visible) { form_.setRowVisible(widget, visible); }
    [[nodiscard]] bool accept() {
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog_);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog_, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog_, &QDialog::reject);
        form_.addRow(buttons);
        return dialog_.exec() == QDialog::Accepted;
    }

  private:
    QDialog dialog_;
    QFormLayout form_;
};

class WarpCanvas final : public QWidget {
  public:
    WarpCanvas(WarpGrid grid, WarpPointDefinition point, QDoubleSpinBox& x, QDoubleSpinBox& y)
        : grid_(grid), point_(point), x_(x), y_(y) {
        setMinimumSize(340, 260);
        QObject::connect(&x_, &QDoubleSpinBox::valueChanged, this, [this] { update(); });
        QObject::connect(&y_, &QDoubleSpinBox::valueChanged, this, [this] { update(); });
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(31, 35, 43));
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QColor(92, 106, 122));
        for (std::uint32_t y = 0; y < grid_.rows; ++y)
            painter.drawLine(screen(rest(0, y)), screen(rest(grid_.columns - 1, y)));
        for (std::uint32_t x = 0; x < grid_.columns; ++x)
            painter.drawLine(screen(rest(x, 0)), screen(rest(x, grid_.rows - 1)));
        painter.setPen(QPen(QColor(135, 223, 218), 2));
        const auto target = rest(point_.column, point_.row);
        const auto moved = screen(target + Vector2{x_.value(), y_.value()});
        painter.drawLine(screen(target), moved);
        painter.setBrush(QColor(135, 223, 218));
        painter.drawEllipse(moved, 6, 6);
    }
    void mousePressEvent(QMouseEvent* event) override {
        const auto target = screen(rest(point_.column, point_.row) + Vector2{x_.value(), y_.value()});
        if (event->button() == Qt::LeftButton && QLineF(target, event->position()).length() <= 12) {
            start_ = event->position();
            original_ = {x_.value(), y_.value()};
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!start_ || !event->buttons().testFlag(Qt::LeftButton))
            return;
        const auto delta = event->position() - *start_;
        x_.setValue(original_.x + delta.x() / scale());
        y_.setValue(original_.y - delta.y() / scale());
    }
    void mouseReleaseEvent(QMouseEvent*) override { start_.reset(); }

  private:
    Vector2 rest(std::uint32_t column, std::uint32_t row) const {
        return {std::lerp(grid_.minimum.x, grid_.maximum.x, static_cast<double>(column) / (grid_.columns - 1)),
                std::lerp(grid_.minimum.y, grid_.maximum.y, static_cast<double>(row) / (grid_.rows - 1))};
    }
    double scale() const {
        const auto size = grid_.maximum - grid_.minimum;
        return std::min((width() - 56) / size.x, (height() - 56) / size.y);
    }
    QPointF screen(Vector2 value) const {
        const auto center = (grid_.minimum + grid_.maximum) * 0.5;
        const auto delta = (value - center) * scale();
        return {width() * 0.5 + delta.x, height() * 0.5 - delta.y};
    }
    WarpGrid grid_;
    WarpPointDefinition point_;
    QDoubleSpinBox& x_;
    QDoubleSpinBox& y_;
    std::optional<QPointF> start_;
    Vector2 original_;
};

class LatticeEditor final : public QWidget {
  public:
    struct Point { ObjectId object; Vector2 initial, value; };
    LatticeEditor(WarpGrid grid, std::vector<Point> points, bool animate)
        : grid_(grid), points_(std::move(points)), animate_(animate) {
        setMinimumSize(420, 340);
        setFocusPolicy(Qt::StrongFocus);
    }
    const std::vector<Point>& points() const { return points_; }
    int mode{};
    double radius{};
    double falloff = 1;
    void reset_selected() {
        for (const auto index : selection_)
            points_[index].value = {};
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(31, 35, 43));
        painter.setRenderHint(QPainter::Antialiasing);
        const auto stride = grid_.columns;
        painter.setPen(QColor(65, 75, 88));
        for (std::uint32_t y = 0; y < grid_.rows; ++y)
            painter.drawLine(screen(rest(y * stride)), screen(rest(y * stride + stride - 1)));
        for (std::uint32_t x = 0; x < stride; ++x)
            painter.drawLine(screen(rest(x)), screen(rest((grid_.rows - 1) * stride + x)));
        painter.setPen(QColor(125, 146, 161));
        for (std::size_t i = 0; i < points_.size(); ++i) {
            const auto point = screen(position(i));
            if (i % stride + 1 < stride)
                painter.drawLine(point, screen(position(i + 1)));
            if (i + stride < points_.size())
                painter.drawLine(point, screen(position(i + stride)));
        }
        painter.setPen(Qt::NoPen);
        for (std::size_t i = 0; i < points_.size(); ++i) {
            const bool picked = selection_.contains(i);
            painter.setBrush(picked ? QColor(236, 192, 93) :
                         (points_[i].object || !animate_) ? QColor(123, 211, 217) : QColor(100, 106, 118));
            painter.drawEllipse(screen(position(i)), picked ? 6 : 4, picked ? 6 : 4);
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton)
            return;
        setFocus();
        const auto at = event->position();
        const bool additive = event->modifiers().testFlag(Qt::ShiftModifier);
        std::optional<std::size_t> nearest;
        double distance = 100;
        for (std::size_t i = 0; i < points_.size(); ++i) {
            if (animate_ && !points_[i].object)
                continue;
            const auto delta = screen(position(i)) - at;
            const auto squared = QPointF::dotProduct(delta, delta);
            if (squared < distance) { nearest = i; distance = squared; }
        }
        if (!additive && (!nearest || !selection_.contains(*nearest)))
            selection_.clear();
        if (nearest) {
            if (additive && selection_.contains(*nearest)) selection_.erase(*nearest);
            else selection_.insert(*nearest);
        }
        if (!selection_.empty() && nearest) {
            start_ = at;
            pivot_ = {};
            for (const auto index : selection_)
                pivot_ = pivot_ + position(index);
            pivot_ = pivot_ * (1.0 / static_cast<double>(selection_.size()));
            drag_weights_.assign(points_.size(), 0);
            for (std::size_t i = 0; i < points_.size(); ++i) {
                if (selection_.contains(i))
                    drag_weights_[i] = 1;
                else if (radius > 0 && (!animate_ || points_[i].object))
                    for (const auto index : selection_) {
                        const auto d = position(i) - position(index);
                        drag_weights_[i] = std::max(drag_weights_[i],
                            std::pow(std::max(0.0, 1 - std::hypot(d.x, d.y) / radius), falloff));
                    }
            }
        }
        update();
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!start_ || !event->buttons().testFlag(Qt::LeftButton))
            return;
        const auto d = event->position() - *start_;
        drag_ = {d.x(), d.y()};
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (!start_ || event->button() != Qt::LeftButton)
            return;
        for (std::size_t i = 0; i < points_.size(); ++i)
            points_[i].value = points_[i].value + delta(i);
        cancel_drag();
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape && start_) {
            cancel_drag();
            event->accept();
        } else {
            QWidget::keyPressEvent(event);
        }
    }
    void focusOutEvent(QFocusEvent* event) override {
        cancel_drag();
        QWidget::focusOutEvent(event);
    }

  private:
    void cancel_drag() {
        start_.reset();
        drag_weights_.clear();
        drag_ = {};
        update();
    }
    Vector2 rest(std::size_t index) const {
        const auto column = index % grid_.columns;
        const auto row = index / grid_.columns;
        return {std::lerp(grid_.minimum.x, grid_.maximum.x, static_cast<double>(column) / (grid_.columns - 1)),
                std::lerp(grid_.minimum.y, grid_.maximum.y, static_cast<double>(row) / (grid_.rows - 1))};
    }
    double scale() const {
        const auto size = grid_.maximum - grid_.minimum;
        return std::min((width() - 64) / size.x, (height() - 64) / size.y);
    }
    QPointF screen(Vector2 value) const {
        const auto relative = (value - (grid_.minimum + grid_.maximum) * 0.5) * scale();
        return {width() * 0.5 + relative.x, height() * 0.5 - relative.y};
    }
    Vector2 position(std::size_t index) const { return rest(index) + points_[index].value + delta(index); }
    Vector2 delta(std::size_t index) const {
        if (drag_weights_.empty() || drag_weights_[index] == 0)
            return {};
        if (mode == 0)
            return Vector2{drag_.x / scale(), -drag_.y / scale()} * drag_weights_[index];
        const auto local = rest(index) + points_[index].value - pivot_;
        const auto value = std::exp(std::clamp(drag_.x / 100, -3.0, 3.0));
        const auto moved = mode == 1 ? Transform2D::from_components({}, drag_.x / 70).linear * local : local * value;
        return (moved - local) * drag_weights_[index];
    }
    WarpGrid grid_;
    std::vector<Point> points_;
    bool animate_;
    std::set<std::size_t> selection_;
    std::optional<QPointF> start_;
    Vector2 pivot_, drag_;
    std::vector<double> drag_weights_;
};

void edit_lattice(QMainWindow& window, Viewport& viewport, AnimationPanel& animation, const ObjectRecord& selected) {
    const auto warp = std::get_if<WarpDefinition>(&selected.rig);
    if (!warp)
        return;
    auto& project = viewport.document();
    const EditContext context{project.id(), project.revision()};
    const bool animate = animation.is_animating();
    const auto& grid = warp->grid;
    std::vector<LatticeEditor::Point> points(static_cast<std::size_t>(grid.columns) * grid.rows);
    for (const auto id : project.children(selected.id)) {
        const auto child = project.object(id);
        if (const auto point = child ? std::get_if<WarpPointDefinition>(&child->rig) : nullptr) {
            auto offset = point->offset;
            if (animate) {
                offset.x = animation.deformation_value(id, AnimationChannel::warp_point_x, offset.x);
                offset.y = animation.deformation_value(id, AnimationChannel::warp_point_y, offset.y);
            }
            points[static_cast<std::size_t>(point->row) * grid.columns + point->column] = {id, offset, offset};
        }
    }

    PropertyDialog dialog(window, QStringLiteral("Edit Warp Lattice"));
    auto* canvas = new LatticeEditor(grid, std::move(points), animate);
    auto* mode = dialog.options("Manipulation", {"Move", "Rotate", "Scale"}, 0);
    auto* radius = dialog.number("Soft radius", 0, 0, 100000);
    auto* falloff = dialog.number("Falloff", 1, 0.01, 100);
    auto* reset = new QPushButton(QStringLiteral("Reset Selected Points"), canvas);
    dialog.add(canvas);
    dialog.add(reset);
    QObject::connect(mode, &QComboBox::currentIndexChanged, canvas, [canvas](int value) { canvas->mode = value; });
    QObject::connect(radius, &QDoubleSpinBox::valueChanged, canvas, [canvas](double value) { canvas->radius = value; });
    QObject::connect(falloff, &QDoubleSpinBox::valueChanged, canvas, [canvas](double value) { canvas->falloff = value; });
    QObject::connect(reset, &QPushButton::clicked, canvas, [canvas] { canvas->reset_selected(); });
    if (!dialog.accept())
        return;

    std::vector<ProjectCommand> commands;
    std::vector<AnimationPreviewValue> keys;
    for (std::size_t index = 0; index < canvas->points().size(); ++index) {
        const auto& point = canvas->points()[index];
        if (point.value == point.initial)
            continue;
        if (animate) {
            if (point.value.x != point.initial.x) keys.push_back({point.object, AnimationChannel::warp_point_x, point.value.x});
            if (point.value.y != point.initial.y) keys.push_back({point.object, AnimationChannel::warp_point_y, point.value.y});
            continue;
        }
        const WarpPointDefinition edited{static_cast<std::uint32_t>(index % grid.columns),
                                         static_cast<std::uint32_t>(index / grid.columns), point.value};
        if (point.object) commands.emplace_back(UpdateRig{point.object, edited});
        else commands.emplace_back(CreateObject{"Warp Control Point", selected.id, {}, {}, edited});
    }
    if (!keys.empty())
        animation.stage_deformation(keys);
    if (!commands.empty()) {
        const auto result = project.execute(commands, context);
        if (!result)
            QMessageBox::warning(&window, QStringLiteral("Warp Lattice"), QString::fromStdString(result.error().detail));
        else
            viewport.redraw();
    }
}

std::optional<WarpGrid> grid_for(const Project& project, const ObjectRecord& point) {
    const auto parent = project.object(point.parent);
    if (const auto* warp = parent ? std::get_if<WarpDefinition>(&parent->rig) : nullptr)
        return warp->grid;
    return {};
}

void edit_animation_property(QMainWindow& window, Viewport& viewport, AnimationPanel& animation,
                             const ObjectRecord& selected) {
    PropertyDialog dialog(window, QStringLiteral("Animate Deformation"));
    struct Field { AnimationChannel channel; QDoubleSpinBox* input; double original; };
    std::vector<Field> fields;
    const auto add = [&](AnimationChannel channel, double setup, double min = -1000000, double max = 1000000) {
        const auto input = dialog.number(QString::fromLatin1(animation_channel_info(channel).label),
                                         animation.deformation_value(selected.id, channel, setup), min, max);
        fields.push_back({channel, input, input->value()});
        return input;
    };
    const auto& definition = selected.rig;
    using enum AnimationChannel;
    const auto* control = std::get_if<ControlDefinition>(&definition);
    if (const auto* ffd = std::get_if<FfdVertexDefinition>(&definition)) {
        add(ffd_x, ffd->offset.x);
        add(ffd_y, ffd->offset.y);
    } else if (const auto* warp = std::get_if<WarpDefinition>(&definition)) {
        add(warp_strength, warp->strength, 0, 1);
    } else if (const auto* point = std::get_if<WarpPointDefinition>(&definition)) {
        auto* x = add(warp_point_x, point->offset.x);
        auto* y = add(warp_point_y, point->offset.y);
        if (const auto grid = grid_for(viewport.document(), selected))
            dialog.add(new WarpCanvas(*grid, *point, *x, *y));
    } else if (const auto* stack = std::get_if<StackStrengthDefinition>(&definition)) {
        const auto parent = viewport.document().object(selected.parent);
        if (const auto mesh = parent ? std::get_if<MeshDefinition>(&parent->rig) : nullptr) {
            const auto operation = std::ranges::find(mesh->stack, stack->operation, &DeformerOperation::id);
            if (operation != mesh->stack.end())
                add(stack_strength, operation->strength, 0, 1);
        }
    } else if (control) {
        auto* input = add(control_value, control->value, control->clamp ? control->minimum : -1000000,
                          control->clamp ? control->maximum : 1000000);
        if (control->kind != ControlValueKind::scalar)
            input->setDecimals(0);
    }
    if (fields.empty() || !dialog.accept())
        return;
    std::vector<AnimationPreviewValue> changes;
    for (const auto& field : fields)
        if (field.input->value() != field.original)
            changes.push_back({selected.id, field.channel, field.input->value()});
    if (!changes.empty())
        animation.stage_deformation(changes);
}

bool apply_property(QMainWindow& window, Viewport& viewport, ProjectCommand command, EditContext context) {
    const auto result = viewport.document().execute(command, context);
    if (!result)
        QMessageBox::warning(&window, QStringLiteral("Deformation"), QString::fromStdString(result.error().detail));
    else {
        if (!result->created_objects.empty())
            viewport.select_object(result->created_objects.front());
        viewport.redraw();
    }
    return result.has_value();
}

std::optional<ObjectId> control_owner(Viewport& viewport, bool edit) {
    if (viewport.authoring_pose() || viewport.selected_objects().size() != 1) return {};
    const auto& project = viewport.document();
    const auto selected = project.object(viewport.selected_object());
    if (!selected) return {};
    const bool control = std::holds_alternative<ControlDefinition>(selected->rig);
    if (!control && (edit || !std::holds_alternative<SkeletonDefinition>(selected->rig))) return {};
    const auto owner = control ? selected->parent : selected->id;
    const auto actor = project.object(viewport.previewed_character());
    const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
    if (link && (link->external || link->skeleton != owner)) return {};
    return owner;
}

void author_control(QMainWindow& window, Viewport& viewport, const input::ActionRegistry& registry, bool edit) {
    const auto owner = control_owner(viewport, edit);
    if (!owner) return;
    const auto selected = viewport.document().object(viewport.selected_object());
    auto definition = edit ? std::get<ControlDefinition>(selected->rig) : ControlDefinition{};
    const auto original_kind = definition.kind;
    const auto session = viewport.project_session();
    const auto character = viewport.previewed_character();
    const EditContext context{viewport.document().id(), viewport.document().revision()};
    PropertyDialog fields(window, edit ? QStringLiteral("Edit Rig Control") : QStringLiteral("Add Rig Control"));
    const auto original_name = edit ? QString::fromStdString(selected->name) : QString{};
    const auto original_group = QString::fromStdString(definition.group);
    auto* name = fields.text("Name", original_name);
    auto* group = fields.text("Group", original_group);
    auto* type = fields.options("Type", {"Scalar", "Boolean", "Discrete"}, static_cast<int>(definition.kind));
    const int pair_index = type->count();
    if (!edit) type->addItem(QStringLiteral("2D Vector (paired scalars)"));
    auto* value = fields.number("Setup value / X", definition.value);
    auto* value_y = fields.number("Setup Y", 0);
    value_y->setObjectName("rig.control.vector-y");
    auto* toggle = fields.check("Setup value", definition.value >= 0.5);
    auto* minimum = fields.number("Minimum", definition.minimum);
    auto* maximum = fields.number("Maximum", definition.maximum);
    auto* clamp = fields.check("Clamp", definition.clamp);
    name->setObjectName("rig.control.name");
    group->setObjectName("rig.control.group");
    type->setObjectName("rig.control.kind");
    value->setObjectName("rig.control.value");
    toggle->setObjectName("rig.control.boolean");
    minimum->setObjectName("rig.control.minimum");
    maximum->setObjectName("rig.control.maximum");
    const auto update_type = [&] {
        const auto index = type->currentIndex();
        const bool boolean = index == static_cast<int>(ControlValueKind::boolean);
        fields.show_row(value_y, index == pair_index);
        fields.show_row(toggle, boolean);
        for (auto* field : {value, minimum, maximum}) {
            fields.show_row(field, !boolean);
            field->setDecimals(index == static_cast<int>(ControlValueKind::discrete) ? 0 : 5);
        }
        fields.show_row(clamp, !boolean);
    };
    update_type();
    const std::array displayed{value->value(), minimum->value(), maximum->value()};
    QObject::connect(type, &QComboBox::currentIndexChanged, type, update_type);
    if (!fields.accept() || registry.mode() != input::EditorMode::setup || viewport.project_session() != session ||
        viewport.previewed_character() != character || viewport.selected_object() != selected->id ||
        control_owner(viewport, edit) != owner) return;

    const auto authored_name = edit && name->text() == original_name ? selected->name : name->text().trimmed().toStdString();
    if (authored_name.empty()) {
        QMessageBox::warning(&window, QStringLiteral("Rig Controls"), QStringLiteral("Enter a control name."));
        return;
    }
    if (group->text() != original_group) definition.group = group->text().trimmed().toStdString();
    const bool pair = type->currentIndex() == pair_index;
    definition.kind = pair ? ControlValueKind::scalar : static_cast<ControlValueKind>(type->currentIndex());
    if (definition.kind == ControlValueKind::boolean) {
        definition.value = toggle->isChecked() ? 1 : 0;
        definition.minimum = 0;
        definition.maximum = 1;
    } else {
        const auto field_value = [&](const QDoubleSpinBox& field, std::size_t index, double original) {
            return definition.kind == original_kind && displayed[index] == field.value() ? original : field.value();
        };
        definition.value = field_value(*value, 0, definition.value);
        definition.minimum = field_value(*minimum, 1, definition.minimum);
        definition.maximum = field_value(*maximum, 2, definition.maximum);
        definition.clamp = clamp->isChecked();
    }
    if (pair) {
        auto y = definition;
        y.value = value_y->value();
        const std::array<ProjectCommand, 2> commands{
            CreateObject{authored_name + " X", *owner, {}, {}, definition},
            CreateObject{authored_name + " Y", *owner, {}, {}, y}};
        const auto result = viewport.document().execute(commands, context);
        if (!result)
            QMessageBox::warning(&window, QStringLiteral("Rig Controls"), QString::fromStdString(result.error().detail));
        else {
            viewport.select_object(result->created_objects.front());
            viewport.redraw();
        }
        return;
    }
    if (!edit) {
        apply_property(window, viewport, CreateObject{authored_name, *owner, {}, {}, std::move(definition)}, context);
        return;
    }
    std::vector<ProjectCommand> commands;
    if (authored_name != selected->name) commands.emplace_back(RenameObject{selected->id, authored_name});
    if (RigDefinition{definition} != selected->rig) commands.emplace_back(UpdateRig{selected->id, std::move(definition)});
    if (commands.empty()) return;
    const auto result = viewport.document().execute(commands, context);
    if (!result)
        QMessageBox::warning(&window, QStringLiteral("Rig Controls"), QString::fromStdString(result.error().detail));
    else
        viewport.redraw();
}

class DriveResponseGraph final : public QWidget {
  public:
    explicit DriveResponseGraph() {
        setMinimumSize(320, 130);
        setAccessibleName("Driven response curve");
    }

    void show_response(DriveDefinition response, double input) {
        response_ = std::move(response);
        input_ = input;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto area = QRectF(rect()).adjusted(12, 12, -12, -12);
        painter.fillRect(rect(), palette().base());
        painter.setPen(palette().mid().color());
        painter.drawRect(area);
        if (response_.response.empty()) return;
        const auto& keys = response_.response;
        const auto [low, high] = std::ranges::minmax(keys, {}, &ResponseKey::output);
        const auto normalized = [](double value, double min, double max) {
            if (min == max) return 0.5;
            const auto span = max - min;
            return std::isfinite(span) ? (value - min) / span :
                (value * 0.5 - min * 0.5) / (max * 0.5 - min * 0.5);
        };
        const auto point = [&](double x, double y) {
            return QPointF{area.left() + area.width() * x,
                area.bottom() - area.height() * normalized(y, low.output, high.output)};
        };
        const auto x_at = [&](double input) { return normalized(input, keys.front().input, keys.back().input); };
        painter.setPen(QPen(palette().highlight().color(), 2));
        QPainterPath path;
        path.moveTo(point(0, keys.front().output));
        if (response_.interpolation == ResponseInterpolation::stepped) {
            for (std::size_t i = 1; i < keys.size(); ++i) {
                path.lineTo(point(x_at(keys[i].input), keys[i - 1].output));
                path.lineTo(point(x_at(keys[i].input), keys[i].output));
            }
        } else {
            for (int sample = 1; sample <= 128; ++sample) {
                const double x = sample / 128.0;
                const auto y = sample_drive_response(response_, std::lerp(keys.front().input, keys.back().input, x));
                if (!std::isfinite(y)) return;
                path.lineTo(point(x, y));
            }
        }
        painter.drawPath(path);
        for (const auto& key : keys) painter.drawEllipse(point(x_at(key.input), key.output), 3, 3);
        painter.setBrush(palette().highlight());
        const auto probe = std::clamp(input_, keys.front().input, keys.back().input);
        const auto y = sample_drive_response(response_, probe);
        if (std::isfinite(y)) painter.drawEllipse(point(x_at(probe), y), 5, 5);
    }

  private:
    DriveDefinition response_;
    double input_{};
};

bool edit_property(QMainWindow& window, RigDefinition& definition, std::optional<WarpGrid> grid = {}) {
    PropertyDialog fields(window, QStringLiteral("Deformation Properties"));
    if (auto* warp = std::get_if<WarpDefinition>(&definition)) {
        auto* x0 = fields.number("Minimum X", warp->grid.minimum.x);
        auto* y0 = fields.number("Minimum Y", warp->grid.minimum.y);
        auto* x1 = fields.number("Maximum X", warp->grid.maximum.x);
        auto* y1 = fields.number("Maximum Y", warp->grid.maximum.y);
        auto* columns = fields.integer("Columns", static_cast<int>(warp->grid.columns), 2, 256);
        auto* rows = fields.integer("Rows", static_cast<int>(warp->grid.rows), 2, 256);
        auto* mode = fields.options("Interpolation", {"Bilinear", "Cubic B-spline"},
                                    static_cast<int>(warp->grid.interpolation));
        auto* strength = fields.number("Strength", warp->strength, 0, 1);
        auto* enabled = fields.check("Enabled", warp->enabled);
        if (!fields.accept()) return false;
        auto additional = std::move(warp->additional_meshes);
        *warp = {{{x0->value(), y0->value()}, {x1->value(), y1->value()},
                  static_cast<std::uint32_t>(columns->value()), static_cast<std::uint32_t>(rows->value()),
                  static_cast<WarpInterpolation>(mode->currentIndex())}, strength->value(), enabled->isChecked(), std::move(additional)};
        return true;
    }
    if (auto* drive = std::get_if<DriveDefinition>(&definition)) {
        auto* mode = fields.options("Response", {"Stepped", "Linear", "Smooth"}, static_cast<int>(drive->interpolation));
        auto* combination = fields.options("Contribution", {"Override", "Add", "Multiply"}, static_cast<int>(drive->combination));
        combination->setObjectName("drive.combination");
        auto* scale = fields.number("Scale", drive->scale);
        auto* offset = fields.number("Output offset", drive->offset);
        const auto displayed_scale = scale->value(), displayed_offset = offset->value();
        const auto edited_scale = [&] { return scale->value() == displayed_scale ? drive->scale : scale->value(); };
        const auto edited_offset = [&] { return offset->value() == displayed_offset ? drive->offset : offset->value(); };
        auto* enabled = fields.check("Enabled", drive->enabled);
        enabled->setObjectName("drive.enabled");
        auto* table = new QTableWidget;
        table->setObjectName("drive.response.keys");
        table->setColumnCount(2);
        table->setHorizontalHeaderLabels({"Input", "Output"});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->setRowCount(static_cast<int>(drive->response.size()));
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto& key = drive->response[static_cast<std::size_t>(row)];
            table->setItem(row, 0, new QTableWidgetItem(QString::number(key.input, 'g', 17)));
            table->setItem(row, 1, new QTableWidgetItem(QString::number(key.output, 'g', 17)));
        }
        fields.add(table);
        auto* buttons = new QWidget;
        auto* buttons_layout = new QHBoxLayout(buttons);
        auto* add = new QPushButton("Add Key", buttons);
        auto* remove = new QPushButton("Remove Key", buttons);
        buttons_layout->addWidget(add);
        buttons_layout->addWidget(remove);
        fields.add(buttons);
        auto* graph = new DriveResponseGraph;
        fields.add(graph);
        auto* probe = fields.number("Preview Input", drive->response.front().input,
                                    -std::numeric_limits<double>::max(), std::numeric_limits<double>::max());
        probe->setObjectName("drive.response.input");
        auto* output = new QLabel;
        output->setObjectName("drive.response.output");
        fields.add(output);
        const auto read_keys = [&]() -> std::vector<ResponseKey> {
            std::vector<ResponseKey> keys;
            for (int row = 0; row < table->rowCount(); ++row) {
                const auto* first = table->item(row, 0);
                const auto* second = table->item(row, 1);
                if (!first || !second) return {};
                bool input_ok = false, output_ok = false;
                const auto input = first->text().toDouble(&input_ok);
                const auto value = second->text().toDouble(&output_ok);
                if (!input_ok || !output_ok || !std::isfinite(input) || !std::isfinite(value) ||
                    (!keys.empty() && input <= keys.back().input)) return {};
                keys.push_back({input, value});
            }
            return keys;
        };
        const auto update_preview = [&] {
            DriveDefinition preview;
            preview.response = read_keys();
            preview.interpolation = static_cast<ResponseInterpolation>(mode->currentIndex());
            if (preview.response.empty())
                output->setText("Enter finite keys in strictly increasing input order.");
            else {
                const double contribution = sample_drive_response(preview, probe->value()) * edited_scale() + edited_offset();
                const auto label = enabled->isChecked() ? QStringLiteral("Output contribution: %1") :
                    QStringLiteral("Bypassed curve output: %1");
                output->setText(std::isfinite(contribution) ? label.arg(contribution, 0, 'g', 12) :
                    QStringLiteral("Preview output is outside the finite range."));
            }
            graph->show_response(std::move(preview), probe->value());
        };
        QObject::connect(add, &QPushButton::clicked, table, [table, &update_preview] {
            const auto row = table->rowCount();
            table->insertRow(row);
            table->setItem(row, 0, new QTableWidgetItem);
            table->setItem(row, 1, new QTableWidgetItem);
            table->setCurrentCell(row, 0);
            table->editItem(table->item(row, 0));
            update_preview();
        });
        QObject::connect(remove, &QPushButton::clicked, table, [table, &update_preview] {
            if (table->currentRow() >= 0) table->removeRow(table->currentRow());
            update_preview();
        });
        QObject::connect(table, &QTableWidget::itemChanged, output, update_preview);
        QObject::connect(mode, &QComboBox::currentIndexChanged, output, update_preview);
        QObject::connect(enabled, &QCheckBox::toggled, output, update_preview);
        for (auto* field : {probe, scale, offset})
            QObject::connect(field, &QDoubleSpinBox::valueChanged, output, update_preview);
        update_preview();
        if (!fields.accept()) return false;
        auto keys = read_keys();
        if (keys.empty()) {
            QMessageBox::warning(&window, QStringLiteral("Response Curve"),
                                 QStringLiteral("Enter finite keys in strictly increasing input order."));
            return false;
        }
        drive->interpolation = static_cast<ResponseInterpolation>(mode->currentIndex());
        drive->combination = static_cast<DriveCombination>(combination->currentIndex());
        drive->scale = edited_scale();
        drive->offset = edited_offset();
        drive->enabled = enabled->isChecked();
        drive->response = std::move(keys);
        return true;
    }
    auto* ffd = std::get_if<FfdVertexDefinition>(&definition);
    auto* point = std::get_if<WarpPointDefinition>(&definition);
    auto* offset = ffd ? &ffd->offset : point ? &point->offset : nullptr;
    if (!offset)
        return false;
    auto* x = fields.number("Offset X", offset->x);
    auto* y = fields.number("Offset Y", offset->y);
    if (point && grid)
        fields.add(new WarpCanvas(*grid, *point, *x, *y));
    if (!fields.accept()) return false;
    *offset = {x->value(), y->value()};
    return true;
}

bool edit_stack(QMainWindow& window, MeshDefinition& mesh, std::uint64_t& selected_operation) {
    if (mesh.stack.empty())
        mesh.stack = {{1, DeformerKind::ffd, true, 1, {}}, {2, DeformerKind::warp, true, 1, {}},
                      {3, DeformerKind::skinning, true, 1, {}}};
    std::uint64_t next = 1;
    for (const auto& operation : mesh.stack)
        next = std::max(next, operation.id);
    QDialog dialog(&window);
    dialog.setWindowTitle(QStringLiteral("Deformer Stack"));
    QVBoxLayout layout(&dialog);
    QListWidget list(&dialog);
    layout.addWidget(&list);
    const auto refresh = [&](int selected) {
        list.clear();
        const std::array names{"FFD", "Warp", "Affine", "Skinning"};
        for (const auto& operation : mesh.stack)
            list.addItem(QStringLiteral("%1 · %2 · %3").arg(QString::fromLatin1(names[static_cast<unsigned>(operation.kind)]))
                .arg(operation.strength).arg(operation.enabled ? QStringLiteral("Enabled") : QStringLiteral("Disabled")));
        list.setCurrentRow(selected);
    };
    auto* buttons = new QHBoxLayout;
    layout.addLayout(buttons);
    const auto button = [&](QString text, auto callback) {
        auto* item = new QPushButton(std::move(text), &dialog);
        QObject::connect(item, &QPushButton::clicked, &dialog, std::move(callback));
        buttons->addWidget(item);
    };
    QLabel diagnostic(&dialog);
    diagnostic.setObjectName(QStringLiteral("stack.order.diagnostic"));
    diagnostic.setWordWrap(true);
    layout.addWidget(&diagnostic);
    const auto move = [&](int delta) {
        diagnostic.clear();
        const auto from = list.currentRow();
        if (from < 0) {
            diagnostic.setText(QStringLiteral("Select a stage to move."));
            return;
        }
        const auto to = from + delta;
        if (from == list.count() - 1 || to == list.count() - 1) {
            diagnostic.setText(QStringLiteral("Skinning must remain the final stage."));
            return;
        }
        if (to < 0 || to >= list.count()) {
            diagnostic.setText(QStringLiteral("The stage is already at the end of its allowed range."));
            return;
        }
        std::swap(mesh.stack[static_cast<std::size_t>(from)], mesh.stack[static_cast<std::size_t>(to)]);
        refresh(to);
    };
    button("Up", [&] { move(-1); });
    button("Down", [&] { move(1); });
    button("Add Affine", [&] {
        diagnostic.clear();
        if (next == std::numeric_limits<std::uint64_t>::max()) {
            diagnostic.setText(QStringLiteral("Cannot add an Affine stage: no stage IDs remain."));
            return;
        }
        mesh.stack.insert(std::prev(mesh.stack.end()), {++next, DeformerKind::affine, true, 1, {}});
        refresh(static_cast<int>(mesh.stack.size()) - 2);
    });
    button("Remove Affine", [&] {
        diagnostic.clear();
        const auto index = list.currentRow();
        if (index < 0) {
            diagnostic.setText(QStringLiteral("Select an Affine stage to remove."));
            return;
        }
        if (mesh.stack[static_cast<std::size_t>(index)].kind != DeformerKind::affine) {
            diagnostic.setText(QStringLiteral("Only Affine stages can be removed. Disable FFD or Warp to bypass them."));
            return;
        }
        mesh.stack.erase(mesh.stack.begin() + index);
        refresh(index);
    });
    button("Edit", [&] {
        diagnostic.clear();
        const auto index = list.currentRow();
        if (index < 0) {
            diagnostic.setText(QStringLiteral("Select a stage to edit."));
            return;
        }
        auto& operation = mesh.stack[static_cast<std::size_t>(index)];
        if (operation.kind == DeformerKind::skinning) {
            diagnostic.setText(QStringLiteral("Skinning must remain enabled at full strength."));
            return;
        }
        PropertyDialog fields(window, QStringLiteral("Deformer Operation"));
        auto* enabled = fields.check("Enabled", operation.enabled);
        auto* strength = fields.number("Strength", operation.strength, 0, 1);
        std::array<QDoubleSpinBox*, 6> affine{};
        if (operation.kind == DeformerKind::affine) {
            const auto& matrix = operation.affine.linear;
            affine = {fields.number("XX", matrix.m00), fields.number("XY", matrix.m01),
                      fields.number("YX", matrix.m10), fields.number("YY", matrix.m11),
                      fields.number("Translation X", operation.affine.translation.x),
                      fields.number("Translation Y", operation.affine.translation.y)};
            constexpr std::array names{"stack.affine.xx", "stack.affine.xy", "stack.affine.yx", "stack.affine.yy",
                                      "stack.affine.tx", "stack.affine.ty"};
            for (std::size_t i = 0; i < affine.size(); ++i)
                affine[i]->setObjectName(QString::fromLatin1(names[i]));
        }
        if (!fields.accept()) return;
        operation.enabled = enabled->isChecked();
        operation.strength = strength->value();
        if (affine[0])
            operation.affine = {{affine[0]->value(), affine[1]->value(), affine[2]->value(), affine[3]->value()},
                                {affine[4]->value(), affine[5]->value()}};
        refresh(index);
    });
    QDialogButtonBox choices(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(&choices, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&choices, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout.addWidget(&choices);
    const auto previous = std::ranges::find(mesh.stack, selected_operation, &DeformerOperation::id);
    refresh(previous == mesh.stack.end() ? 0 : static_cast<int>(previous - mesh.stack.begin()));
    QObject::connect(&list, &QListWidget::currentRowChanged, &dialog, [&](int row) {
        if (row >= 0) selected_operation = mesh.stack[static_cast<std::size_t>(row)].id;
    });
    if (list.currentRow() >= 0) selected_operation = mesh.stack[static_cast<std::size_t>(list.currentRow())].id;
    return dialog.exec() == QDialog::Accepted;
}

class DeformerStackDock final : public QDockWidget {
  public:
    DeformerStackDock(QMainWindow& owner, Viewport& viewport, input::ActionRegistry& actions)
        : QDockWidget(QStringLiteral("Deformer Stack"), &owner), viewport_(viewport), actions_(actions) {
        setObjectName(QStringLiteral("dynamo.deformer-stack"));
        setTitleBarWidget(new DockTabHeader(owner, *this));
        auto* content = new QWidget(this);
        auto* layout = new QVBoxLayout(content);
        mesh_label_ = new QLabel(content);
        mesh_label_->setTextFormat(Qt::PlainText);
        layout->addWidget(mesh_label_);
        stages_ = new QListWidget(content);
        stages_->setObjectName(QStringLiteral("stack.stages"));
        stages_->setAccessibleName(QStringLiteral("Deformer stages in evaluation order"));
        layout->addWidget(stages_);
        properties_ = new QLabel(content);
        properties_->setTextFormat(Qt::PlainText);
        properties_->setWordWrap(true);
        layout->addWidget(properties_);
        auto* fields = new QFormLayout;
        enabled_ = new QCheckBox(content);
        enabled_->setObjectName(QStringLiteral("stack.enabled"));
        strength_ = new QDoubleSpinBox(content);
        strength_->setObjectName(QStringLiteral("stack.strength"));
        strength_->setRange(0, 1);
        strength_->setDecimals(6);
        fields->addRow(QStringLiteral("Enabled"), enabled_);
        fields->addRow(QStringLiteral("Strength"), strength_);
        layout->addLayout(fields);
        apply_ = add_button(*layout, "Apply Stage", "stack.apply", [this] { apply(); });
        ffd_fields_ = new QWidget(content);
        auto* ffd_form = new QFormLayout(ffd_fields_);
        ffd_binding_ = new QComboBox(ffd_fields_);
        ffd_binding_->setObjectName(QStringLiteral("stack.ffd.binding"));
        ffd_form->addRow(QStringLiteral("Setup FFD Vertex"), ffd_binding_);
        for (const auto& [field, axis, name] : {
                 std::tuple{&ffd_x_, "Offset X", "stack.ffd.x"},
                 std::tuple{&ffd_y_, "Offset Y", "stack.ffd.y"}}) {
            *field = new QDoubleSpinBox(ffd_fields_);
            (*field)->setObjectName(QString::fromLatin1(name));
            (*field)->setRange(-1e6, 1e6);
            (*field)->setDecimals(6);
            ffd_form->addRow(QString::fromLatin1(axis), *field);
            QObject::connect(*field, &QDoubleSpinBox::valueChanged, this, [this] { update_actions(); });
        }
        auto* ffd_buttons = new QVBoxLayout;
        ffd_apply_ = add_button(*ffd_buttons, "Apply Setup Offset", "stack.ffd.apply", [this] { apply_ffd(); });
        ffd_form->addRow(ffd_buttons);
        layout->addWidget(ffd_fields_);
        QObject::connect(ffd_binding_, &QComboBox::currentIndexChanged, this, [this] { load_ffd(); });
        arrange_ = add_button(*layout, "Edit Order, Stages and Parameters…", "stack.arrange", [this] {
            if (editable()) {
                viewport_.select_object(record_->id);
                static_cast<void>(actions_.invoke("mesh.edit_stack"));
            }
            refresh();
        });
        controls_ = add_button(*layout, "Edit Viewport Controls", "stack.controls", [this] {
            run_selected("mesh.stack_viewport_controls");
        });
        preview_ = add_button(*layout, "Toggle Viewport Result", "stack.preview", [this] {
            run_selected("mesh.stack_preview");
        });
        status_ = new QLabel(content);
        status_->setWordWrap(true);
        status_->setObjectName(QStringLiteral("stack.status"));
        layout->addWidget(status_);
        setWidget(content);
        owner.addDockWidget(Qt::RightDockWidgetArea, this);
        hide();
        QObject::connect(stages_, &QListWidget::currentRowChanged, this, [this] {
            if (!context_current()) return;
            const auto selection = row_selection();
            if (!selection) return;
            status_->clear();
            viewport_.select_stack_stage(*selection);
            refresh();
        });
        const auto update_apply = [this] { update_actions(); };
        QObject::connect(enabled_, &QCheckBox::toggled, this, update_apply);
        QObject::connect(strength_, &QDoubleSpinBox::valueChanged, this, update_apply);
        timer_.setInterval(150);
        QObject::connect(&timer_, &QTimer::timeout, this, [this] { refresh(); });
        QObject::connect(this, &QDockWidget::visibilityChanged, this, [this](bool shown) {
            if (shown) { refresh(); timer_.start(); }
            else timer_.stop();
        });
    }

  private:
    template<class Callback>
    QPushButton* add_button(QVBoxLayout& layout, const char* title, const char* name, Callback callback) {
        auto* button = new QPushButton(QString::fromUtf8(title), this);
        button->setObjectName(QString::fromLatin1(name));
        QObject::connect(button, &QPushButton::clicked, this, std::move(callback));
        layout.addWidget(button);
        return button;
    }

    std::optional<ObjectRecord> selected_mesh() const {
        const auto& project = viewport_.document();
        if (viewport_.selected_objects().size() != 1) return {};
        auto record = project.object(viewport_.selected_object());
        if (const auto* attachment = record ? std::get_if<MeshAttachmentDefinition>(&record->rig) : nullptr)
            record = project.object(attachment->mesh);
        while (record && (std::holds_alternative<WarpDefinition>(record->rig) ||
                          std::holds_alternative<WarpPointDefinition>(record->rig) ||
                          std::holds_alternative<FfdVertexDefinition>(record->rig)))
            record = project.object(record->parent);
        if (record && std::holds_alternative<MeshDefinition>(record->rig)) return record;
        return {};
    }

    bool writable(const ObjectRecord& mesh) const {
        const auto actor = viewport_.document().object(viewport_.previewed_character());
        const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
        return !link || (!link->external && link->skeleton == mesh.parent);
    }

    bool context_current() const {
        return record_ && session_ == viewport_.project_session() && revision_ == viewport_.document().revision() &&
            character_ == viewport_.previewed_character() && selected_mesh() == record_;
    }

    const std::vector<DeformerOperation>& stack() const {
        return std::get<MeshDefinition>(record_->rig).stack;
    }

    static constexpr std::array implicit_kinds{DeformerKind::ffd, DeformerKind::warp, DeformerKind::skinning};

    std::optional<Viewport::StackSelection> row_selection() const {
        const auto row = stages_->currentRow();
        if (!record_ || row < 0) return {};
        if (const auto* operation = stage()) return Viewport::StackSelection{record_->id, operation->id};
        if (!stack().empty() || static_cast<std::size_t>(row) >= implicit_kinds.size()) return {};
        return Viewport::StackSelection{record_->id, 0, implicit_kinds[static_cast<std::size_t>(row)]};
    }

    const DeformerOperation* stage() const {
        const auto row = stages_->currentRow();
        return record_ && row >= 0 && static_cast<std::size_t>(row) < stack().size()
            ? &stack()[static_cast<std::size_t>(row)] : nullptr;
    }

    bool editable() const {
        return actions_.mode() == input::EditorMode::setup && context_current() && writable(*record_);
    }

    const ObjectRecord* ffd_binding() const {
        const auto row = ffd_binding_->currentIndex();
        return row >= 0 && static_cast<std::size_t>(row) < ffd_bindings_.size()
            ? &ffd_bindings_[static_cast<std::size_t>(row)] : nullptr;
    }

    void load_ffd() {
        const QSignalBlocker x_signals(ffd_x_), y_signals(ffd_y_);
        const auto* binding = ffd_binding();
        const auto offset = binding ? std::get<FfdVertexDefinition>(binding->rig).offset : Vector2{};
        ffd_x_->setValue(offset.x);
        ffd_y_->setValue(offset.y);
        displayed_ffd_offset_ = {ffd_x_->value(), ffd_y_->value()};
        update_actions();
    }

    Vector2 edited_ffd_offset(const FfdVertexDefinition& binding) const {
        return {ffd_x_->value() == displayed_ffd_offset_.x ? binding.offset.x : ffd_x_->value(),
                ffd_y_->value() == displayed_ffd_offset_.y ? binding.offset.y : ffd_y_->value()};
    }

    void apply_ffd() {
        const auto selection = row_selection();
        const auto* binding = ffd_binding();
        if (!selection || !editable() || !binding || viewport_.selected_stack_stage() != selection ||
            viewport_.document().object(binding->id) != *binding) { refresh(); return; }
        const auto* operation = stage();
        if ((operation ? std::optional{operation->kind} : selection->implicit_kind) != DeformerKind::ffd) return;
        auto definition = std::get<FfdVertexDefinition>(binding->rig);
        const auto offset = edited_ffd_offset(definition);
        if (offset == definition.offset) return;
        definition.offset = offset;
        auto& project = viewport_.document();
        const auto result = project.execute(UpdateRig{binding->id, definition}, {project.id(), revision_});
        if (result) viewport_.redraw();
        refresh();
        status_->setText(result ? QStringLiteral("Setup offset updated") : QString::fromStdString(result.error().detail));
    }

    void update_actions() {
        const auto* operation = stage();
        const bool can_edit = editable() && operation && operation->kind != DeformerKind::skinning;
        const bool strength_edited = operation && std::abs(operation->strength - strength_->value()) >= 0.5e-6;
        enabled_->setEnabled(can_edit);
        strength_->setEnabled(can_edit);
        apply_->setEnabled(can_edit && (enabled_->isChecked() != operation->enabled || strength_edited));
        arrange_->setEnabled(editable());
        const auto selection = row_selection();
        const bool current = selection && context_current();
        const auto kind = operation ? std::optional{operation->kind} : selection ? selection->implicit_kind : std::nullopt;
        controls_->setEnabled(current && (kind == DeformerKind::warp ||
            (kind == DeformerKind::ffd && mode_ == input::EditorMode::animate)));
        preview_->setEnabled(current);
        const auto* binding = ffd_binding();
        const bool setup_ffd = current && mode_ == input::EditorMode::setup && kind == DeformerKind::ffd &&
            viewport_.selected_stack_stage() == selection;
        ffd_fields_->setVisible(setup_ffd);
        const bool edit_offset = setup_ffd && editable() && binding;
        ffd_x_->setEnabled(edit_offset);
        ffd_y_->setEnabled(edit_offset);
        ffd_apply_->setEnabled(edit_offset && [&] {
            const auto& definition = std::get<FfdVertexDefinition>(binding->rig);
            return edited_ffd_offset(definition) != definition.offset;
        }());

    }

    void run_selected(const char* action) {
        const auto selection = row_selection();
        if (!selection || !context_current()) { refresh(); return; }
        viewport_.select_stack_stage(*selection);
        static_cast<void>(actions_.invoke(QString::fromLatin1(action)));
        refresh();
    }

    void apply() {
        const auto* operation = stage();
        if (!operation || operation->kind == DeformerKind::skinning || !editable()) { refresh(); return; }
        const auto stage_id = operation->id;
        auto mesh = std::get<MeshDefinition>(record_->rig);
        auto& update = mesh.stack[static_cast<std::size_t>(stages_->currentRow())];
        update.enabled = enabled_->isChecked();
        if (std::abs(update.strength - strength_->value()) >= 0.5e-6)
            update.strength = strength_->value();
        auto& project = viewport_.document();
        const auto result = project.execute(UpdateRig{record_->id, std::move(mesh)}, {project.id(), revision_});
        if (result) {
            viewport_.select_stack_stage({record_->id, stage_id});
            viewport_.redraw();
        }
        refresh();
        status_->setText(result ? QStringLiteral("Stage updated") : QString::fromStdString(result.error().detail));
    }

    void refresh() {
        const auto mesh = selected_mesh();
        const auto selected = viewport_.selected_stack_stage();
        const auto session = viewport_.project_session();
        const auto revision = viewport_.document().revision();
        const auto character = viewport_.previewed_character();
        const auto mode = actions_.mode();
        const bool rebuild = mesh != record_ || session != session_ || revision != revision_ ||
            character != character_ || mode != mode_;
        if (rebuild || selected != selection_) {
            status_->clear();
            record_ = mesh;
            session_ = session;
            revision_ = revision;
            character_ = character;
            selection_ = selected;
            mode_ = mode;
            const QSignalBlocker list_signals(stages_), enabled_signals(enabled_), strength_signals(strength_);
            stages_->clear();
            properties_->clear();
            mesh_label_->setText(mesh ? QString::fromStdString(mesh->name) : QStringLiteral("Select a mesh or mesh attachment"));
            const std::array names{"FFD", "Warp", "Affine", "Skinning"};
            if (mesh) {
                int row = 0;
                for (const auto& operation : stack()) {
                    stages_->addItem(QStringLiteral("%1. %2 · %3 · %4").arg(row + 1)
                        .arg(QString::fromLatin1(names[static_cast<unsigned>(operation.kind)]),
                             operation.enabled ? QStringLiteral("Enabled") : QStringLiteral("Disabled"),
                             QString::number(operation.strength, 'g', 8)));
                    if (selected && selected->mesh == mesh->id && selected->operation == operation.id)
                        stages_->setCurrentRow(row);
                    ++row;
                }
                if (stack().empty()) {
                    // The evaluator applies FFD, then Warp, then Skinning at full strength.
                    for (const auto kind : implicit_kinds) {
                        stages_->addItem(QStringLiteral("%1. %2 · Enabled · 1 · Implicit").arg(row + 1)
                            .arg(QString::fromLatin1(names[static_cast<unsigned>(kind)])));
                        if (selected == Viewport::StackSelection{mesh->id, 0, kind})
                            stages_->setCurrentRow(row);
                        ++row;
                    }
                    properties_->setText(QStringLiteral("Implicit stage settings are read-only. Edit stages to configure an explicit stack."));
                }
            }
            const auto* operation = stage();
            const auto row = row_selection();
            const auto kind = operation ? std::optional{operation->kind} : row ? row->implicit_kind : std::nullopt;
            const auto* prior_binding = ffd_binding();
            const auto prior_id = prior_binding ? prior_binding->id : ObjectId{};
            const QSignalBlocker binding_signals(ffd_binding_);
            ffd_bindings_.clear();
            ffd_binding_->clear();
            if (kind == DeformerKind::ffd && mode == input::EditorMode::setup) {
                const auto& project = viewport_.document();
                for (auto id : project.ordered_children(mesh->id)) {
                    const auto child = project.object(id);
                    const auto* binding = child ? std::get_if<FfdVertexDefinition>(&child->rig) : nullptr;
                    if (!binding) continue;
                    ffd_binding_->addItem(QStringLiteral("%1 · Vertex %2:%3")
                        .arg(QString::fromStdString(child->name)).arg(binding->vertex.scope).arg(binding->vertex.sequence));
                    ffd_bindings_.push_back(*child);
                    if (id == prior_id) ffd_binding_->setCurrentIndex(ffd_binding_->count() - 1);
                }
            }
            load_ffd();
            enabled_->setChecked(operation && operation->enabled);
            strength_->setValue(operation ? operation->strength : 0);
            if (operation && operation->kind == DeformerKind::affine) {
                const auto& m = operation->affine.linear;
                const auto t = operation->affine.translation;
                properties_->setText(QStringLiteral("Matrix: %1, %2 / %3, %4 · Translation: %5, %6")
                    .arg(m.m00).arg(m.m01).arg(m.m10).arg(m.m11).arg(t.x).arg(t.y));
            } else if (kind == DeformerKind::warp) {
                QStringList relationships;
                const auto& project = viewport_.document();
                auto pending = project.ordered_children(mesh->id);
                for (std::size_t index = 0; index < pending.size(); ++index) {
                    const auto warp = project.object(pending[index]);
                    if (!warp || !std::holds_alternative<WarpDefinition>(warp->rig)) continue;
                    const auto parent = project.object(warp->parent);
                    if (parent) relationships.append(QStringLiteral("%1 → %2")
                        .arg(QString::fromStdString(parent->name), QString::fromStdString(warp->name)));
                    const auto children = project.ordered_children(warp->id);
                    pending.insert(pending.end(), children.begin(), children.end());
                }
                properties_->setText(relationships.join(QLatin1Char('\n')));
            }
        }
        update_actions();
    }

    Viewport& viewport_;
    input::ActionRegistry& actions_;
    QTimer timer_;
    std::optional<ObjectRecord> record_;
    std::optional<Viewport::StackSelection> selection_;
    ObjectId character_;
    std::uint64_t session_{};
    Revision revision_{};
    input::EditorMode mode_{};
    QLabel *mesh_label_, *properties_, *status_;
    QListWidget* stages_;
    QCheckBox* enabled_;
    QDoubleSpinBox* strength_;
    QPushButton *apply_, *arrange_, *controls_, *preview_;
    QWidget* ffd_fields_;
    QComboBox* ffd_binding_;
    QDoubleSpinBox *ffd_x_, *ffd_y_;
    QPushButton* ffd_apply_;
    std::vector<ObjectRecord> ffd_bindings_;
    Vector2 displayed_ffd_offset_;

};

bool edit_mesh(QMainWindow& window, Viewport& viewport, ObjectId mesh, bool exercise = false,
               AnimationPanel* animation = nullptr, MeshCanvasTool preferred = MeshCanvasTool::weights,
               const QString& capture = {}, ObjectId character = {}, const Project* external = nullptr) {
    auto& project = viewport.document();
    const auto& mesh_source = external ? *external : project;
    auto record = mesh_source.object(mesh);
    if (!record || !std::holds_alternative<MeshDefinition>(record->rig))
        return false;
    QDialog dialog(&window);
    dialog.setObjectName("dynamo.mesh-geometry");
    dialog.setWindowTitle(QString::fromStdString(record->name) + (character ? QStringLiteral(" — Character Weights") : QString{}));
    auto* layout = new QVBoxLayout(&dialog);
    const auto session = viewport.project_session();
    const auto preview_character = viewport.previewed_character();
    const auto selected_target = viewport.selected_object();
    const auto owner = project.object(character ? character : record->parent);
    if (owner) {
        auto* scope = new QLabel(&dialog);
        scope->setWordWrap(true);
        const auto name = QString::fromStdString(owner->name);
        scope->setText(character ? QStringLiteral("Linked character: %1").arg(name)
                                 : QStringLiteral("Master rig: %1 · %2 linked characters")
                                       .arg(name).arg(project.rig_dependents(owner->id).size()));
        layout->addWidget(scope);
    }
    auto* status = new QLabel(&dialog);
    status->setWordWrap(true);
    auto* canvas = new WeightCanvas(dialog, viewport, mesh, *status);
    canvas->weights_only = bool(character);
    layout->addWidget(canvas);
    auto* form = new QFormLayout;
    const bool animate = animation && animation->is_animating();
    auto* tools = new QComboBox(&dialog);
    if (character)
        tools->addItems({"Paint Weights", "Select Vertices"});
    else if (!animate)
        tools->addItems({"Paint Weights", "Vertices", "Edges", "Faces", "UV Vertices"});
    if (!character) tools->addItems({"Move FFD Vertices", "Rotate FFD Vertices", "Scale FFD Vertices"});
    canvas->tool = animate ? MeshCanvasTool::ffd_move : preferred;
    tools->setCurrentIndex(animate ? 0 : static_cast<int>(preferred));
    form->addRow(QStringLiteral("Tool"), tools);
    QObject::connect(tools, &QComboBox::currentIndexChanged, &dialog, [canvas, animate](int value) {
        canvas->tool = static_cast<MeshCanvasTool>(value + (animate ? 5 : 0));
        canvas->selected.clear();
        canvas->selected_face.reset();
        canvas->update();
    });
    auto* bones = new QComboBox(&dialog);
    auto* soft = new QCheckBox(QStringLiteral("Soft FFD selection"), &dialog);
    form->addRow(soft);
    soft->setVisible(!character);
    QObject::connect(soft, &QCheckBox::toggled, &dialog, [canvas](bool selected) { canvas->soft_selection = selected; });
    auto* mode = new QComboBox(&dialog);
    mode->addItems({"Add", "Subtract", "Replace", "Smooth"});
    auto* lock = new QCheckBox(QStringLiteral("Lock selected bone"), &dialog);
    form->addRow(QStringLiteral("Brush bone"), bones);
    form->addRow(QStringLiteral("Mode"), mode);
    const auto spin = [&](QString label, double min, double max, double& value) {
        auto* field = new QDoubleSpinBox(&dialog);
        field->setRange(min, max);
        field->setValue(value);
        QObject::connect(field, &QDoubleSpinBox::valueChanged, &dialog, [&value](double updated) { value = updated; });
        form->addRow(label, field);
    };
    spin("Radius", 0.1, 10000, canvas->brush_size);
    spin("Strength", 0, 1, canvas->strength);
    spin("Falloff", 0.1, 10, canvas->falloff);
    form->addRow(lock);
    layout->addLayout(form);
    auto* table = new QTableWidget(&dialog);
    table->setColumnCount(5);
    table->setHorizontalHeaderLabels({"X", "Y", "U", "V", "Brush bone weight"});
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    if (animate) table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    layout->addWidget(table);
    layout->addWidget(status);
    auto* apply = new QPushButton(QStringLiteral("Apply Vertex Values"), &dialog);
    auto* ffd = new QPushButton(QStringLiteral("Bind Selected Vertex to FFD"), &dialog);
    auto* flip = new QPushButton(QStringLiteral("Flip Selected Edge"), &dialog);
    auto* split = new QPushButton(QStringLiteral("Split Selected Edge"), &dialog);
    layout->addWidget(apply);
    layout->addWidget(split);
    layout->addWidget(flip);
    layout->addWidget(ffd);
    auto* actions = new QHBoxLayout;
    layout->addLayout(actions);
    const auto button = [&](QString label) {
        auto* item = new QPushButton(std::move(label), &dialog);
        actions->addWidget(item);
        return item;
    };
    auto* insert = button("Add Vertex…");
    insert->setObjectName("dynamo.mesh-add-vertex");
    auto* add_face = button("Add Face");
    auto* remove = button("Delete Selection…");
    auto* triangulate = button("Triangulate…");
    if (animate || character) {
        for (auto* item : {apply, ffd, flip, split, insert, add_face, remove, triangulate})
            item->hide();
        apply->setVisible(!animate);
        bones->setEnabled(!animate);
        mode->setEnabled(!animate);
    }
    auto* weight_actions = new QHBoxLayout;
    layout->addLayout(weight_actions);
    const auto weight_button = [&](QString label) {
        auto* item = new QPushButton(std::move(label), &dialog);
        weight_actions->addWidget(item);
        item->setVisible(!animate);
        return item;
    };
    auto* assign = weight_button("Assign Selected");
    auto* initialize = weight_button("Auto Weights / Reset");
    auto* copy = weight_button("Copy Weights");
    auto* paste = weight_button("Paste Weights");
    auto* prune = weight_button("Prune Zero Weights");
    auto* ffd_actions = new QHBoxLayout;
    layout->addLayout(ffd_actions);
    const auto ffd_button = [&](QString label) {
        auto* item = new QPushButton(std::move(label), &dialog);
        ffd_actions->addWidget(item);
        return item;
    };
    auto* copy_ffd = ffd_button("Copy FFD");
    auto* paste_ffd = ffd_button("Paste FFD");
    auto* reset_ffd = ffd_button("Reset Selected FFD");
    for (auto* item : {copy_ffd, paste_ffd, reset_ffd}) item->setVisible(!character);
    auto* inherit_selected = weight_button("Reset Selected to Inherited");
    auto* inherit_all = weight_button("Reset All Character Weights");
    inherit_selected->setVisible(bool(character));
    inherit_all->setVisible(bool(character));
    std::map<MeshVertexId, Vector2> ffd_clipboard;
    Revision ffd_clipboard_topology{};
    std::map<MeshVertexId, std::vector<MeshInfluence>> weight_clipboard;
    Revision weight_clipboard_topology{};
    auto geometry = std::get<MeshDefinition>(record->rig);
    Revision revision = project.revision();
    bones->addItem(QStringLiteral("None"));
    for (const auto& bind : geometry.bones) {
        const auto bone = mesh_source.object(bind.id);
        bones->addItem(bone ? QString::fromStdString(bone->name) : QStringLiteral("Missing bone"));
    }
    const auto refresh = [&] {
        const QSignalBlocker blocked(table);
        geometry = std::get<MeshDefinition>(mesh_source.object(mesh)->rig);
        if (character) {
            const auto link = std::get<CharacterDefinition>(project.object(character)->rig);
            if (const auto weights = link.mesh_weights.find(mesh); weights != link.mesh_weights.end())
                for (auto& vertex : geometry.vertices)
                    if (const auto row = weights->second.vertices.find(vertex.id); row != weights->second.vertices.end())
                        vertex.influences = row->second;
        }
        revision = project.revision();
        canvas->ffd.clear();
        for (const auto candidate : mesh_source.children(mesh)) {
            const auto binding = mesh_source.object(candidate);
            if (const auto* value = binding ? std::get_if<FfdVertexDefinition>(&binding->rig) : nullptr) {
                auto offset = value->offset;
                if (animate) {
                    offset.x = animation->deformation_value(candidate, AnimationChannel::ffd_x, offset.x);
                    offset.y = animation->deformation_value(candidate, AnimationChannel::ffd_y, offset.y);
                }
                canvas->ffd.emplace(value->vertex, std::pair{candidate, offset});
            }
        }
        canvas->geometry(geometry);
        table->clearSelection();
        canvas->selected.clear();
        table->setRowCount(static_cast<int>(geometry.vertices.size()));
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto& vertex = geometry.vertices[static_cast<std::size_t>(row)];
            const auto weight = std::ranges::find(vertex.influences, canvas->bone, &MeshInfluence::bone);
            const std::array values{vertex.position.x, vertex.position.y, vertex.uv.x, vertex.uv.y,
                                    weight == vertex.influences.end() ? 0 : weight->weight};
            for (int column = 0; column < table->columnCount(); ++column)
            {
                auto* item = new QTableWidgetItem(QString::number(values[static_cast<std::size_t>(column)], 'g', 17));
                if (character && column < 4) item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                table->setItem(row, column, item);
            }
        }
    };
    canvas->committed = refresh;
    const auto character_command = [&](const EditMeshVertices& edit) {
        auto link = std::get<CharacterDefinition>(project.object(character)->rig);
        const auto inherited = std::get<MeshDefinition>(mesh_source.object(mesh)->rig);
        auto& weights = link.mesh_weights[mesh];
        weights.topology_revision = edit.topology_revision;
        for (const auto& row : edit.edits) {
            if (!row.influences) continue;
            const auto vertex = std::ranges::find(inherited.vertices, row.vertex, &MeshVertex::id);
            if (vertex != inherited.vertices.end() && vertex->influences == *row.influences)
                weights.vertices.erase(row.vertex);
            else
                weights.vertices.insert_or_assign(row.vertex, *row.influences);
        }
        if (weights.vertices.empty()) link.mesh_weights.erase(mesh);
        return UpdateRig{character, std::move(link)};
    };
    const auto current_context = [&] {
        if (viewport.project_session() == session && viewport.previewed_character() == preview_character &&
            viewport.selected_object() == selected_target && (!animation || animation->is_animating() == animate))
            return true;
        status->setText(QStringLiteral("The edit context changed. Reopen the mesh editor for the current target."));
        return false;
    };
    const auto submit = [&](const ProjectCommand& command, EditContext context) {
        const auto result = project.execute(command, context);
        status->setText(result ? QString{} : QString::fromStdString(result.error().detail));
        if (result) {
            refresh();
            viewport.redraw();
        }
    };
    if (character) {
        canvas->commit_weights = [&](EditMeshVertices edit, EditContext context) {
            if (current_context()) submit(character_command(edit), context);
        };
        QObject::connect(inherit_selected, &QPushButton::clicked, &dialog, [&] {
            if (!current_context()) return;
            auto link = std::get<CharacterDefinition>(project.object(character)->rig);
            const auto at = link.mesh_weights.find(mesh);
            if (at == link.mesh_weights.end()) return;
            for (const auto vertex : canvas->selected) at->second.vertices.erase(vertex);
            if (at->second.vertices.empty()) link.mesh_weights.erase(at);
            submit(UpdateRig{character, std::move(link)}, {project.id(), revision});
        });
        QObject::connect(inherit_all, &QPushButton::clicked, &dialog, [&] {
            if (!current_context()) return;
            auto link = std::get<CharacterDefinition>(project.object(character)->rig);
            link.mesh_weights.clear();
            submit(UpdateRig{character, std::move(link)}, {project.id(), revision});
        });
    }
    const auto commit = [&](ProjectCommand command) {
        if (animate || !current_context()) return;
        if (character) {
            if (const auto* edit = std::get_if<EditMeshVertices>(&command))
                submit(character_command(*edit), {project.id(), revision});
            return;
        }
        const auto result = project.execute(command, {project.id(), revision});
        status->setText(result ? QString{} : QString::fromStdString(result.error().detail));
        if (result) {
            refresh();
            viewport.redraw();
        }
    };
    const auto weight_batch = [&](const auto& operation, bool selected_only) {
        EditMeshVertices edit{mesh, geometry.topology_revision, {}};
        for (const auto& vertex : geometry.vertices) {
            if ((selected_only || !canvas->selected.empty()) && !canvas->selected.contains(vertex.id))
                continue;
            const auto weights = operation(vertex);
            if (weights && *weights != vertex.influences)
                edit.edits.push_back({vertex.id, {}, {}, std::move(*weights)});
        }
        if (!edit.edits.empty())
            commit(std::move(edit));
    };
    const auto assign_weight = [&](const MeshVertex& vertex, ObjectId target) {
        std::vector<MeshInfluence> result;
        double locked_total = 0;
        for (const auto& influence : vertex.influences)
            if (canvas->locked.contains(influence.bone)) {
                locked_total += influence.weight;
                result.push_back(influence);
            }
        if (!target || locked_total > 1 || canvas->locked.contains(target))
            return std::optional<std::vector<MeshInfluence>>{};
        if (locked_total < 1)
            result.push_back({target, 1 - locked_total});
        return std::optional{std::move(result)};
    };
    QObject::connect(assign, &QPushButton::clicked, &dialog, [&] {
        if (!canvas->bone || canvas->locked.contains(canvas->bone)) {
            status->setText(QStringLiteral("Choose an unlocked bone."));
            return;
        }
        weight_batch([&](const MeshVertex& vertex) { return assign_weight(vertex, canvas->bone); }, true);
    });
    QObject::connect(initialize, &QPushButton::clicked, &dialog, [&] {
        if (QMessageBox::question(&dialog, QStringLiteral("Initialize Weights"),
                                  QStringLiteral("Assign unlocked weight to the nearest bind bone?")) != QMessageBox::Yes)
            return;
        weight_batch([&](const MeshVertex& vertex) {
            const auto bind = geometry.mesh_to_bind.local_to_world(vertex.position);
            ObjectId nearest;
            auto distance = std::numeric_limits<double>::infinity();
            for (const auto& bone : geometry.bones) {
                if (canvas->locked.contains(bone.id)) continue;
                const auto difference = bone.world.translation - bind;
                const auto candidate = std::hypot(difference.x, difference.y);
                if (candidate < distance || (candidate == distance && bone.id < nearest)) {
                    nearest = bone.id;
                    distance = candidate;
                }
            }
            return assign_weight(vertex, nearest);
        }, false);
    });
    QObject::connect(copy, &QPushButton::clicked, &dialog, [&] {
        weight_clipboard.clear();
        weight_clipboard_topology = geometry.topology_revision;
        for (const auto& vertex : geometry.vertices)
            if (canvas->selected.empty() || canvas->selected.contains(vertex.id))
                weight_clipboard.emplace(vertex.id, vertex.influences);
    });
    QObject::connect(paste, &QPushButton::clicked, &dialog, [&] {
        if (weight_clipboard_topology != geometry.topology_revision || !canvas->locked.empty()) {
            status->setText(QStringLiteral("Paste requires compatible topology and unlocked influences."));
            return;
        }
        weight_batch([&](const MeshVertex& vertex) -> std::optional<std::vector<MeshInfluence>> {
            const auto at = weight_clipboard.find(vertex.id);
            if (at == weight_clipboard.end()) return {};
            return at->second;
        }, false);
    });
    QObject::connect(prune, &QPushButton::clicked, &dialog, [&] {
        weight_batch([&](const MeshVertex& vertex) {
            auto values = vertex.influences;
            std::erase_if(values, [&](const MeshInfluence& influence) {
                return influence.weight == 0 && !canvas->locked.contains(influence.bone);
            });
            return std::optional{std::move(values)};
        }, false);
    });
    canvas->deform = [&](const std::vector<AnimationPreviewValue>& values) {
        if (!current_context()) return;
        if (animate) {
            animation->stage_deformation(values);
            refresh();
            return;
        }
        std::map<ObjectId, FfdVertexDefinition> pending;
        for (const auto& value : values) {
            const auto record_value = project.object(value.target);
            if (!record_value)
                return;
            auto [definition, inserted] = pending.try_emplace(value.target, std::get<FfdVertexDefinition>(record_value->rig));
            static_cast<void>(inserted);
            auto& offset = definition->second.offset;
            (value.channel == AnimationChannel::ffd_x ? offset.x : offset.y) = value.value;
        }
        std::vector<ProjectCommand> edits;
        for (const auto& [target, definition] : pending)
            edits.emplace_back(UpdateRig{target, definition});
        const auto result = project.execute(edits, {project.id(), revision});
        status->setText(result ? QString{} : QString::fromStdString(result.error().detail));
        if (result) {
            refresh();
            viewport.redraw();
        }
    };
    const auto apply_offsets = [&](const std::map<MeshVertexId, Vector2>& offsets) {
        std::vector<AnimationPreviewValue> values;
        for (const auto& [vertex, offset] : offsets) {
            const auto binding = canvas->ffd.find(vertex);
            if (binding == canvas->ffd.end())
                continue;
            const auto& [target, current] = binding->second;
            if (current.x != offset.x) values.push_back({target, AnimationChannel::ffd_x, offset.x});
            if (current.y != offset.y) values.push_back({target, AnimationChannel::ffd_y, offset.y});
        }
        if (!values.empty())
            canvas->deform(std::move(values));
    };
    QObject::connect(copy_ffd, &QPushButton::clicked, &dialog, [&] {
        ffd_clipboard.clear();
        ffd_clipboard_topology = geometry.topology_revision;
        for (const auto& [vertex, binding] : canvas->ffd)
            if (canvas->selected.empty() || canvas->selected.contains(vertex))
                ffd_clipboard.emplace(vertex, binding.second);
    });
    QObject::connect(paste_ffd, &QPushButton::clicked, &dialog, [&] {
        if (ffd_clipboard_topology != geometry.topology_revision) {
            status->setText(QStringLiteral("Pasting FFD requires matching topology."));
            return;
        }
        apply_offsets(ffd_clipboard);
    });
    QObject::connect(reset_ffd, &QPushButton::clicked, &dialog, [&] {
        std::map<MeshVertexId, Vector2> reset;
        for (const auto id : canvas->selected)
            reset.emplace(id, Vector2{});
        apply_offsets(reset);
    });
    QObject::connect(insert, &QPushButton::clicked, &dialog, [&] {
        PropertyDialog fields(window, QStringLiteral("Add Mesh Vertex"));
        auto* x = fields.number("X", 0);
        x->setObjectName("dynamo.mesh-vertex-x");
        auto* y = fields.number("Y", 0);
        auto* u = fields.number("U", 0.5);
        auto* v = fields.number("V", 0.5);
        if (fields.accept())
            commit(AddMeshVertex{mesh, geometry.topology_revision, {x->value(), y->value()}, {u->value(), v->value()}});
    });
    QObject::connect(add_face, &QPushButton::clicked, &dialog, [&] {
        if (canvas->selected.size() != 3) {
            status->setText(QStringLiteral("Select exactly three vertices."));
            return;
        }
        AddMeshFace edit{mesh, geometry.topology_revision, {}};
        std::ranges::copy(canvas->selected, edit.vertices.begin());
        const auto position = [&](MeshVertexId id) {
            return std::ranges::find(geometry.vertices, id, &MeshVertex::id)->position;
        };
        const auto a = position(edit.vertices[1]) - position(edit.vertices[0]);
        const auto b = position(edit.vertices[2]) - position(edit.vertices[0]);
        if (a.x * b.y - a.y * b.x < 0)
            std::swap(edit.vertices[1], edit.vertices[2]);
        commit(edit);
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        RemoveMeshElements edit{mesh, geometry.topology_revision, {}, {}};
        if (canvas->selected_face)
            edit.faces.push_back(*canvas->selected_face);
        else if (canvas->tool == MeshCanvasTool::edge && canvas->selected.size() == 2) {
            for (const auto& face : geometry.triangles)
                if (std::ranges::count_if(face.vertices, [&](auto id) { return canvas->selected.contains(id); }) == 2)
                    edit.faces.push_back(face.id);
        } else {
            edit.vertices.assign(canvas->selected.begin(), canvas->selected.end());
        }
        if ((edit.vertices.empty() && edit.faces.empty()) ||
            QMessageBox::question(&dialog, QStringLiteral("Delete Mesh Elements"),
                                  QStringLiteral("Remove the selected elements and any faces that use deleted vertices?")) !=
                QMessageBox::Yes)
            return;
        commit(std::move(edit));
    });
    QObject::connect(triangulate, &QPushButton::clicked, &dialog, [&] {
        bool ok = false;
        const auto text = QInputDialog::getText(&dialog, QStringLiteral("Triangulate Boundary"),
            QStringLiteral("Enter ordered vertex row numbers, separated by commas. Existing faces will be replaced."),
            QLineEdit::Normal, {}, &ok);
        if (!ok) return;
        TriangulateMesh edit{mesh, geometry.topology_revision, {}};
        for (const auto& part : text.split(',')) {
            const auto row = part.trimmed().toInt(&ok);
            if (!ok || row < 1 || row > table->rowCount()) {
                status->setText(QStringLiteral("The boundary contains an invalid vertex row."));
                return;
            }
            edit.boundary.push_back(geometry.vertices[static_cast<std::size_t>(row - 1)].id);
        }
        commit(std::move(edit));
    });
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, [canvas](int value) { canvas->mode = static_cast<WeightPaintMode>(value); });
    QObject::connect(bones, &QComboBox::currentIndexChanged, &dialog, [&](int value) {
        canvas->bone = value > 0 ? geometry.bones[static_cast<std::size_t>(value - 1)].id : ObjectId{};
        const QSignalBlocker blocked(lock);
        lock->setChecked(canvas->locked.contains(canvas->bone));
        lock->setEnabled(static_cast<bool>(canvas->bone));
        refresh();
    });
    lock->setEnabled(false);
    QObject::connect(lock, &QCheckBox::toggled, &dialog, [canvas](bool value) {
        if (value) canvas->locked.insert(canvas->bone);
        else canvas->locked.erase(canvas->bone);
    });
    QObject::connect(table, &QTableWidget::itemSelectionChanged, &dialog, [&] {
        canvas->selected.clear();
        for (const auto& row : table->selectionModel()->selectedRows())
            canvas->selected.insert(geometry.vertices[static_cast<std::size_t>(row.row())].id);
        canvas->update();
    });
    QObject::connect(split, &QPushButton::clicked, &dialog, [&] {
        if (canvas->selected.size() != 2) {
            status->setText(QStringLiteral("Select both endpoints of an edge."));
            return;
        }
        commit(SplitMeshEdge{mesh, geometry.topology_revision, *canvas->selected.begin(), *canvas->selected.rbegin()});
    });
    QObject::connect(flip, &QPushButton::clicked, &dialog, [&] {
        if (canvas->selected.size() != 2) {
            status->setText(QStringLiteral("Select both endpoints of the shared edge."));
            return;
        }
        commit(FlipMeshEdge{mesh, geometry.topology_revision, *canvas->selected.begin(), *canvas->selected.rbegin()});
    });
    QObject::connect(ffd, &QPushButton::clicked, &dialog, [&] {
        if (canvas->selected.size() != 1) {
            status->setText(QStringLiteral("Select one vertex to bind."));
            return;
        }
        commit(CreateObject{"FFD Vertex", mesh, {}, {}, FfdVertexDefinition{*canvas->selected.begin(), {}}});
    });
    QObject::connect(apply, &QPushButton::clicked, &dialog, [&] {
        EditMeshVertices edit{mesh, geometry.topology_revision, {}};
        for (int row = 0; row < table->rowCount(); ++row) {
            std::array<double, 5> values{};
            for (int column = 0; column < table->columnCount(); ++column) {
                bool ok = false;
                const auto value = table->item(row, column)->text().toDouble(&ok);
                if (!ok || !std::isfinite(value)) {
                    status->setText(QStringLiteral("Enter finite vertex and weight values."));
                    return;
                }
                values[static_cast<std::size_t>(column)] = value;
            }
            const auto& source = geometry.vertices[static_cast<std::size_t>(row)];
            const Vector2 position{values[0], values[1]}, uv{values[2], values[3]};
            MeshVertexEdit vertex{source.id};
            if (position != source.position) vertex.position = position;
            if (uv != source.uv) vertex.uv = uv;
            if (canvas->bone && !canvas->locked.contains(canvas->bone)) {
                auto weights = source.influences;
                const auto weight = std::ranges::find(weights, canvas->bone, &MeshInfluence::bone);
                const auto original = weight == weights.end() ? 0 : weight->weight;
                if (original != values[4]) {
                    double fixed = 0, others = 0;
                    for (const auto& influence : weights) {
                        if (canvas->locked.contains(influence.bone))
                            fixed += influence.weight;
                        else if (influence.bone != canvas->bone)
                            others += influence.weight;
                    }
                    const auto remaining = 1 - fixed - values[4];
                    if (values[4] < 0 || remaining < -1e-12 || (remaining > 1e-12 && others == 0)) {
                        status->setText(QStringLiteral("The new weight cannot be normalized with the locked influences."));
                        return;
                    }
                    if (others > 0)
                        for (auto& influence : weights)
                            if (influence.bone != canvas->bone && !canvas->locked.contains(influence.bone))
                                influence.weight *= std::max(0.0, remaining) / others;
                    if (weight != weights.end()) weight->weight = values[4];
                    else weights.push_back({canvas->bone, values[4]});
                    vertex.influences = std::move(weights);
                }
            }
            if (vertex.position || vertex.uv || vertex.influences)
                edit.edits.push_back(std::move(vertex));
        }
        if (!edit.edits.empty())
            commit(std::move(edit));
    });
    refresh();
    bool success = true;
    if (exercise) {
        QTimer::singleShot(0, &dialog, [&] {
            const auto initial_revision = project.revision();
            const auto initial = project.object(mesh);
            bones->setCurrentIndex(1);
            canvas->brush_size = 1000;
            canvas->strength = 0.25;
            const QPointF center(canvas->width() * 0.5, canvas->height() * 0.5);
            const auto mouse = [&](QEvent::Type type, Qt::MouseButtons buttons) {
                QMouseEvent event(type, center, center, Qt::LeftButton, buttons, {});
                QApplication::sendEvent(canvas, &event);
            };
            if (character) {
                const auto before = project.object(character);
                mouse(QEvent::MouseButtonPress, Qt::LeftButton);
                success = viewport.previewed_weight_vertices() > 0 && project.revision() == initial_revision;
                mouse(QEvent::MouseButtonRelease, {});
                const auto painted = project.object(character);
                success = success && project.revision() == initial_revision + 1 && painted != before &&
                          project.object(mesh) == initial;
                inherit_all->click();
                success = success && project.object(character) == before && project.object(mesh) == initial;
                success = success && project.undo().has_value() && project.object(character) == painted &&
                          project.redo().has_value() && project.object(character) == before;
                refresh();
                for (int row = 0; row < table->rowCount(); ++row) {
                    const auto value = table->item(row, 4)->text().toDouble();
                    if (value <= 0 || value >= 1)
                        continue;
                    const auto before_numeric = project.revision();
                    table->item(row, 4)->setText(QString::number(value * 0.5, 'g', 17));
                    apply->click();
                    success = success && project.revision() == before_numeric + 1 &&
                              project.object(character) != before && project.object(mesh) == initial;
                    table->selectRow(row);
                    if (!success)
                        qWarning() << "Character Weight numeric edit failed" << status->text();
                    inherit_selected->click();
                    success = success && project.object(character) == before;
                    if (!success)
                        qWarning() << "Character Weight selected reset failed" << status->text();
                    dialog.accept();
                    return;
                }
                success = false;
                dialog.accept();
                return;
            }
            std::array<qint64, 100> preview_samples{};
            for (auto& sample : preview_samples) {
                QElapsedTimer timer;
                timer.start();
                mouse(QEvent::MouseButtonPress, Qt::LeftButton);
                sample = timer.nsecsElapsed();
                success = success && viewport.previewed_weight_vertices() > 0 &&
                          project.revision() == initial_revision;
                QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, {});
                QApplication::sendEvent(canvas, &cancel);
                success = success && viewport.previewed_weight_vertices() == 0;
            }
            std::ranges::sort(preview_samples);
            qInfo("Weight input to viewport geometry (100 strokes): median %.3f ms, P95 %.3f ms, P99 %.3f ms",
                  static_cast<double>(preview_samples[49]) / 1e6, static_cast<double>(preview_samples[94]) / 1e6,
                  static_cast<double>(preview_samples[98]) / 1e6);
            mouse(QEvent::MouseButtonPress, Qt::LeftButton);
            success = success && project.revision() == initial_revision;
            if (success && !capture.isEmpty()) {
                const auto image = dialog.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
                render::Image pixels{static_cast<std::uint32_t>(image.width()),
                                     static_cast<std::uint32_t>(image.height()), {}};
                const auto pitch = static_cast<std::size_t>(pixels.width) * 4;
                for (int row = 0; row < image.height(); ++row) {
                    const auto* scan = image.constScanLine(row);
                    pixels.rgba.insert(pixels.rgba.end(), scan, scan + pitch);
                }
                const auto png = render::encode_png(pixels);
                QFile file(capture);
                success = !png.empty() && file.open(QIODevice::WriteOnly) &&
                    file.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) ==
                        static_cast<qint64>(png.size());
                if (success && viewport.previewed_weight_vertices() > 0) {
                    const QFileInfo capture_file(capture);
                    const auto viewport_path = capture_file.absolutePath() + "/" +
                        capture_file.completeBaseName() + "-viewport.png";
                    QEventLoop wait_for_capture;
                    auto captured = std::make_shared<bool>(false);
                    viewport.capture(viewport_path, [loop = QPointer(&wait_for_capture), captured](bool ok) {
                        *captured = ok;
                        if (loop)
                            loop->quit();
                    });
                    QTimer::singleShot(3000, &wait_for_capture, &QEventLoop::quit);
                    wait_for_capture.exec();
                    success = *captured;
                } else {
                    success = false;
                }
            }
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
            QApplication::sendEvent(canvas, &escape);
            mouse(QEvent::MouseButtonRelease, {});
            success = success && project.revision() == initial_revision && project.object(mesh) == initial;
            mouse(QEvent::MouseButtonPress, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, {});
            success = success && project.revision() == initial_revision + 1 && project.object(mesh) != initial;
            if (success) {
                const auto painted = project.object(mesh);
                success = project.undo().has_value() && project.object(mesh) == initial &&
                          project.redo().has_value() && project.object(mesh) == painted;
            }
            if (success) {
                refresh();
                tools->setCurrentIndex(static_cast<int>(MeshCanvasTool::vertex));
                const auto vertex = geometry.vertices.front().id;
                const auto at = canvas->location(vertex);
                const auto moved = at + QPointF(5, -5);
                const auto send = [&](QEvent::Type type, QPointF where, Qt::MouseButton button,
                                      Qt::MouseButtons buttons) {
                    QMouseEvent event(type, where, where, button, buttons, {});
                    QApplication::sendEvent(canvas, &event);
                };
                const auto guard = project.revision();
                const auto before_drag = project.object(mesh);
                send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
                send(QEvent::MouseMove, moved, Qt::NoButton, Qt::LeftButton);
                success = project.revision() == guard;
                QKeyEvent cancel_drag(QEvent::KeyPress, Qt::Key_Escape, {});
                QApplication::sendEvent(canvas, &cancel_drag);
                send(QEvent::MouseButtonRelease, moved, Qt::LeftButton, {});
                success = success && project.object(mesh) == before_drag;
                send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
                send(QEvent::MouseMove, moved, Qt::NoButton, Qt::LeftButton);
                send(QEvent::MouseButtonRelease, moved, Qt::LeftButton, {});
                success = success && project.revision() == guard + 1 && project.object(mesh) != before_drag;
                if (success && !canvas->ffd.empty()) {
                    tools->setCurrentIndex(static_cast<int>(MeshCanvasTool::ffd_move));
                    const auto target = *canvas->ffd.begin();
                    const auto initial_binding = project.object(target.second.first);
                    copy_ffd->click();
                    const auto from = canvas->location(target.first);
                    const auto to = from + QPointF(6, -6);
                    const auto before_ffd = project.revision();
                    send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
                    send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
                    success = project.revision() == before_ffd;
                    send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {});
                    success = success && project.revision() == before_ffd + 1 &&
                              project.object(target.second.first) != initial_binding;
                    paste_ffd->click();
                    success = success && project.revision() == before_ffd + 2 &&
                              project.object(target.second.first) == initial_binding;
                }

            }
            dialog.accept();
        });
    }
    dialog.exec();
    viewport.clear_weight_preview();
    return success;
}

} // namespace

bool exercise_mesh_editor(QMainWindow& window, Viewport& viewport, const QString& capture) {
    auto& project = viewport.document();
    const auto active_character = viewport.previewed_character();
    const auto active = project.object(active_character);
    const auto* link = active ? std::get_if<CharacterDefinition>(&active->rig) : nullptr;
    if (link && link->external) {
        const auto folder = QFileInfo(viewport.project_path()).absolutePath().toUtf8();
        const auto directory = std::filesystem::path(std::u8string(folder.cbegin(), folder.cend()));
        auto external = ProjectFormat::load_rig_dependency(project, active_character, directory);
        if (!external) return false;
        const auto source_before = ProjectFormat::encode(**external);
        for (const auto mesh : (*external)->children(link->skeleton)) {
            const auto record = (*external)->object(mesh);
            const auto* geometry = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
            if (!geometry || geometry->bones.size() < 2) continue;
            if (!edit_mesh(window, viewport, mesh, true, nullptr, MeshCanvasTool::weights, capture,
                           active_character, external->get()))
                return false;
            const auto reopened = ProjectFormat::load_rig_dependency(project, active_character, directory);
            if (!reopened || !source_before) return false;
            const auto source_after = ProjectFormat::encode(**reopened);
            return source_after && *source_after == *source_before;
        }
        return false;
    }
    for (const auto id : viewport.document().traversal()) {
        const auto record = viewport.document().object(id);
        if (record)
            if (const auto* mesh = std::get_if<MeshDefinition>(&record->rig); mesh && mesh->bones.size() >= 2) {
                const auto character = viewport.previewed_character();
                if (character && !edit_mesh(window, viewport, id, true, nullptr, MeshCanvasTool::weights, {}, character))
                    return false;
                return edit_mesh(window, viewport, id, true, nullptr, MeshCanvasTool::weights, capture);
            }
    }
    return false;
}

bool exercise_rig_control_authoring(QMainWindow& window, Viewport& viewport, AnimationPanel& animation,
                                     input::ActionRegistry& registry) {
    const auto fail = [](int line) {
        qWarning() << "Native Rig Controls authoring failed at line" << line;
        return false;
    };
    if (!registry.invoke("project.new")) return fail(__LINE__);
    auto& project = viewport.document();
    const auto created_rig = project.execute(CreateObject{"Control Fixture Rig", {}, {}, {}, SkeletonDefinition{}});
    if (!created_rig || created_rig->created_objects.size() != 1) return fail(__LINE__);
    const auto rig = created_rig->created_objects.front();
    viewport.select_object(rig);
    auto* dock = window.findChild<QDockWidget*>("rigControls");
    auto* add = dock ? dock->findChild<QToolButton*>("rig.controls.add") : nullptr;
    auto* edit = dock ? dock->findChild<QToolButton*>("rig.controls.edit") : nullptr;
    auto* list = dock ? dock->findChild<QListWidget*>("rig.controls.list") : nullptr;
    if (!dock || !add || !edit || !list || !registry.invoke("view.rig_controls") ||
        !dock->isVisible() || !add->isEnabled() || edit->isEnabled()) return fail(__LINE__);

    const auto submit = [&](QToolButton& button, const char* name, const char* group, ControlValueKind kind,
                            double value, double minimum, double maximum, bool accept = true) {
        QObject callbacks;
        bool delivered = false;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* field_name = dialog->findChild<QLineEdit*>("rig.control.name");
            auto* field_group = dialog->findChild<QLineEdit*>("rig.control.group");
            auto* type = dialog->findChild<QComboBox*>("rig.control.kind");
            auto* number = dialog->findChild<QDoubleSpinBox*>("rig.control.value");
            auto* toggle = dialog->findChild<QCheckBox*>("rig.control.boolean");
            auto* low = dialog->findChild<QDoubleSpinBox*>("rig.control.minimum");
            auto* high = dialog->findChild<QDoubleSpinBox*>("rig.control.maximum");
            auto* box = dialog->findChild<QDialogButtonBox*>();
            if (!field_name || !field_group || !type || !number || !toggle || !low || !high || !box) {
                dialog->reject();
                return;
            }
            field_name->setText(QString::fromLatin1(name));
            field_group->setText(QString::fromLatin1(group));
            type->setCurrentIndex(static_cast<int>(kind));
            const bool boolean = kind == ControlValueKind::boolean;
            if (toggle->isVisible() != boolean || number->isVisible() == boolean ||
                low->isVisible() == boolean || high->isVisible() == boolean ||
                (!boolean && number->decimals() != (kind == ControlValueKind::discrete ? 0 : 5))) {
                dialog->reject();
                return;
            }
            if (boolean) toggle->setChecked(value != 0);
            else {
                number->setValue(value);
                low->setValue(minimum);
                high->setValue(maximum);
            }
            delivered = true;
            box->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        button.click();
        return delivered;
    };
    const auto check = [&](ObjectId id, const char* name, const char* group, ControlValueKind kind,
                           double value, double minimum, double maximum) {
        const auto record = project.object(id);
        const auto* definition = record ? std::get_if<ControlDefinition>(&record->rig) : nullptr;
        return definition && record->parent == rig && record->name == name && definition->group == group &&
               definition->kind == kind && definition->value == value &&
               definition->minimum == minimum && definition->maximum == maximum;
    };
    const auto create = [&](const char* name, ControlValueKind kind, double value, double minimum, double maximum) {
        const auto revision = project.revision();
        const auto history = project.history_usage();
        if (!submit(*add, name, "Face", kind, value, minimum, maximum)) return false;
        const auto id = viewport.selected_object();
        if (!check(id, name, "Face", kind, value, minimum, maximum) ||
            project.revision() != revision + 1 || project.history_usage().undo_entries != history.undo_entries + 1 ||
            !registry.invoke("history.undo") || project.object(id) || !registry.invoke("history.redo") ||
            !check(id, name, "Face", kind, value, minimum, maximum)) return false;
        viewport.select_object(id);
        return true;
    };
    if (!create("Head Tilt", ControlValueKind::scalar, 0.25, -2, 2)) return fail(__LINE__);
    const auto scalar = viewport.selected_object();
    if (!create("Eye Blink", ControlValueKind::boolean, 1, 0, 1)) return fail(__LINE__);
    const auto boolean = viewport.selected_object();
    if (!create("Mouth Shape", ControlValueKind::discrete, 2, 0, 4)) return fail(__LINE__);
    const auto discrete = viewport.selected_object();
    const auto find_label = [&] {
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->text() == "Face / Head Tilt") return i;
        return -1;
    };
    const auto row = find_label();
    if (row < 0) return fail(__LINE__);
    list->clearSelection();
    list->setCurrentRow(row);
    if (viewport.selected_object() != scalar || !edit->isEnabled()) return fail(__LINE__);
    const auto before = project.object(scalar);
    const auto revision = project.revision();
    const auto history = project.history_usage();
    if (!submit(*edit, "Discarded", "Unused", ControlValueKind::scalar, 1, -3, 3, false) ||
        project.object(scalar) != before || project.revision() != revision ||
        project.history_usage().undo_entries != history.undo_entries ||
        project.history_usage().redo_entries != history.redo_entries) return fail(__LINE__);
    if (!submit(*edit, "Head Turn", "Pose", ControlValueKind::scalar, 0.75, -3, 3) ||
        !check(scalar, "Head Turn", "Pose", ControlValueKind::scalar, 0.75, -3, 3) ||
        project.revision() != revision + 1 || project.history_usage().undo_entries != history.undo_entries + 1 ||
        !registry.invoke("history.undo") || project.object(scalar) != before ||
        !registry.invoke("history.redo") ||
        !check(scalar, "Head Turn", "Pose", ControlValueKind::scalar, 0.75, -3, 3)) return fail(__LINE__);
    const auto change_value = [&](ObjectId id, const char* name, ControlValueKind kind,
                                  double value, double minimum, double maximum) {
        viewport.select_object(id);
        const auto original = project.object(id);
        const auto edit_revision = project.revision();
        return submit(*edit, name, "Face", kind, value, minimum, maximum) &&
            check(id, name, "Face", kind, value, minimum, maximum) && project.revision() == edit_revision + 1 &&
            registry.invoke("history.undo") && project.object(id) == original &&
            registry.invoke("history.redo") && check(id, name, "Face", kind, value, minimum, maximum);
    };
    if (!change_value(boolean, "Eye Blink", ControlValueKind::boolean, 0, 0, 1) ||
        !change_value(discrete, "Mouth Shape", ControlValueKind::discrete, 3, 0, 5)) return fail(__LINE__);
    if (!registry.invoke("animation.mode") || add->isEnabled() || edit->isEnabled() ||
        !registry.invoke("animation.mode")) return fail(__LINE__);
    auto* reset = dock->findChild<QToolButton*>("rig.controls.reset");
    if (!reset || reset->isEnabled()) return fail(__LINE__);
    const auto setup_record = project.object(scalar);
    const auto clip = project.execute(CreateObject{"Control Reset Clip", {}, {}, {},
        AnimationDefinition{rig, 48000, 24, {}, {{scalar, AnimationChannel::control_value,
            {{1, 0, -0.5}, {2, 48000, 0.125}}}}}});
    if (!clip || clip->created_objects.size() != 1) return fail(__LINE__);
    const auto clip_id = clip->created_objects.front();
    if (!animation.exercise_ffd_reopened_clip(clip_id, 0)) return fail(__LINE__);
    viewport.select_object(scalar);
    registry.refresh_availability();
    if (!reset->isEnabled()) return fail(__LINE__);
    const auto original_clip = project.object(clip_id);
    const auto reset_revision = project.revision();
    const auto reset_history = project.history_usage();
    reset->click();
    if (!animation.exercise_ffd_pending(scalar, AnimationChannel::control_value, 0.75) ||
        project.object(clip_id) != original_clip || project.revision() != reset_revision ||
        !registry.invoke("animation.key_edited")) return fail(__LINE__);
    auto expected_clip = *original_clip;
    std::get<AnimationDefinition>(expected_clip.rig).tracks.front().keys.front().value = 0.75;
    if (project.object(clip_id) != expected_clip || project.object(scalar) != setup_record ||
        project.revision() != reset_revision + 1 ||
        project.history_usage().undo_entries != reset_history.undo_entries + 1 ||
        !registry.invoke("history.undo") || project.object(clip_id) != original_clip ||
        !registry.invoke("history.redo") || project.object(clip_id) != expected_clip) return fail(__LINE__);
    const auto no_op_revision = project.revision();
    reset->click();
    if (project.revision() != no_op_revision || !animation.exercise_pending_snapshot().second.empty())
        return fail(__LINE__);
    if (!registry.invoke("history.undo") || project.object(clip_id) != original_clip) return fail(__LINE__);
    const std::array other_edit{AnimationPreviewValue{boolean, AnimationChannel::control_value, 1}};
    animation.stage_inspector_values(other_edit);
    if (!animation.exercise_ffd_pending(boolean, AnimationChannel::control_value, 1) ||
        !registry.invoke("animation.auto_key")) return fail(__LINE__);
    const auto auto_revision = project.revision();
    reset->click();
    if (project.revision() != auto_revision + 1 || project.object(clip_id) != expected_clip ||
        project.object(scalar) != setup_record ||
        !animation.exercise_ffd_pending(boolean, AnimationChannel::control_value, 1) ||
        !registry.invoke("animation.auto_key") ||
        !registry.invoke("history.undo") || project.object(clip_id) != original_clip ||
        !registry.invoke("history.redo") || project.object(clip_id) != expected_clip) return fail(__LINE__);
    qInfo("Native Rig Controls Reset to Setup, Key Edited, Auto Key and Undo/Redo verified");
    const auto indicator = [&](ObjectId target_id, const QString& suffix, const QString& description) {
        QEventLoop loop;
        bool matched = false;
        const auto check_row = [&] {
            for (int row_index = 0; row_index < list->count(); ++row_index) {
                const auto* item = list->item(row_index);
                if (ObjectId{item->data(Qt::UserRole).toULongLong(), item->data(Qt::UserRole + 1).toULongLong()} != target_id)
                    continue;
                matched = item->text() == QStringLiteral("Pose / Head Turn") + suffix &&
                    item->toolTip() == description;
                if (matched) loop.quit();
                return;
            }
        };
        QTimer observe;
        QObject::connect(&observe, &QTimer::timeout, &loop, check_row);
        QTimer::singleShot(1000, &loop, &QEventLoop::quit);
        viewport.redraw();
        check_row();
        if (!matched) {
            observe.start(10);
            loop.exec();
        }
        return matched;
    };
    const auto empty_clip = project.execute(CreateObject{"Unkeyed Controls", {}, {}, {},
        AnimationDefinition{rig, 48000, 24, {}, {}}});
    if (!empty_clip || !animation.exercise_ffd_reopened_clip(clip_id, 0)) return fail(__LINE__);
    const auto indicator_revision = project.revision();
    const auto indicator_history = project.history_usage();
    if (!indicator(scalar, QStringLiteral("  ◆"), QStringLiteral("Key at playhead")) ||
        !animation.exercise_ffd_reopened_clip(clip_id, 24000) ||
        !indicator(scalar, QStringLiteral("  ◇"), QStringLiteral("Keys on other frames")) ||
        !animation.exercise_ffd_reopened_clip(empty_clip->created_objects.front(), 0) ||
        !indicator(scalar, {}, {}) ||
        !animation.exercise_ffd_reopened_clip(clip_id, 48000) ||
        !indicator(scalar, QStringLiteral("  ◆"), QStringLiteral("Key at playhead")) ||
        !registry.invoke("animation.mode") || !indicator(scalar, {}, {}) ||
        project.revision() != indicator_revision ||
        project.history_usage().undo_entries != indicator_history.undo_entries ||
        project.history_usage().redo_entries != indicator_history.redo_entries) return fail(__LINE__);
    qInfo("Native Rig Controls key indicators follow the playhead, clip and editor mode");
    auto* animate_value = dock->findChild<QToolButton*>("rig.controls.animate");
    auto* key_edited = dock->findChild<QToolButton*>("rig.controls.key");
    if (!animate_value || !key_edited || animate_value->isEnabled() || key_edited->isEnabled() ||
        !animation.exercise_ffd_reopened_clip(clip_id, 0)) return fail(__LINE__);
    viewport.select_object(scalar);
    registry.refresh_availability();
    if (!animate_value->isEnabled() || !key_edited->isEnabled()) return fail(__LINE__);
    const auto animate_with_slider = [&](int position, double expected, bool accept) {
        QObject callbacks;
        bool delivered = false;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* slider = dialog->findChild<QSlider*>("rig.controls.animated-slider");
            auto* number = dialog->findChild<QDoubleSpinBox*>("rig.controls.animated-value");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            if (!slider || !number || !buttons) { dialog->reject(); return; }
            slider->setValue(position);
            delivered = number->value() == expected;
            buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        animate_value->click();
        return delivered;
    };
    const auto animate_revision = project.revision();
    const auto animate_history = project.history_usage();
    if (!animate_with_slider(750, 1.5, false) || project.revision() != animate_revision ||
        !animation.exercise_pending_snapshot().second.empty() ||
        !animate_with_slider(750, 1.5, true) ||
        !animation.exercise_ffd_pending(scalar, AnimationChannel::control_value, 1.5) ||
        project.object(clip_id) != expected_clip || project.revision() != animate_revision) return fail(__LINE__);
    key_edited->click();
    auto manual_value = expected_clip;
    std::get<AnimationDefinition>(manual_value.rig).tracks.front().keys.front().value = 1.5;
    if (project.object(clip_id) != manual_value || project.object(scalar) != setup_record ||
        project.revision() != animate_revision + 1 ||
        project.history_usage().undo_entries != animate_history.undo_entries + 1 ||
        !registry.invoke("history.undo") || project.object(clip_id) != expected_clip ||
        !registry.invoke("history.redo") || project.object(clip_id) != manual_value ||
        !registry.invoke("animation.auto_key") || !animate_with_slider(250, -1.5, true)) return fail(__LINE__);
    auto automatic_value = manual_value;
    std::get<AnimationDefinition>(automatic_value.rig).tracks.front().keys.front().value = -1.5;
    if (project.object(clip_id) != automatic_value || project.object(scalar) != setup_record ||
        !registry.invoke("animation.auto_key") ||
        !registry.invoke("history.undo") || project.object(clip_id) != manual_value ||
        !registry.invoke("history.redo") || project.object(clip_id) != automatic_value) return fail(__LINE__);
    qInfo("Native Rig Controls Animate Value, slider, Key Edited and Auto Key verified");
    const auto verify_stepped = [&](ObjectId id, bool is_boolean, double initial, double manual, double automatic) {
        const auto setup = project.object(id);
        const auto created = project.execute(CreateObject{"Stepped Control Clip", {}, {}, {},
            AnimationDefinition{rig, 48000, 24, {}, {{id, AnimationChannel::control_value,
                {{1, 0, initial, Interpolation::stepped}, {2, 48000, initial, Interpolation::stepped}}}}}});
        if (!created) {
            qWarning() << "Could not create stepped control clip:" << QString::fromStdString(created.error().detail);
            return false;
        }
        if (!setup || created->created_objects.size() != 1) return false;
        const auto stepped_clip_id = created->created_objects.front();
        if (!animation.exercise_ffd_reopened_clip(stepped_clip_id, 0)) return false;
        viewport.select_object(id);
        registry.refresh_availability();
        if (!animate_value->isEnabled() || !key_edited->isEnabled()) return false;
        const auto submit_value = [&](double before, double value) {
            QObject callbacks;
            bool delivered = false;
            QTimer::singleShot(0, &callbacks, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto* checkbox = dialog->findChild<QCheckBox*>("rig.controls.animated-boolean");
                auto* number = dialog->findChild<QDoubleSpinBox*>("rig.controls.animated-value");
                auto* box = dialog->findChild<QDialogButtonBox*>();
                if (!box || dialog->findChild<QSlider*>("rig.controls.animated-slider") ||
                    (is_boolean ? (!checkbox || number || checkbox->isChecked() != (before != 0)) :
                     (checkbox || !number || number->decimals() != 0 || number->minimum() != 0 ||
                      number->maximum() != 5 || number->value() != before))) {
                    dialog->reject();
                    return;
                }
                if (checkbox) checkbox->setChecked(value != 0);
                else number->setValue(value);
                delivered = true;
                box->button(QDialogButtonBox::Ok)->click();
            });
            animate_value->click();
            return delivered;
        };
        const auto original = project.object(stepped_clip_id);
        const auto manual_revision = project.revision();
        const auto manual_history = project.history_usage();
        if (!original || !submit_value(initial, manual) ||
            !animation.exercise_ffd_pending(id, AnimationChannel::control_value, manual) ||
            project.object(stepped_clip_id) != original || project.revision() != manual_revision ||
            project.history_usage().undo_entries != manual_history.undo_entries) return false;
        key_edited->click();
        auto expected_manual = *original;
        std::get<AnimationDefinition>(expected_manual.rig).tracks.front().keys.front().value = manual;
        if (project.object(stepped_clip_id) != expected_manual || project.object(id) != setup ||
            project.revision() != manual_revision + 1 ||
            project.history_usage().undo_entries != manual_history.undo_entries + 1 ||
            !registry.invoke("history.undo") || project.object(stepped_clip_id) != original ||
            !registry.invoke("history.redo") || project.object(stepped_clip_id) != expected_manual) return false;

        const auto automatic_revision = project.revision();
        const auto automatic_history = project.history_usage();
        if (!registry.invoke("animation.auto_key") || !submit_value(manual, automatic) ||
            !registry.invoke("animation.auto_key")) return false;
        auto expected_automatic = expected_manual;
        std::get<AnimationDefinition>(expected_automatic.rig).tracks.front().keys.front().value = automatic;
        return project.object(stepped_clip_id) == expected_automatic && project.object(id) == setup &&
            project.revision() == automatic_revision + 1 &&
            project.history_usage().undo_entries == automatic_history.undo_entries + 1 &&
            animation.exercise_pending_snapshot().second.empty() &&
            registry.invoke("history.undo") && project.object(stepped_clip_id) == expected_manual &&
            registry.invoke("history.redo") && project.object(stepped_clip_id) == expected_automatic;
    };
    if (!verify_stepped(boolean, true, 0, 1, 0)) return fail(__LINE__);
    if (!verify_stepped(discrete, false, 1, 4, 2)) return fail(__LINE__);
    qInfo("Native Rig Controls Boolean and Discrete Animate Key Edited, Auto Key and Undo/Redo verified");
    if (!registry.invoke("animation.mode")) return fail(__LINE__);
    viewport.select_object(rig);
    bool pair_delivered = false;
    QObject pair_callbacks;
    QTimer::singleShot(0, &pair_callbacks, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* name = dialog->findChild<QLineEdit*>("rig.control.name");
        auto* group = dialog->findChild<QLineEdit*>("rig.control.group");
        auto* type = dialog->findChild<QComboBox*>("rig.control.kind");
        auto* x = dialog->findChild<QDoubleSpinBox*>("rig.control.value");
        auto* y = dialog->findChild<QDoubleSpinBox*>("rig.control.vector-y");
        auto* low = dialog->findChild<QDoubleSpinBox*>("rig.control.minimum");
        auto* high = dialog->findChild<QDoubleSpinBox*>("rig.control.maximum");
        auto* box = dialog->findChild<QDialogButtonBox*>();
        if (!name || !group || !type || !x || !y || !low || !high || !box) { dialog->reject(); return; }
        const auto choice = type->findText("2D Vector (paired scalars)");
        if (choice < 0) { dialog->reject(); return; }
        type->setCurrentIndex(choice);
        if (!y->isVisible()) { dialog->reject(); return; }
        name->setText("Aim");
        group->setText("Direction");
        x->setValue(0.25);
        y->setValue(-0.5);
        low->setValue(-3);
        high->setValue(3);
        pair_delivered = true;
        box->button(QDialogButtonBox::Ok)->click();
    });
    const auto pair_revision = project.revision();
    const auto pair_history = project.history_usage();
    add->click();
    const auto x_id = viewport.selected_object();
    const auto children = project.children(rig);
    const auto y_row = std::ranges::find_if(children, [&](ObjectId id) {
        return check(id, "Aim Y", "Direction", ControlValueKind::scalar, -0.5, -3, 3);
    });
    if (!pair_delivered || y_row == children.end() ||
        !check(x_id, "Aim X", "Direction", ControlValueKind::scalar, 0.25, -3, 3) ||
        project.revision() != pair_revision + 1 ||
        project.history_usage().undo_entries != pair_history.undo_entries + 1) return fail(__LINE__);
    const auto y_id = *y_row;
    const auto x_setup = project.object(x_id), y_setup = project.object(y_id);
    if (!registry.invoke("history.undo") || project.object(x_id) || project.object(y_id) ||
        !registry.invoke("history.redo") || project.object(x_id) != x_setup || project.object(y_id) != y_setup)
        return fail(__LINE__);
    const auto pair_clip = project.execute(CreateObject{"Aim Clip", {}, {}, {},
        AnimationDefinition{rig, 48000, 24, {}, {
            {x_id, AnimationChannel::control_value, {{1, 0, 0.25}}},
            {y_id, AnimationChannel::control_value, {{2, 0, -0.5}}}}}});
    if (!pair_clip || pair_clip->created_objects.size() != 1) return fail(__LINE__);
    const auto pair_clip_id = pair_clip->created_objects.front();
    if (!animation.exercise_ffd_reopened_clip(pair_clip_id, 0)) return fail(__LINE__);
    const auto original_pair = project.object(pair_clip_id);
    auto keyed_pair = *original_pair;
    for (auto& track : std::get<AnimationDefinition>(keyed_pair.rig).tracks)
        track.keys.front().value = track.target == x_id ? 1.5 : -1.5;
    viewport.select_object(x_id);
    if (!animate_with_slider(750, 1.5, true) || project.object(pair_clip_id) != original_pair) return fail(__LINE__);
    viewport.select_object(y_id);
    if (!animate_with_slider(250, -1.5, true) || project.object(pair_clip_id) != original_pair) return fail(__LINE__);
    key_edited->click();
    if (project.object(pair_clip_id) != keyed_pair ||
        !registry.invoke("history.undo") || project.object(pair_clip_id) != original_pair ||
        !registry.invoke("history.redo") || project.object(pair_clip_id) != keyed_pair ||
        project.object(x_id) != x_setup || project.object(y_id) != y_setup) return fail(__LINE__);
    qInfo("Native Rig Controls paired scalar vector creation, keying and Undo/Redo verified");
    if (!registry.invoke("animation.mode")) return fail(__LINE__);
    const auto create_drive = [&](ObjectId source, const QString& target, bool cycle = false) {
        viewport.select_object(source);
        const auto revision = project.revision();
        QObject callbacks;
        bool delivered = false, rejected = false;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* choice = dialog->findChild<QComboBox*>("drive.target");
            auto* low = dialog->findChild<QDoubleSpinBox*>("drive.output-min");
            auto* high = dialog->findChild<QDoubleSpinBox*>("drive.output-max");
            auto* box = dialog->findChild<QDialogButtonBox*>();
            const auto row = choice ? choice->findText(target) : -1;
            if (row < 0 || !low || !high || !box) { dialog->reject(); return; }
            choice->setCurrentIndex(row);
            low->setValue(0);
            high->setValue(1);
            delivered = true;
            if (cycle) QTimer::singleShot(0, &callbacks, [&] {
                if (auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    rejected = warning->text().contains("Driven control cycle");
                    warning->accept();
                }
            });
            box->button(QDialogButtonBox::Ok)->click();
        });
        if (!registry.invoke("mesh.create_drive") || !delivered) return false;
        return cycle ? rejected && project.revision() == revision : project.revision() == revision + 1;
    };
    if (!create_drive(x_id, "Head Turn · Rig control")) return fail(__LINE__);
    const auto drive_id = viewport.selected_object();
    if (!create_drive(x_id, "Aim Y · Rig control") ||
        !create_drive(y_id, "Head Turn · Rig control") ||
        !create_drive(scalar, "Aim X · Rig control", true)) return fail(__LINE__);
    const auto original_drive = project.object(drive_id);
    if (!original_drive || !std::holds_alternative<DriveDefinition>(original_drive->rig)) return fail(__LINE__);
    viewport.select_object(drive_id);
    bool graph_delivered = false;
    QObject graph_callbacks;
    QTimer::singleShot(0, &graph_callbacks, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* table = dialog->findChild<QTableWidget*>("drive.response.keys");
        auto* probe = dialog->findChild<QDoubleSpinBox*>("drive.response.input");
        auto* output = dialog->findChild<QLabel*>("drive.response.output");
        auto* box = dialog->findChild<QDialogButtonBox*>();
        if (!table || table->rowCount() != 2 || !probe || !output || !box) { dialog->reject(); return; }
        table->item(1, 1)->setText("2");
        probe->setValue(0);
        graph_delivered = output->text() == "Output contribution: 1";
        box->button(QDialogButtonBox::Ok)->click();
    });
    const auto graph_revision = project.revision();
    const auto graph_history = project.history_usage();
    if (!registry.invoke("mesh.edit_deformation") || !graph_delivered) return fail(__LINE__);
    auto expected_drive = *original_drive;
    std::get<DriveDefinition>(expected_drive.rig).response.back().output = 2;
    if (project.object(drive_id) != expected_drive || project.revision() != graph_revision + 1 ||
        project.history_usage().undo_entries != graph_history.undo_entries + 1 ||
        !registry.invoke("history.undo") || project.object(drive_id) != original_drive ||
        !registry.invoke("history.redo") || project.object(drive_id) != expected_drive) return fail(__LINE__);
    const auto evaluated_control = [&](const Project& source, double expected) {
        const auto compiled = compile_rig(source, rig);
        if (!compiled) return false;
        RigPose pose(*compiled);
        pose.evaluate();
        const auto value = pose.control_value(scalar);
        return value && std::abs(*value - expected) < 1e-10;
    };
    // X is 1/4. Its first response contributes 13/12. Its Y
    // response contributes 13/24, so Y is 1/24 and contributes 73/144.
    constexpr double driven = 337.0 / 144;
    constexpr double bypassed = 181.0 / 144;
    if (!evaluated_control(project, driven)) return fail(__LINE__);

    bool disabled = false;
    QObject disable_callbacks;
    QTimer::singleShot(0, &disable_callbacks, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* flag = dialog->findChild<QCheckBox*>("drive.enabled");
        auto* box = dialog->findChild<QDialogButtonBox*>();
        if (!flag || !box) { dialog->reject(); return; }
        flag->setChecked(false);
        disabled = true;
        box->button(QDialogButtonBox::Ok)->click();
    });
    if (!registry.invoke("mesh.edit_deformation") || !disabled || !evaluated_control(project, bypassed) ||
        !registry.invoke("history.undo") || project.object(drive_id) != expected_drive || !evaluated_control(project, driven))
        return fail(__LINE__);
    QObject delete_callbacks;
    QTimer::singleShot(0, &delete_callbacks, [] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            if (auto* yes = box->button(QMessageBox::Yes)) yes->click();
    });
    if (!registry.invoke("selection.delete") || project.object(drive_id) || !evaluated_control(project, bypassed) ||
        !registry.invoke("history.undo") || project.object(drive_id) != expected_drive || !evaluated_control(project, driven))
        return fail(__LINE__);
    const auto bone = project.execute(CreateObject{"Driver Test Bone", rig, {}, {}, BoneDefinition{}});
    if (!bone || bone->created_objects.size() != 1 ||
        !project.execute(CreateObject{"Driver Test Slot", bone->created_objects.front(), {}, {},
                                      SlotDefinition{0, "test"}}) ||
        !create_drive(x_id, "Driver Test Slot · Draw order")) return fail(__LINE__);
    const auto discrete_drive_id = viewport.selected_object();
    const auto discrete_drive = project.object(discrete_drive_id);
    const auto invalid_revision = project.revision();
    const auto invalid_history = project.history_usage();
    const bool invalid_dirty = project.dirty();
    bool invalid_rejected = false;
    QObject invalid_callbacks;
    QTimer::singleShot(0, &invalid_callbacks, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* combination = dialog->findChild<QComboBox*>("drive.combination");
        auto* box = dialog->findChild<QDialogButtonBox*>();
        if (!combination || !box) { dialog->reject(); return; }
        combination->setCurrentIndex(static_cast<int>(DriveCombination::add));
        QTimer::singleShot(0, &invalid_callbacks, [&] {
            if (auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                invalid_rejected = warning->text().contains("Discrete driven properties require stepped overrides");
                warning->accept();
            }
        });
        box->button(QDialogButtonBox::Ok)->click();
    });
    if (!registry.invoke("mesh.edit_deformation") || !invalid_rejected ||
        project.object(discrete_drive_id) != discrete_drive || project.revision() != invalid_revision ||
        project.dirty() != invalid_dirty || project.history_usage().undo_entries != invalid_history.undo_entries ||
        project.history_usage().redo_entries != invalid_history.redo_entries) return fail(__LINE__);

    const auto driven_bone = project.execute(CreateObject{"Slider Pose Bone", rig, {}, {}, BoneDefinition{.length = 2}});
    if (!driven_bone || driven_bone->created_objects.size() != 1) return fail(__LINE__);
    const auto bone_id = driven_bone->created_objects.front();
    const auto bone_setup = project.object(bone_id);
    if (!create_drive(x_id, "Slider Pose Bone · Translate X")) return fail(__LINE__);
    const auto x_drive = project.object(viewport.selected_object());
    if (!create_drive(x_id, "Slider Pose Bone · Translate Y")) return fail(__LINE__);
    const auto y_drive = project.object(viewport.selected_object());
    if (!x_drive || !y_drive) return fail(__LINE__);
    const auto pose_clip = project.execute(CreateObject{"Slider Pose Clip", {}, {}, {},
        AnimationDefinition{rig, 48000, 24, {}, {
            {x_id, AnimationChannel::control_value, {{1, 0, -1.5}, {2, 48000, -1.5}}},
            {bone_id, AnimationChannel::translation_x, {{3, 0, 10.}, {4, 48000, 14.}}},
            {bone_id, AnimationChannel::translation_y, {{5, 0, 20.}, {6, 48000, 24.}}}}}});
    if (!pose_clip || pose_clip->created_objects.size() != 1) return fail(__LINE__);
    const auto pose_clip_id = pose_clip->created_objects.front();
    if (!animation.exercise_ffd_reopened_clip(pose_clip_id, 0)) return fail(__LINE__);
    viewport.select_object(x_id);
    const auto original_pose_clip = project.object(pose_clip_id);
    auto keyed_pose_clip = *original_pose_clip;
    std::get<AnimationDefinition>(keyed_pose_clip.rig).tracks.front().keys.front().value = 1.5;
    const auto pose_matches = [&](Vector2 expected) {
        viewport.prepare_authoring_frame();
        const auto actual = viewport.inspector_bone_tip(bone_id);
        if (!actual || std::hypot(actual->x - expected.x, actual->y - expected.y) > 1e-9) {
            qWarning() << "Driven slider bone tip expected" << expected.x << expected.y
                       << "actual" << bool(actual) << actual.value_or(Vector2{}).x << actual.value_or(Vector2{}).y;
            return false;
        }
        return true;
    };
    // The two response curves add (slider + 3) / 6 to independent keyed X/Y tracks.
    // The horizontal bone adds another two units to the displayed tip X.
    const auto pose_revision = project.revision();
    const auto pose_history = project.history_usage();
    if (!pose_matches({12.25, 20.25}) ||
        !animate_with_slider(750, 1.5, false) || !pose_matches({12.25, 20.25}) ||
        !animate_with_slider(750, 1.5, true) || !pose_matches({12.75, 20.75}) ||
        project.object(pose_clip_id) != original_pose_clip || project.revision() != pose_revision ||
        project.history_usage().undo_entries != pose_history.undo_entries ||
        project.history_usage().redo_entries != pose_history.redo_entries) return fail(__LINE__);
    key_edited->click();
    if (project.object(pose_clip_id) != keyed_pose_clip || project.revision() != pose_revision + 1 ||
        project.history_usage().undo_entries != pose_history.undo_entries + 1 ||
        !pose_matches({12.75, 20.75}) || !registry.invoke("history.undo") ||
        project.object(pose_clip_id) != original_pose_clip || !pose_matches({12.25, 20.25}) ||
        !registry.invoke("history.redo") || project.object(pose_clip_id) != keyed_pose_clip ||
        !pose_matches({12.75, 20.75}) ||
        !animation.exercise_ffd_reopened_clip(pose_clip_id, 24000) || !pose_matches({14.5, 22.5}) ||
        project.object(bone_id) != bone_setup || project.object(x_id) != x_setup ||
        project.object(x_drive->id) != x_drive || project.object(y_drive->id) != y_drive) return fail(__LINE__);

#ifdef FOUNDATION_VIEWPORT_FORMAT
    QTemporaryDir saved;
    if (!saved.isValid()) return fail(__LINE__);
    const auto path = saved.filePath("controls.dynamo").toStdU16String();
    const std::filesystem::path file(path);
    if (!ProjectFormat::save(project, file)) return fail(__LINE__);
    const auto reopened = ProjectFormat::load(file);
    if (!reopened || (*reopened)->dirty() || (*reopened)->history_usage().undo_entries != 0 ||
        (*reopened)->history_usage().redo_entries != 0 || (*reopened)->object(drive_id) != expected_drive ||
        (*reopened)->object(discrete_drive_id) != discrete_drive ||
        (*reopened)->object(pair_clip_id) != keyed_pair ||
        (*reopened)->object(pose_clip_id) != keyed_pose_clip || (*reopened)->object(bone_id) != bone_setup ||
        (*reopened)->object(x_drive->id) != x_drive || (*reopened)->object(y_drive->id) != y_drive || !evaluated_control(**reopened, driven))
        return fail(__LINE__);
    const auto before_reopen = ProjectFormat::encode(project);
    const auto after_reopen = ProjectFormat::encode(**reopened);
    if (!before_reopen || !after_reopen || *before_reopen != *after_reopen) return fail(__LINE__);
    qInfo("Native Driven Parameters target selection, fan-out, fan-in, cycle rejection and curve preview verified");
    qInfo("Native Driven Parameters bypass, removal, invalid target diagnostics and persistence verified");
#endif
    qInfo("Native scalar slider preview, additive two-channel pose, keying and history verified");
    qInfo("Native Rig Controls dock creation, metadata, cancellation and atomic history verified");
    return true;
}

void register_mesh_editor(QMainWindow& window, Viewport& viewport, AnimationPanel& animation, input::ActionRegistry& registry) {
    auto* menu = window.menuBar()->addMenu(QStringLiteral("Mesh"));
    menu->setObjectName(QStringLiteral("dynamo.mesh-menu"));
    const auto action = [&](QString id, QString label, auto accepts, auto handler) {
        registry.menu(*menu, {std::move(id), std::move(label), "Mesh", {}, input::InputContext::global,
                              false, false, [&viewport, handler](input::Trigger) {
            auto& project = viewport.document();
            if (const auto selected = project.object(viewport.selected_object()))
                handler(*selected, EditContext{project.id(), project.revision()});
        }, [&viewport, accepts] {
            const auto row = viewport.document().object(viewport.selected_object());
            return row && accepts(row->rig);
        }, input::EditorMode::setup});
    };
    registry.menu(*menu, {"mesh.edit_deformation", "Edit Deformation Properties…", "Mesh", {},
        input::InputContext::global, false, false, [&window, &viewport, &animation, &registry](input::Trigger) {
            auto& project = viewport.document();
            const auto selected = project.object(viewport.selected_object());
            if (!selected)
                return;
            if (animation.is_animating()) {
                edit_animation_property(window, viewport, animation, *selected);
                return;
            }
            if (std::holds_alternative<ControlDefinition>(selected->rig)) {
                static_cast<void>(registry.invoke("rig.edit_control"));
                return;
            }
            auto definition = selected->rig;
            const EditContext context{project.id(), project.revision()};
            const auto session = viewport.project_session();
            const auto character = viewport.previewed_character();
            const bool drive = std::holds_alternative<DriveDefinition>(definition);
            const auto can_edit_drive = [&] {
                const auto actor = viewport.document().object(viewport.previewed_character());
                const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
                return !viewport.authoring_pose() && (!link || (!link->external && link->skeleton == selected->parent));
            };
            if (drive && !can_edit_drive()) return;
            if (edit_property(window, definition, grid_for(project, *selected)) &&
                (!drive || (!animation.is_animating() && viewport.project_session() == session &&
                 viewport.previewed_character() == character && viewport.selected_object() == selected->id &&
                 can_edit_drive())) && definition != selected->rig)
                apply_property(window, viewport, UpdateRig{selected->id, std::move(definition)}, context);
        }});
    registry.menu(*menu, {"mesh.edit_warp_lattice", "Edit Warp Lattice in Viewport", "Mesh", {},
        input::InputContext::global, false, false, [&registry](input::Trigger) {
            static_cast<void>(registry.invoke(QStringLiteral("mesh.viewport_warp")));
        }, [&registry] { return registry.available(QStringLiteral("mesh.viewport_warp")); }});
    registry.menu(*menu, {"mesh.inspect_warp_lattice", "Warp Lattice Values…", "Mesh", {},
        input::InputContext::global, false, false, [&window, &viewport, &animation](input::Trigger) {
            if (const auto selected = viewport.document().object(viewport.selected_object()))
                edit_lattice(window, viewport, animation, *selected);
        }});
    const auto warp_parent = [&viewport]() -> std::optional<ObjectRecord> {
        const auto& project = viewport.document();
        auto parent = project.object(viewport.selected_object());
        if (!parent) return std::nullopt;
        if (const auto* attachment = std::get_if<MeshAttachmentDefinition>(&parent->rig))
            parent = project.object(attachment->mesh);
        if (!parent || (!std::holds_alternative<MeshDefinition>(parent->rig) &&
                        !std::holds_alternative<WarpDefinition>(parent->rig))) return std::nullopt;
        const auto actor = project.object(viewport.previewed_character());
        if (const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr) {
            auto owner = parent;
            while (owner && std::holds_alternative<WarpDefinition>(owner->rig))
                owner = project.object(owner->parent);
            if (link->external || !owner || owner->parent != link->skeleton) return std::nullopt;
        }
        return parent;
    };
    registry.menu(*menu, {"mesh.create_warp", "Add Warp…", "Mesh", {}, input::InputContext::global,
        false, false, [&window, &viewport, &animation, warp_parent](input::Trigger) {
            const auto parent = warp_parent();
            if (!parent) return;
            WarpGrid grid{{-64, -64}, {64, 64}, 3, 3};
            if (const auto* mesh = std::get_if<MeshDefinition>(&parent->rig)) {
                BoundingBox2D bounds;
                for (const auto& vertex : mesh->vertices)
                    bounds.expand(vertex.position);
                grid.minimum = bounds.minimum;
                grid.maximum = bounds.maximum;
            } else {
                grid = std::get<WarpDefinition>(parent->rig).grid;
            }
            const auto selected = viewport.selected_object();
            const auto character = viewport.previewed_character();
            const auto session = viewport.project_session();
            const auto& project = viewport.document();
            const EditContext context{project.id(), project.revision()};
            RigDefinition definition = WarpDefinition{grid};
            if (edit_property(window, definition) && !animation.is_animating() && viewport.project_session() == session &&
                viewport.previewed_character() == character && viewport.selected_object() == selected)
                apply_property(window, viewport, CreateObject{"Warp", parent->id, {}, {}, std::move(definition)}, context);
        }, [warp_parent] { return warp_parent().has_value(); }, input::EditorMode::setup});
    action("mesh.warp_targets", "Edit Warp Targets…", [](const RigDefinition& rig) {
        return std::holds_alternative<WarpDefinition>(rig);
    }, [&window, &viewport](const auto& selected, EditContext context) {
        const auto* source = std::get_if<WarpDefinition>(&selected.rig);
        auto& project = viewport.document();
        const auto mesh = project.object(selected.parent);
        if (!source || !mesh || !std::holds_alternative<MeshDefinition>(mesh->rig))
            return;
        PropertyDialog dialog(window, QStringLiteral("Additional Mesh Targets"));
        auto* list = new QListWidget;
        std::vector<ObjectId> ids;
        for (const auto id : project.children(mesh->parent)) {
            const auto candidate = project.object(id);
            if (id == mesh->id || !candidate || !std::holds_alternative<MeshDefinition>(candidate->rig))
                continue;
            ids.push_back(id);
            auto* item = new QListWidgetItem(QString::fromStdString(candidate->name), list);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(std::ranges::find(source->additional_meshes, id) ==
                source->additional_meshes.end() ? Qt::Unchecked : Qt::Checked);
        }
        dialog.add(list);
        if (!dialog.accept())
            return;
        auto warp = *source;
        warp.additional_meshes.clear();
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked)
                warp.additional_meshes.push_back(ids[static_cast<std::size_t>(i)]);
        apply_property(window, viewport, UpdateRig{selected.id, std::move(warp)}, context);
    });
    action("mesh.create_warp_point", "Add Warp Control Point…", [](const RigDefinition& rig) {
        return std::holds_alternative<WarpDefinition>(rig);
    }, [&window, &viewport](const auto& selected, EditContext context) {
        const auto warp = std::get_if<WarpDefinition>(&selected.rig);
        if (!warp) return;
        PropertyDialog fields(window, QStringLiteral("Warp Control Point"));
        auto* column = fields.integer("Column", 0, 0, static_cast<int>(warp->grid.columns - 1));
        auto* row = fields.integer("Row", 0, 0, static_cast<int>(warp->grid.rows - 1));
        auto* x = fields.number("Offset X", 0);
        auto* y = fields.number("Offset Y", 0);
        if (fields.accept())
            apply_property(window, viewport, CreateObject{"Warp Control Point", selected.id, {}, {},
                WarpPointDefinition{static_cast<std::uint32_t>(column->value()), static_cast<std::uint32_t>(row->value()),
                                    {x->value(), y->value()}}}, context);
    });
    action("mesh.edit_stack", "Edit Deformer Stack…", [](const RigDefinition& rig) {
        return std::holds_alternative<MeshDefinition>(rig);
    }, [&window, &viewport, &animation](const auto& selected, EditContext context) {
        const auto geometry = std::get_if<MeshDefinition>(&selected.rig);
        if (!geometry) return;
        const auto session = viewport.project_session();
        const auto character = viewport.previewed_character();
        const auto owner = viewport.document().object(character);
        const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
        if (link && (link->external || link->skeleton != selected.parent)) return;
        auto stack = *geometry;
        const auto current = viewport.selected_stack_stage();
        std::uint64_t operation = current && current->mesh == selected.id ? current->operation : 0;
        if (edit_stack(window, stack, operation) && !animation.is_animating() &&
            viewport.project_session() == session && viewport.previewed_character() == character &&
            viewport.selected_object() == selected.id &&
            apply_property(window, viewport, UpdateRig{selected.id, std::move(stack)}, context))
            viewport.select_stack_stage({selected.id, operation});
    });
    auto* stage_controls = menu->addAction(QStringLiteral("Edit Selected Stage Controls in Viewport"));
    registry.bind(*stage_controls, QStringLiteral("mesh.stack_viewport_controls"));
    auto* stage_preview = menu->addAction(QStringLiteral("Toggle Selected Stage Result in Viewport"));
    registry.bind(*stage_preview, QStringLiteral("mesh.stack_preview"));
    auto* stack_dock = new DeformerStackDock(window, viewport, registry);
    registry.menu(*menu, {"mesh.show_stack", "Deformer Stack", "Views", {}, input::InputContext::global,
        false, false, [stack_dock](input::Trigger) { stack_dock->show(); stack_dock->raise(); }});
    registry.menu(*menu, {"mesh.inspect_stages", "Inspect Deformation Stages…", "Mesh", {},
        input::InputContext::global, false, false, [&window, &viewport](input::Trigger) {
            const auto result = viewport.inspect_mesh_stages(viewport.selected_object());
            if (!result) {
                QMessageBox::warning(&window, QStringLiteral("Deformation Stages"), QString::fromStdString(result.error().detail));
                return;
            }
            PropertyDialog dialog(window, QStringLiteral("Deformation Stages"));
            auto* table = new QTableWidget;
            table->setColumnCount(3);
            table->setHorizontalHeaderLabels({"Vertex", "X", "Y"});
            table->setMinimumSize(400, 300);
            table->setEditTriggers(QAbstractItemView::NoEditTriggers);
            table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            QStringList names;
            const std::array labels{"FFD", "Warp", "Affine", "Skinning"};
            for (const auto& stage : *result)
                names.push_back(QStringLiteral("%1 · %2").arg(QString::fromLatin1(labels[static_cast<unsigned>(stage.kind)]),
                    stage.posed_space ? QStringLiteral("Posed") : stage.enabled ? QStringLiteral("Mesh-local") :
                                                                                QStringLiteral("Disabled")));
            auto* choices = dialog.options("Stage", names, 0);
            const auto fill = [&](int selection) {
                const auto& positions = (*result)[static_cast<std::size_t>(selection)].positions;
                table->setRowCount(static_cast<int>(positions.size()));
                for (int i = 0; i < table->rowCount(); ++i) {
                    const auto& value = positions[static_cast<std::size_t>(i)];
                    table->setItem(i, 0, new QTableWidgetItem(QString::number(i + 1)));
                    table->setItem(i, 1, new QTableWidgetItem(QString::number(value.x, 'g', 12)));
                    table->setItem(i, 2, new QTableWidgetItem(QString::number(value.y, 'g', 12)));
                }
            };
            QObject::connect(choices, &QComboBox::currentIndexChanged, table, fill);
            dialog.add(table);
            fill(0);
            static_cast<void>(dialog.accept());
        }});
    action("mesh.bind_stack_strength", "Bind Stack Strength…", [](const RigDefinition& rig) {
        return std::holds_alternative<MeshDefinition>(rig);
    }, [&window, &viewport](const auto& selected, EditContext context) {
        const auto mesh = std::get_if<MeshDefinition>(&selected.rig);
        if (!mesh) return;
        PropertyDialog fields(window, QStringLiteral("Stack Strength Binding"));
        QStringList names;
        std::vector<std::uint64_t> operations;
        std::set<std::uint64_t> bound;
        for (const auto id : viewport.document().children(selected.id)) {
            const auto object = viewport.document().object(id);
            if (const auto* value = object ? std::get_if<StackStrengthDefinition>(&object->rig) : nullptr)
                bound.insert(value->operation);
        }
        const std::array labels{"FFD", "Warp", "Affine", "Skinning"};
        for (const auto& operation : mesh->stack) {
            if (operation.kind == DeformerKind::skinning || bound.contains(operation.id)) continue;
            operations.push_back(operation.id);
            names.push_back(QStringLiteral("%1 (%2)").arg(QString::fromLatin1(labels[static_cast<unsigned>(operation.kind)]))
                                                        .arg(operation.id));
        }
        if (names.empty()) return;
        auto* selector = fields.options("Operation", names, 0);
        if (fields.accept()) {
            const auto index = static_cast<std::size_t>(selector->currentIndex());
            apply_property(window, viewport, CreateObject{names[selector->currentIndex()].toStdString(), selected.id, {}, {},
                StackStrengthDefinition{operations[index]}}, context);
        }
    });
    action("mesh.create_drive", "Add Driven Parameter…", [](const RigDefinition& rig) {
        const auto* control = std::get_if<ControlDefinition>(&rig); return control && control->minimum != control->maximum;
    }, [&window, &viewport, &registry](const auto& selected, EditContext context) {
        const auto control = std::get_if<ControlDefinition>(&selected.rig);
        if (!control || control->minimum == control->maximum || control_owner(viewport, true) != selected.parent) return;
        const auto session = viewport.project_session();
        const auto character = viewport.previewed_character();
        PropertyDialog fields(window, QStringLiteral("New Driven Parameter"));
        std::vector<std::pair<ObjectId, AnimationChannel>> properties;
        QStringList names;
        const auto add = [&](const ObjectRecord& target, AnimationChannel property, QString label) {
            properties.emplace_back(target.id, property);
            names.push_back(QStringLiteral("%1 · %2").arg(QString::fromStdString(target.name), label));
        };
        auto& project = viewport.document();
        for (const auto id : project.traversal()) {
            const auto target = project.object(id);
            if (!target || target->id == selected.id) continue;
            auto owner = target;
            while (owner && !std::holds_alternative<SkeletonDefinition>(owner->rig))
                owner = project.object(owner->parent);
            if (!owner || owner->id != selected.parent) continue;
            for (unsigned index = 0; index <= static_cast<unsigned>(AnimationChannel::stack_strength); ++index) {
                const auto channel = static_cast<AnimationChannel>(index);
                if (animation_target_matches(channel, target->rig))
                    add(*target, channel, QString::fromLatin1(animation_channel_info(channel).label));
            }
        }
        if (properties.empty()) return;
        auto* target_choice = fields.options("Target", names, 0);
        target_choice->setObjectName("drive.target");
        auto* first = fields.number("Output at minimum", 0);
        auto* last = fields.number("Output at maximum", 1);
        first->setObjectName("drive.output-min");
        last->setObjectName("drive.output-max");
        if (fields.accept() && viewport.project_session() == session && viewport.previewed_character() == character &&
            viewport.document().revision() == context.revision && viewport.selected_object() == selected.id &&
            registry.mode() == input::EditorMode::setup && control_owner(viewport, true) == selected.parent) {
            const auto [target, property] = properties[static_cast<std::size_t>(target_choice->currentIndex())];
            DriveDefinition drive{selected.id, target, property,
                                  {{control->minimum, first->value()}, {control->maximum, last->value()}}};
            using enum AnimationChannel;
            if (property == attachment || property == ik_bend || property == draw_order) {
                drive.combination = DriveCombination::override_value;
                drive.interpolation = ResponseInterpolation::stepped;
            }
            if (property == attachment) {
                std::set<std::string> keys{""};
                for (const auto neighbor : project.children(selected.parent)) {
                    const auto candidate = project.object(neighbor);
                    if (const auto* skin = candidate ? std::get_if<SkinDefinition>(&candidate->rig) : nullptr)
                        for (const auto& entry : skin->entries)
                            if (entry.slot == target)
                                keys.insert(entry.key);
                }
                drive.attachment_choices.assign(keys.begin(), keys.end());
            }
            apply_property(window, viewport, CreateObject{"Driven Parameter", selected.parent, {}, {}, std::move(drive)}, context);
        }
    });
    for (const auto& [id, label, button, edit] : std::array{
             std::tuple{"mesh.create_rig_control", "Add Rig Control…", "rig.controls.add", false},
             std::tuple{"rig.edit_control", "Edit Rig Control…", "rig.controls.edit", true}}) {
        auto* menu_action = registry.menu(*menu, {id, label, edit ? "Rig" : "Mesh", {}, input::InputContext::global,
            false, false, [&window, &viewport, &registry, edit](input::Trigger) {
                author_control(window, viewport, registry, edit);
            }, [&viewport, edit] { return control_owner(viewport, edit).has_value(); }, input::EditorMode::setup});
        if (auto* control_button = window.findChild<QToolButton*>(QString::fromLatin1(button)))
            control_button->setDefaultAction(menu_action);
    }
    const auto animated_control_target = [&viewport, &animation]() -> std::optional<ObjectRecord> {
        if (viewport.selected_objects().size() != 1 ||
            !animation.can_edit_inspector_channel(viewport.selected_object(), AnimationChannel::control_value))
            return {};
        const auto record = viewport.document().object(viewport.selected_object());
        if (!record || !std::holds_alternative<ControlDefinition>(record->rig)) return {};
        const auto actor = viewport.document().object(viewport.previewed_character());
        const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
        if (link && (link->external || link->skeleton != record->parent)) return {};
        return record;
    };
    auto* reset = registry.menu(*menu, {"rig.reset_control", "Reset Rig Control to Setup", "Rig", {},
        input::InputContext::global, false, false, [&animation, animated_control_target](input::Trigger) {
            const auto record = animated_control_target();
            if (!record) return;
            const auto setup = std::get<ControlDefinition>(record->rig).value;
            if (animation.deformation_value(record->id, AnimationChannel::control_value, setup) == setup) return;
            animation.pause_deformation_playback();
            const std::array values{AnimationPreviewValue{record->id, AnimationChannel::control_value, setup}};
            animation.stage_inspector_values(values, true);
        }, [animated_control_target] { return animated_control_target().has_value(); }, input::EditorMode::animate});
    if (auto* button = window.findChild<QToolButton*>("rig.controls.reset")) {
        button->setDefaultAction(reset);
        button->setText("Reset to Setup");
    }
    auto* animate_value = registry.menu(*menu, {"rig.animate_control", "Animate Rig Control Value…", "Rig", {},
        input::InputContext::global, false, false,
        [&window, &viewport, &animation, animated_control_target](input::Trigger) {
            const auto record = animated_control_target();
            if (!record) return;
            animation.pause_deformation_playback();
            const auto session = viewport.project_session();
            const auto revision = viewport.document().revision();
            const auto character = viewport.previewed_character();
            const auto clip = animation.hierarchy_clip();
            const auto tick = viewport.authoring_tick();
            const auto& control = std::get<ControlDefinition>(record->rig);
            const auto current = animation.deformation_value(record->id, AnimationChannel::control_value, control.value);
            PropertyDialog fields(window, QStringLiteral("Animate Rig Control"));
            QCheckBox* toggle = nullptr;
            QDoubleSpinBox* number = nullptr;
            if (control.kind == ControlValueKind::boolean) {
                toggle = fields.check("Value", current >= 0.5);
                toggle->setObjectName("rig.controls.animated-boolean");
            } else {
                const auto low = control.clamp ? control.minimum : std::min(-1e6, current);
                const auto high = control.clamp ? control.maximum : std::max(1e6, current);
                number = fields.number("Value", current, low, high);
                number->setObjectName("rig.controls.animated-value");
                number->setDecimals(control.kind == ControlValueKind::discrete ? 0 : 6);
                if (control.kind == ControlValueKind::scalar && control.clamp && high > low && std::isfinite(high - low)) {
                    auto* slider = new QSlider(Qt::Horizontal);
                    slider->setAccessibleName("Rig control value");
                    slider->setObjectName("rig.controls.animated-slider");
                    slider->setRange(0, 1000);
                    const auto sync = [slider, low, high](double value) {
                        const QSignalBlocker blocked(slider);
                        slider->setValue(static_cast<int>(std::lround(std::clamp((value - low) / (high - low), 0.0, 1.0) * 1000)));
                    };
                    sync(number->value());
                    QObject::connect(number, &QDoubleSpinBox::valueChanged, slider, sync);
                    QObject::connect(slider, &QSlider::valueChanged, number, [number, low, high](int value) {
                        number->setValue(std::lerp(low, high, value / 1000.0));
                    });
                    fields.add(slider);
                }
            }
            const auto read = [&] { return toggle ? (toggle->isChecked() ? 1.0 : 0.0) : number->value(); };
            const auto displayed = read();
            if (!fields.accept() || read() == displayed || viewport.project_session() != session ||
                viewport.document().revision() != revision || viewport.previewed_character() != character ||
                animation.hierarchy_clip() != clip || viewport.authoring_tick() != tick ||
                animated_control_target() != record) return;
            const std::array values{AnimationPreviewValue{record->id, AnimationChannel::control_value, read()}};
            animation.stage_inspector_values(values, true);
        }, [animated_control_target] { return animated_control_target().has_value(); }, input::EditorMode::animate});
    if (auto* button = window.findChild<QToolButton*>("rig.controls.animate")) {
        button->setDefaultAction(animate_value);
        button->setText("Animate Value…");
    }
    if (auto* button = window.findChild<QToolButton*>("rig.controls.key")) {
        // Key Edited uses Timeline semantics for all pending edits at this playhead.
        auto* key = new QAction(QStringLiteral("Key Edited"), button);
        key->setToolTip("Key the active clip's pending edits");
        registry.bind(*key, "animation.key_edited");
        button->setDefaultAction(key);
    }
    registry.menu(*menu, {"mesh.from_region", "Create Mesh from Region…", "Mesh", {},
        input::InputContext::global, false, false, [&window, &viewport](input::Trigger) {
            auto& project = viewport.document();
            const auto commands = mesh_from_region(project, viewport.selected_object());
            if (!commands) {
                QMessageBox::warning(&window, QStringLiteral("Create Mesh"), QString::fromStdString(commands.error().detail));
                return;
            }
            const auto created = project.execute(*commands, {project.id(), project.revision()});
            if (!created)
                QMessageBox::warning(&window, QStringLiteral("Create Mesh"), QString::fromStdString(created.error().detail));
            else {
                viewport.select_object(created->created_objects.front());
                viewport.redraw();
            }
        }, [&viewport] {
            const auto row = viewport.document().object(viewport.selected_object());
            return row && std::holds_alternative<RegionDefinition>(row->rig);
        }, input::EditorMode::setup});
    const auto open = [&window, &viewport, &animation](MeshCanvasTool preferred) {
        const auto selected = viewport.document().object(viewport.selected_object());
        if (!selected)
            return;
        if (std::holds_alternative<MeshDefinition>(selected->rig))
            edit_mesh(window, viewport, selected->id, false, &animation, preferred);
        else if (const auto attachment = std::get_if<MeshAttachmentDefinition>(&selected->rig))
            edit_mesh(window, viewport, attachment->mesh, false, &animation, preferred);
    };
    registry.menu(*menu, {"mesh.edit_character_weights", "Edit Character Weights…", "Mesh", {},
        input::InputContext::global, false, false, [&window, &viewport](input::Trigger) {
            auto& project = viewport.document();
            const auto character = viewport.previewed_character();
            const auto record = project.object(character);
            const auto* link = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
            if (!link) return;
            std::unique_ptr<Project> external;
            if (link->external) {
                const auto path = QFileInfo(viewport.project_path()).absolutePath().toUtf8();
                auto opened = ProjectFormat::load_rig_dependency(project, character,
                    std::filesystem::path(std::u8string(path.cbegin(), path.cend())));
                if (!opened) {
                    QMessageBox::warning(&window, QStringLiteral("Character Weights"),
                        QString::fromStdString(opened.error().detail));
                    return;
                }
                external = std::move(*opened);
            }
            const auto& source = external ? *external : project;
            const auto selected = source.object(viewport.selected_object());
            ObjectId mesh;
            if (selected) {
                if (const auto* attachment = std::get_if<MeshAttachmentDefinition>(&selected->rig))
                    mesh = attachment->mesh;
                else if (std::holds_alternative<MeshDefinition>(selected->rig))
                    mesh = selected->id;
            }
            if (!mesh && external) {
                QStringList names;
                std::vector<ObjectId> meshes;
                for (const auto id : source.children(link->skeleton)) {
                    const auto candidate = source.object(id);
                    if (candidate && std::holds_alternative<MeshDefinition>(candidate->rig)) {
                        names.push_back(QString("%1 (%2)").arg(QString::fromStdString(candidate->name),
                                                               QString::fromStdString(id_string(id))));
                        meshes.push_back(id);
                    }
                }
                if (meshes.empty()) return;
                bool accepted = false;
                const auto name = QInputDialog::getItem(&window, QStringLiteral("Character Weights"), QStringLiteral("Mesh"),
                                                        names, 0, false, &accepted);
                if (accepted)
                    mesh = meshes[static_cast<std::size_t>(names.indexOf(name))];
            }
            const auto geometry = source.object(mesh);
            if (geometry && geometry->parent == link->skeleton && std::holds_alternative<MeshDefinition>(geometry->rig))
                edit_mesh(window, viewport, mesh, false, nullptr, MeshCanvasTool::weights, {}, character, external.get());
        }, [&viewport] {
            const auto character = viewport.document().object(viewport.previewed_character());
            const auto* link = character ? std::get_if<CharacterDefinition>(&character->rig) : nullptr;
            if (!link) return false;
            if (link->external) return !viewport.project_path().isEmpty();
            const auto selected = viewport.document().object(viewport.selected_object());
            if (!selected) return false;
            const auto* attachment = std::get_if<MeshAttachmentDefinition>(&selected->rig);
            const auto geometry = attachment ? viewport.document().object(attachment->mesh) : selected;
            return geometry && geometry->parent == link->skeleton &&
                   std::holds_alternative<MeshDefinition>(geometry->rig);
        }, input::EditorMode::setup});
    registry.menu(*menu, {"mesh.edit", "Edit Mesh in Viewport", "Attachments", "Mesh - Edit Mesh",
        input::InputContext::global, false, false, [&registry](input::Trigger) {
            static_cast<void>(registry.invoke(QStringLiteral("mesh.viewport_vertices")));
        }, [&registry] { return registry.available(QStringLiteral("mesh.viewport_vertices")); }});
    for (const auto& [id, label] : std::array{
             std::pair{"ffd.translate", "FFD Translate"}, std::pair{"ffd.rotate", "FFD Rotate"},
             std::pair{"ffd.scale", "FFD Uniform Scale"}, std::pair{"ffd.scale_x", "FFD Scale World X"},
             std::pair{"ffd.scale_y", "FFD Scale World Y"},
             std::pair{"ffd.clear_offsets", "Clear Selected FFD Offsets"},
             std::pair{"ffd.reset_to_setup", "Reset Selected FFD to Setup"},
             std::pair{"ffd.copy_pose", "Copy FFD Pose"}, std::pair{"ffd.paste_pose", "Paste FFD Pose"},
             std::pair{"ffd.foldover_overlay", "Toggle FFD Foldover Diagnostics"},
             std::pair{"ffd.soft.toggle", "Toggle FFD Soft Selection"},
             std::pair{"ffd.soft.radius", "FFD Soft Selection Radius…"},
             std::pair{"ffd.soft.exponent", "FFD Soft Selection Falloff…"}}) {
        auto* ffd_item = menu->addAction(QString::fromUtf8(label));
        registry.bind(*ffd_item, QString::fromUtf8(id));
    }
    const auto mesh_selected = [&viewport] {
        const auto row = viewport.document().object(viewport.selected_object());
        return row && (std::holds_alternative<MeshDefinition>(row->rig) ||
                       std::holds_alternative<MeshAttachmentDefinition>(row->rig));
    };
    registry.menu(*menu, {"mesh.inspect_geometry", "Mesh Geometry Values…", "Mesh", {},
        input::InputContext::global, false, false, [open](input::Trigger) { open(MeshCanvasTool::vertex); }, mesh_selected});
    registry.menu(*menu, {"mesh.show_tools", "Mesh Tools", "Views", "Mesh Tools View",
        input::InputContext::global, false, false, [open](input::Trigger) { open(MeshCanvasTool::vertex); }, mesh_selected});
    auto* weights_dock = new QDockWidget(QStringLiteral("Viewport Weights"), &window);
    weights_dock->setObjectName(QStringLiteral("dynamo.viewport-weights"));
    weights_dock->setTitleBarWidget(new DockTabHeader(window, *weights_dock));
    auto* controls = new QWidget(weights_dock);
    auto* weights_form = new QFormLayout(controls);
    weights_dock->setWidget(controls);
    window.addDockWidget(Qt::RightDockWidgetArea, weights_dock);
    weights_dock->hide();
    auto* influence_list = new QComboBox(controls);
    influence_list->setObjectName(QStringLiteral("weights.influence"));
    auto* lock_influence = new QCheckBox(QStringLiteral("Lock active influence"), controls);
    lock_influence->setObjectName(QStringLiteral("weights.lock"));
    auto* brush_mode = new QComboBox(controls);
    brush_mode->setObjectName(QStringLiteral("weights.mode"));
    brush_mode->addItems({QStringLiteral("Add"), QStringLiteral("Subtract"),
                          QStringLiteral("Replace"), QStringLiteral("Smooth")});
    const auto number = [&](const QString& label, double minimum, double maximum, double initial) {
        auto* field = new QDoubleSpinBox(controls);
        field->setDecimals(4);
        field->setRange(minimum, maximum);
        field->setValue(initial);
        weights_form->addRow(label, field);
        return field;
    };
    weights_form->addRow(QStringLiteral("Active bone"), influence_list);
    weights_form->addRow(lock_influence);
    weights_form->addRow(QStringLiteral("Brush mode"), brush_mode);
    auto* radius = number(QStringLiteral("Radius (px)"), 1, 512, viewport.weight_brush().radius);
    radius->setObjectName(QStringLiteral("weights.radius"));
    auto* strength = number(QStringLiteral("Strength"), 0, 1, viewport.weight_brush().strength);
    strength->setObjectName(QStringLiteral("weights.strength"));
    auto* falloff = number(QStringLiteral("Falloff"), 0.1, 10, viewport.weight_brush().falloff);
    falloff->setObjectName(QStringLiteral("weights.falloff"));
    auto* picking = new QCheckBox(QStringLiteral("Select vertices in viewport"), controls);
    picking->setObjectName(QStringLiteral("weights.select_vertices"));
    weights_form->addRow(picking);
    auto* inspected = new QLabel(controls);
    inspected->setObjectName(QStringLiteral("weights.inspected"));
    weights_form->addRow(QStringLiteral("Selected weight"), inspected);
    auto* numeric = number(QStringLiteral("Set selected weight"), 0, 1, 1);
    numeric->setObjectName(QStringLiteral("weights.numeric"));
    auto* status = new QLabel(controls);
    status->setObjectName(QStringLiteral("weights.status"));
    status->setWordWrap(true);
    const auto command_button = [&](const QString& text, Viewport::WeightAssignment operation) {
        auto* button = new QPushButton(text, controls);
        weights_form->addRow(button);
        QObject::connect(button, &QPushButton::clicked, controls, [&viewport, status, numeric, operation] {
            const auto error = viewport.assign_viewport_weights(operation, numeric->value());
            status->setText(error.isEmpty() ? QStringLiteral("Weights updated.") : error);
        });
        return button;
    };
    auto* assign = command_button(QStringLiteral("Assign Selected"), Viewport::WeightAssignment::numeric);
    assign->setObjectName(QStringLiteral("weights.assign"));
    auto* automatic = command_button(QStringLiteral("Auto Weights"), Viewport::WeightAssignment::automatic);
    automatic->setObjectName(QStringLiteral("weights.automatic"));
    auto* inherit = command_button(QStringLiteral("Reset to Inherited"), Viewport::WeightAssignment::inherit);
    inherit->setObjectName(QStringLiteral("weights.inherit"));
    weights_form->addRow(status);
    auto* cleanup_toggle = new QCheckBox(QStringLiteral("Weight cleanup"), controls);
    cleanup_toggle->setObjectName(QStringLiteral("weights.cleanup"));
    weights_form->addRow(cleanup_toggle);
    auto* cleanup_panel = new QWidget(controls);
    auto* cleanup_form = new QFormLayout(cleanup_panel);
    cleanup_form->setContentsMargins(0, 0, 0, 0);
    weights_form->addRow(cleanup_panel);
    cleanup_panel->hide();
    auto* prune_enabled = new QCheckBox(QStringLiteral("Prune small influences"), cleanup_panel);
    prune_enabled->setObjectName(QStringLiteral("weights.cleanup.prune"));
    cleanup_form->addRow(prune_enabled);
    auto* threshold = new QDoubleSpinBox(cleanup_panel);
    threshold->setRange(0, 1);
    threshold->setDecimals(6);
    threshold->setSingleStep(0.01);
    threshold->setEnabled(false);
    threshold->setObjectName(QStringLiteral("weights.cleanup.threshold"));
    cleanup_form->addRow(QStringLiteral("Normalized threshold"), threshold);
    auto* limit = new QSpinBox(cleanup_panel);
    limit->setSpecialValueText(QStringLiteral("Unlimited"));
    limit->setRange(0, 0);
    limit->setObjectName(QStringLiteral("weights.cleanup.limit"));
    cleanup_form->addRow(QStringLiteral("Maximum influences"), limit);
    auto* preview_cleanup = new QPushButton(QStringLiteral("Preview Selected"), cleanup_panel);
    preview_cleanup->setObjectName(QStringLiteral("weights.cleanup.preview"));
    auto* apply_cleanup = new QPushButton(QStringLiteral("Apply"), cleanup_panel);
    apply_cleanup->setObjectName(QStringLiteral("weights.cleanup.apply"));
    apply_cleanup->setEnabled(false);
    cleanup_form->addRow(preview_cleanup, apply_cleanup);
    const auto invalidate_cleanup = [&viewport, apply_cleanup, status] {
        viewport.cancel_weight_cleanup();
        apply_cleanup->setEnabled(false);
        status->clear();
    };
    QObject::connect(cleanup_toggle, &QCheckBox::toggled, cleanup_panel,
        [cleanup_panel, invalidate_cleanup](bool enabled) {
            cleanup_panel->setVisible(enabled);
            invalidate_cleanup();
        });
    QObject::connect(prune_enabled, &QCheckBox::toggled, cleanup_panel, [threshold, invalidate_cleanup](bool enabled) {
        threshold->setEnabled(enabled);
        invalidate_cleanup();
    });
    QObject::connect(threshold, &QDoubleSpinBox::valueChanged, cleanup_panel, invalidate_cleanup);
    QObject::connect(limit, &QSpinBox::valueChanged, cleanup_panel, invalidate_cleanup);
    registry.add({"mesh.preview_weight_cleanup", "Preview Selected Weight Cleanup", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, status, prune_enabled, threshold, limit, apply_cleanup](input::Trigger) {
            WeightCleanupOptions options;
            if (prune_enabled->isChecked()) options.threshold = threshold->value();
            options.maximum_influences = static_cast<std::size_t>(limit->value());
            status->setText(viewport.stage_weight_cleanup(options));
            apply_cleanup->setEnabled(viewport.weight_cleanup_ready());
        }, [&viewport, cleanup_panel] { return cleanup_panel->isVisible() && viewport.weight_tool_active(); },
        input::EditorMode::setup});
    registry.add({"mesh.apply_weight_cleanup", "Apply Weight Cleanup", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, status, apply_cleanup](input::Trigger) {
            const auto error = viewport.apply_weight_cleanup();
            status->setText(error.isEmpty() ? QStringLiteral("Weight cleanup applied.") : error);
            apply_cleanup->setEnabled(false);
        }, [&viewport, cleanup_panel] { return cleanup_panel->isVisible() && viewport.weight_cleanup_ready(); },
        input::EditorMode::setup});
    QObject::connect(preview_cleanup, &QPushButton::clicked, cleanup_panel, [&registry] {
        static_cast<void>(registry.invoke("mesh.preview_weight_cleanup"));
    });
    QObject::connect(apply_cleanup, &QPushButton::clicked, cleanup_panel, [&registry] {
        static_cast<void>(registry.invoke("mesh.apply_weight_cleanup"));
    });
    auto* copy_toggle = new QCheckBox(QStringLiteral("Weight transfer"), controls);
    copy_toggle->setObjectName(QStringLiteral("weights.copy"));
    weights_form->addRow(copy_toggle);
    auto* copy_panel = new QWidget(controls);
    auto* copy_form = new QFormLayout(copy_panel);
    copy_form->setContentsMargins(0, 0, 0, 0);
    weights_form->addRow(copy_panel);
    copy_panel->hide();
    auto* transfer = new QComboBox(copy_panel);
    transfer->setObjectName(QStringLiteral("weights.transfer.method"));
    transfer->addItems({QStringLiteral("Explicit Copy"), QStringLiteral("Projection")});
    copy_form->addRow(QStringLiteral("Method"), transfer);
    const auto projecting = [transfer] { return transfer->currentIndex() == 1; };
    auto* copy_source = new QComboBox(copy_panel);
    copy_source->setObjectName(QStringLiteral("weights.copy.source"));
    copy_source->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    copy_form->addRow(QStringLiteral("Source attachment"), copy_source);
    const auto copy_text = [copy_panel](const QString& label, bool read_only, int lines) {
        auto* field = new QPlainTextEdit(copy_panel);
        field->setObjectName(label);
        field->setReadOnly(read_only);
        field->setLineWrapMode(QPlainTextEdit::NoWrap);
        field->setFixedHeight(lines * field->fontMetrics().lineSpacing() + 12);
        return field;
    };
    auto* source_ids = copy_text(QStringLiteral("weights.copy.source_ids"), true, 2);
    auto* target_ids = copy_text(QStringLiteral("weights.copy.target_ids"), true, 2);
    copy_form->addRow(QStringLiteral("Source vertex IDs"), source_ids);
    copy_form->addRow(QStringLiteral("Selected target IDs"), target_ids);
    auto* mapping = copy_text(QStringLiteral("weights.copy.pairs"), false, 3);
    mapping->setPlaceholderText(QStringLiteral("One source ID = target ID per line"));
    copy_form->addRow(QStringLiteral("Vertex pairs"), mapping);
    auto* copy_status = copy_text(QStringLiteral("weights.copy.status"), true, 4);
    copy_status->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    copy_form->addRow(copy_status);
    auto* preview_copy = new QPushButton(QStringLiteral("Preview Copy"), copy_panel);
    preview_copy->setObjectName(QStringLiteral("weights.copy.preview"));
    auto* apply_copy = new QPushButton(QStringLiteral("Apply Copy"), copy_panel);
    apply_copy->setObjectName(QStringLiteral("weights.copy.apply"));
    apply_copy->setEnabled(false);
    copy_form->addRow(preview_copy, apply_copy);
    const auto source_id = [copy_source] {
        return parse_object_id(copy_source->currentData().toString().toStdString());
    };
    const auto invalidate_copy = [&viewport, apply_copy, copy_status] {
        viewport.cancel_weight_copy();
        apply_copy->setEnabled(false);
        copy_status->clear();
    };
    QObject::connect(mapping, &QPlainTextEdit::textChanged, copy_panel, [projecting, invalidate_copy] {
        if (!projecting()) invalidate_copy();
    });
    QObject::connect(transfer, &QComboBox::currentIndexChanged, copy_panel,
        [copy_form, source_ids, mapping, preview_copy, apply_copy, projecting, invalidate_copy] {
            const bool project = projecting();
            copy_form->setRowVisible(source_ids, !project);
            copy_form->setRowVisible(mapping, !project);
            preview_copy->setText(project ? QStringLiteral("Preview Projection") : QStringLiteral("Preview Copy"));
            apply_copy->setText(project ? QStringLiteral("Apply Projection") : QStringLiteral("Apply Copy"));
            invalidate_copy();
        });
    QObject::connect(copy_source, &QComboBox::currentIndexChanged, copy_panel,
        [&viewport, source_id, source_ids, invalidate_copy] {
            invalidate_copy();
            const auto id = source_id();
            source_ids->setPlainText(id ? viewport.weight_copy_vertex_ids(id) : QString{});
        });
    registry.add({"mesh.preview_weight_copy", "Preview Explicit Weight Copy", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, source_id, mapping, copy_status, apply_copy, invalidate_copy](input::Trigger) {
            invalidate_copy();
            std::vector<WeightCopyPair> pairs;
            for (const auto& line : mapping->toPlainText().split(u'\n')) {
                if (line.trimmed().isEmpty()) continue;
                const auto fields = line.split(u'=');
                const auto read = [](const QString& field) {
                    const auto id = parse_object_id(field.trimmed().toStdString());
                    return MeshVertexId{id.scope, id.sequence};
                };
                if (fields.size() != 2 || !read(fields[0]) || !read(fields[1])) {
                    copy_status->setPlainText(QStringLiteral("Enter one source ID = target ID per line."));
                    return;
                }
                pairs.push_back({read(fields[0]), read(fields[1])});
            }
            copy_status->setPlainText(viewport.stage_weight_copy(source_id(), pairs));
            apply_copy->setEnabled(viewport.weight_copy_ready());
        }, [&viewport, copy_panel, projecting] {
            return copy_panel->isVisible() && !projecting() && viewport.weight_tool_active();
        }, input::EditorMode::setup});
    registry.add({"mesh.preview_weight_projection", "Preview Weight Projection", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, source_id, copy_status, apply_copy, invalidate_copy](input::Trigger) {
            invalidate_copy();
            copy_status->setPlainText(viewport.stage_weight_projection(source_id()));
            apply_copy->setEnabled(viewport.weight_copy_ready());
        }, [&viewport, copy_panel, projecting] {
            return copy_panel->isVisible() && projecting() && viewport.weight_tool_active();
        }, input::EditorMode::setup});
    const auto apply_transfer = [&viewport, copy_status, apply_copy, projecting](input::Trigger) {
        const auto error = viewport.apply_weight_copy();
        const auto success = projecting() ? QStringLiteral("Weight projection applied.") : QStringLiteral("Weight copy applied.");
        copy_status->setPlainText(error.isEmpty() ? success : error);
        apply_copy->setEnabled(false);
    };
    registry.add({"mesh.apply_weight_copy", "Apply Explicit Weight Copy", "Mesh", {},
        input::InputContext::global, false, false, apply_transfer,
        [&viewport, copy_panel, projecting] {
            return copy_panel->isVisible() && !projecting() && viewport.weight_copy_ready();
        }, input::EditorMode::setup});
    registry.add({"mesh.apply_weight_projection", "Apply Weight Projection", "Mesh", {},
        input::InputContext::global, false, false, apply_transfer,
        [&viewport, copy_panel, projecting] {
            return copy_panel->isVisible() && projecting() && viewport.weight_copy_ready();
        }, input::EditorMode::setup});
    QObject::connect(preview_copy, &QPushButton::clicked, copy_panel, [&registry, projecting] {
        static_cast<void>(registry.invoke(projecting() ? "mesh.preview_weight_projection" : "mesh.preview_weight_copy"));
    });
    QObject::connect(apply_copy, &QPushButton::clicked, copy_panel, [&registry, projecting] {
        static_cast<void>(registry.invoke(projecting() ? "mesh.apply_weight_projection" : "mesh.apply_weight_copy"));
    });
    using CopyContext = std::tuple<std::uint64_t, Revision, ObjectId, ObjectId>;
    auto copy_context = std::make_shared<std::optional<CopyContext>>();
    const auto refresh_copy = [&viewport, copy_panel, source_id, copy_source, source_ids, target_ids,
                               mapping, copy_context, apply_copy, copy_status, projecting](const Viewport::WeightTarget* target) {
        if (!copy_panel->isVisible()) return;
        const bool ready = viewport.weight_copy_ready();
        if (!ready && apply_copy->isEnabled()) {
            apply_copy->setEnabled(false);
            copy_status->setPlainText(projecting() ? QStringLiteral("Weight projection context changed. Preview again.")
                                                   : QStringLiteral("Weight copy context changed. Preview again."));
        }
        if (!target) {
            apply_copy->setEnabled(false);
            return;
        }
        const CopyContext context{viewport.project_session(), viewport.document().revision(),
                                  target->attachment, target->character};
        if (*copy_context != context) {
            const auto previous_id = source_id();
            const QSignalBlocker blocker(copy_source);
            copy_source->clear();
            copy_source->addItem(QStringLiteral("Choose an attachment"));
            for (const auto& [id, label] : viewport.weight_copy_sources()) {
                copy_source->addItem(label, QString::fromStdString(id_string(id)));
                if (id == previous_id) copy_source->setCurrentIndex(copy_source->count() - 1);
            }
            const auto id = source_id();
            source_ids->setPlainText(id ? viewport.weight_copy_vertex_ids(id) : QString{});
            if (!*copy_context || std::get<0>(**copy_context) != std::get<0>(context) ||
                std::get<2>(**copy_context) != target->attachment ||
                std::get<3>(**copy_context) != target->character || id != previous_id)
                mapping->clear();
            *copy_context = context;
        }
        const auto text = viewport.weight_copy_vertex_ids();
        if (target_ids->toPlainText() != text) target_ids->setPlainText(text);
    };
    QObject::connect(copy_toggle, &QCheckBox::toggled, copy_panel,
        [&viewport, copy_panel, refresh_copy, invalidate_copy](bool enabled) {
            copy_panel->setVisible(enabled);
            invalidate_copy();
            const auto target = viewport.weight_target();
            refresh_copy(target ? &*target : nullptr);
        });
    auto* weld_toggle = new QCheckBox(QStringLiteral("Boundary welding"), controls);
    weld_toggle->setObjectName(QStringLiteral("weights.weld"));
    weights_form->addRow(weld_toggle);
    auto* weld_panel = new QWidget(controls);
    auto* weld_form = new QFormLayout(weld_panel);
    weld_form->setContentsMargins(0, 0, 0, 0);
    weights_form->addRow(weld_panel);
    weld_panel->hide();
    const auto weld_text = [weld_panel](const QString& id, bool read_only, int lines) {
        auto* field = new QPlainTextEdit(weld_panel);
        field->setObjectName(id);
        field->setReadOnly(read_only);
        field->setFixedHeight(lines * field->fontMetrics().lineSpacing() + 12);
        return field;
    };
    auto* weld_ids = weld_text(QStringLiteral("weights.weld.ids"), true, 2);
    weld_ids->setLineWrapMode(QPlainTextEdit::NoWrap);
    weld_form->addRow(QStringLiteral("Boundary IDs"), weld_ids);
    auto* weld_pairs = weld_text(QStringLiteral("weights.weld.pairs"), false, 3);
    weld_pairs->setPlaceholderText(QStringLiteral("One survivor ID = retired ID per line, in chain order"));
    weld_pairs->setLineWrapMode(QPlainTextEdit::NoWrap);
    weld_form->addRow(QStringLiteral("Ordered pairs"), weld_pairs);
    auto* weld_status = weld_text(QStringLiteral("weights.weld.status"), true, 5);
    weld_form->addRow(weld_status);
    auto* weld_buttons = new QWidget(weld_panel);
    auto* weld_buttons_layout = new QHBoxLayout(weld_buttons);
    weld_buttons_layout->setContentsMargins(0, 0, 0, 0);
    const auto weld_button = [&](const QString& id, const QString& label) {
        auto* button = new QPushButton(label, weld_buttons);
        button->setObjectName(id);
        weld_buttons_layout->addWidget(button);
        return button;
    };
    auto* preview_weld = weld_button(QStringLiteral("weights.weld.preview"), QStringLiteral("Preview Weld"));
    auto* apply_weld = weld_button(QStringLiteral("weights.weld.apply"), QStringLiteral("Apply Weld"));
    auto* cancel_weld = weld_button(QStringLiteral("weights.weld.cancel"), QStringLiteral("Cancel"));
    weld_form->addRow(weld_buttons);
    const auto invalidate_weld = [&viewport, weld_status, apply_weld, cancel_weld] {
        viewport.cancel_boundary_weld();
        weld_status->clear();
        apply_weld->setEnabled(false);
        cancel_weld->setEnabled(false);
    };
    invalidate_weld();
    registry.add({"mesh.preview_boundary_weld", "Preview Boundary Weld", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, weld_pairs, weld_status, apply_weld, cancel_weld, invalidate_weld](input::Trigger) {
            invalidate_weld();
            std::vector<MeshWeldPair> pairs;
            for (const auto& line : weld_pairs->toPlainText().split(u'\n')) {
                if (line.trimmed().isEmpty()) continue;
                const auto fields = line.split(u'=');
                MeshWeldPair pair;
                if (fields.size() == 2) {
                    const auto survivor = parse_object_id(fields[0].trimmed().toStdString());
                    const auto retired = parse_object_id(fields[1].trimmed().toStdString());
                    pair = {{survivor.scope, survivor.sequence}, {retired.scope, retired.sequence}};
                }
                if (!pair.survivor || !pair.retired) {
                    weld_status->setPlainText(QStringLiteral("Enter one survivor ID = retired ID per line, in chain order."));
                    return;
                }
                pairs.push_back(pair);
            }
            weld_status->setPlainText(viewport.stage_boundary_weld(std::move(pairs)));
            apply_weld->setEnabled(viewport.boundary_weld_ready());
            cancel_weld->setEnabled(viewport.boundary_weld_ready());
        }, [&viewport, weld_panel] { return weld_panel->isVisible() && viewport.weight_tool_active(); },
        input::EditorMode::setup});
    const auto weld_ready = [&viewport, weld_panel] { return weld_panel->isVisible() && viewport.boundary_weld_ready(); };
    registry.add({"mesh.apply_boundary_weld", "Apply Boundary Weld", "Mesh", {},
        input::InputContext::global, false, false,
        [&viewport, weld_status, apply_weld, cancel_weld](input::Trigger) {
            const auto error = viewport.apply_boundary_weld();
            weld_status->setPlainText(error.isEmpty() ? QStringLiteral("Boundary weld applied.") : error);
            apply_weld->setEnabled(false);
            cancel_weld->setEnabled(false);
        }, weld_ready, input::EditorMode::setup});
    registry.add({"mesh.cancel_boundary_weld", "Cancel Boundary Weld", "Mesh", {},
        input::InputContext::global, false, false, [invalidate_weld](input::Trigger) { invalidate_weld(); },
        weld_ready, input::EditorMode::setup});
    for (const auto& [button, action_id] : std::array{
             std::pair{preview_weld, "mesh.preview_boundary_weld"}, std::pair{apply_weld, "mesh.apply_boundary_weld"},
             std::pair{cancel_weld, "mesh.cancel_boundary_weld"}})
        QObject::connect(button, &QPushButton::clicked, weld_panel, [&registry, action_id] {
            static_cast<void>(registry.invoke(action_id));
        });
    QObject::connect(weld_pairs, &QPlainTextEdit::textChanged, weld_panel, invalidate_weld);
    QObject::connect(qApp, &QApplication::focusChanged, weights_dock,
        [weights_dock, &viewport](QWidget* old, QWidget* now) {
            if (old && weights_dock->isAncestorOf(old) && (!now || !weights_dock->isAncestorOf(now)))
                viewport.cancel_boundary_weld();
        });
    using WeldContext = std::tuple<std::uint64_t, ObjectId, ObjectId, Revision>;
    auto weld_context = std::make_shared<std::optional<WeldContext>>();
    auto weld_revision = std::make_shared<Revision>();
    const auto refresh_weld = [&viewport, weld_panel, weld_ids, weld_pairs, weld_status, apply_weld, cancel_weld,
                               weld_context, weld_revision](const Viewport::WeightTarget* target) {
        if (!weld_panel->isVisible()) return;
        if (apply_weld->isEnabled() && !viewport.boundary_weld_ready()) {
            apply_weld->setEnabled(false);
            cancel_weld->setEnabled(false);
            weld_status->setPlainText(QStringLiteral("Boundary weld context changed. Preview again."));
        }
        const WeldContext context{viewport.project_session(), target ? target->attachment : ObjectId{},
                                 target ? target->character : ObjectId{}, target ? target->geometry.topology_revision : 0};
        const auto revision = viewport.document().revision();
        if (*weld_context != context || *weld_revision != revision)
            weld_ids->setPlainText(target ? viewport.boundary_weld_vertex_ids() : QString{});
        if (*weld_context != context) {
            const QSignalBlocker blocked(weld_pairs);
            weld_pairs->clear();
        }
        *weld_context = context;
        *weld_revision = revision;
    };
    QObject::connect(weld_toggle, &QCheckBox::toggled, weld_panel,
        [&viewport, weld_panel, refresh_weld, invalidate_weld](bool shown) {
            weld_panel->setVisible(shown);
            invalidate_weld();
            const auto target = viewport.weight_target();
            refresh_weld(target && viewport.weight_tool_active() ? &*target : nullptr);
        });
    auto ids = std::make_shared<std::vector<ObjectId>>();
    const auto apply_brush = [&viewport, ids, influence_list, brush_mode, radius, strength, falloff](bool lock) {
        const auto index = influence_list->currentIndex();
        if (index < 0 || static_cast<std::size_t>(index) >= ids->size()) return;
        const auto bone = (*ids)[static_cast<std::size_t>(index)];
        auto brush = viewport.weight_brush();
        brush.radius = radius->value();
        brush.strength = strength->value();
        brush.falloff = falloff->value();
        brush.mode = static_cast<WeightPaintMode>(brush_mode->currentIndex());
        std::erase(brush.locked, bone);
        if (lock) brush.locked.push_back(bone);
        viewport.configure_weight_brush(std::move(brush), bone);
    };
    QObject::connect(lock_influence, &QCheckBox::toggled, controls, apply_brush);
    QObject::connect(influence_list, &QComboBox::currentIndexChanged, controls,
        [&viewport, ids, lock_influence, apply_brush](int index) {
            if (index < 0 || static_cast<std::size_t>(index) >= ids->size()) return;
            const auto id = (*ids)[static_cast<std::size_t>(index)];
            const auto& locks = viewport.weight_brush().locked;
            const bool locked = std::ranges::find(locks, id) != locks.end();
            const QSignalBlocker signal(lock_influence);
            lock_influence->setChecked(locked);
            apply_brush(locked);
        });
    for (auto* field : {radius, strength, falloff})
        QObject::connect(field, &QDoubleSpinBox::valueChanged, controls,
                        [apply_brush, lock_influence] { apply_brush(lock_influence->isChecked()); });
    QObject::connect(brush_mode, &QComboBox::currentIndexChanged, controls,
                     [apply_brush, lock_influence] { apply_brush(lock_influence->isChecked()); });
    QObject::connect(picking, &QCheckBox::toggled, controls, [&viewport](bool enabled) {
        viewport.select_weight_vertices(enabled);
    });
    const auto refresh_weights = [&viewport, &registry, controls, ids, influence_list, brush_mode, lock_influence,
                                  picking, inspected, assign, automatic, inherit, limit, apply_cleanup, status, refresh_copy,
                                  refresh_weld] {
        const auto target = viewport.weight_target();
        const bool active = target && viewport.weight_tool_active() && registry.mode() == input::EditorMode::setup;
        refresh_copy(active ? &*target : nullptr);
        refresh_weld(active ? &*target : nullptr);
        controls->setEnabled(active);
        if (apply_cleanup->isEnabled() && !viewport.weight_cleanup_ready()) {
            apply_cleanup->setEnabled(false);
            status->setText(QStringLiteral("Weight cleanup context changed. Preview again."));
        }
        if (!active) return;
        limit->setMaximum(static_cast<int>(std::min<std::size_t>(target->geometry.bones.size(),
                                                                std::numeric_limits<int>::max())));
        std::vector<ObjectId> bones;
        for (const auto& bind : target->geometry.bones) bones.push_back(bind.id);
        const QSignalBlocker influence_blocker(influence_list), mode_blocker(brush_mode),
            lock_blocker(lock_influence), picking_blocker(picking);
        if (*ids != bones) {
            influence_list->clear();
            *ids = std::move(bones);
            for (const auto id : *ids) influence_list->addItem(viewport.weight_influence_name(id));
        }
        const auto current = std::ranges::find(*ids, viewport.weight_bone());
        const auto index = current == ids->end() ? (ids->empty() ? -1 : 0) : static_cast<int>(current - ids->begin());
        influence_list->setCurrentIndex(index);
        if (current == ids->end() && index >= 0)
            viewport.configure_weight_brush(viewport.weight_brush(), ids->front());
        const auto& brush = viewport.weight_brush();
        brush_mode->setCurrentIndex(static_cast<int>(brush.mode));
        lock_influence->setChecked(std::ranges::find(brush.locked, viewport.weight_bone()) != brush.locked.end());
        picking->setChecked(viewport.weight_vertex_selection());
        inspected->setText(viewport.inspect_weight_selection());
        assign->setEnabled(index >= 0);
        automatic->setEnabled(index >= 0);
        inherit->setVisible(bool(target->character));
    };
    auto* refresh_timer = new QTimer(weights_dock);
    refresh_timer->setInterval(150);
    QObject::connect(refresh_timer, &QTimer::timeout, controls, refresh_weights);
    QObject::connect(weights_dock, &QDockWidget::visibilityChanged, controls,
        [refresh_timer, refresh_weights, invalidate_cleanup, invalidate_copy, invalidate_weld](bool shown) {
        if (shown) {
            refresh_weights();
            refresh_timer->start();
        } else {
            refresh_timer->stop();
            invalidate_cleanup();
            invalidate_copy();
            invalidate_weld();
        }
    });
    registry.menu(*menu, {"mesh.show_weights", "Weights", "Views", "Weights View",
        input::InputContext::global, false, false, [&viewport, &registry, weights_dock](input::Trigger) {
            if (viewport.weight_tool_active() || registry.invoke("tool.weights")) weights_dock->show();
        }, [&viewport, &registry] {
            return viewport.weight_tool_active() || registry.available("tool.weights");
        }, input::EditorMode::setup});
    static constexpr const char* mesh_root[] = {"mesh.edit", "mesh.edit_character_weights"};
    static constexpr const char* geometry[] = {
        "mesh.from_region", nullptr,
        "mesh.inspect_geometry", nullptr,
        "mesh.show_weights", "mesh.show_tools"};
    static constexpr const char* deformation[] = {
        "mesh.edit_deformation", "mesh.edit_stack", nullptr,
        "mesh.inspect_stages", nullptr,
        "mesh.stack_viewport_controls", "mesh.stack_preview", nullptr,
        "mesh.show_stack", "mesh.bind_stack_strength", nullptr,
        "mesh.create_drive", "mesh.create_rig_control", "rig.edit_control", nullptr,
        "rig.reset_control", "rig.animate_control"};
    static constexpr const char* warp[] = {
        "mesh.create_warp", "mesh.warp_targets", "mesh.create_warp_point", "mesh.edit_warp_lattice", nullptr,
        "mesh.inspect_warp_lattice"};
    static constexpr const char* ffd[] = {
        "ffd.translate", "ffd.rotate", "ffd.scale", "ffd.scale_x", "ffd.scale_y", nullptr,
        "ffd.copy_pose", "ffd.paste_pose", "ffd.clear_offsets", "ffd.reset_to_setup", nullptr,
        "ffd.soft.toggle", "ffd.soft.radius", "ffd.soft.exponent", "ffd.foldover_overlay"};
    const std::array sections{
        ui::MenuSection{"Geometry", "dynamo.mesh-menu.geometry", geometry},
        ui::MenuSection{"Deformation and Controls", "dynamo.mesh-menu.deformation", deformation},
        ui::MenuSection{"Warp", "dynamo.mesh-menu.warp", warp},
        ui::MenuSection{"FFD", "dynamo.mesh-menu.ffd", ffd}};
    ui::organize_menu(*menu, std::span{mesh_root}, std::span{sections});

}

} // namespace foundation
