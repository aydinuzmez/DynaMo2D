#include <foundation/deformation.hpp>

#include <algorithm>
#include <bit>
#include <cfenv>
#include <cmath>
#include <limits>
#include <set>

#if defined(__clang__) && !defined(_MSC_VER)
#pragma STDC FENV_ACCESS ON
#endif

namespace foundation {
namespace {

static_assert(std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits == 53);
constexpr double conditioning_limit = 64 * std::numeric_limits<double>::epsilon();

class ProjectionEnvironment {
    std::fenv_t previous_{};
    bool saved_ = std::fegetenv(&previous_) == 0;

public:
    const bool ready = saved_ && std::fesetenv(FE_DFL_ENV) == 0;
    ~ProjectionEnvironment() { if (saved_) std::fesetenv(&previous_); }
};

std::unexpected<ProjectError> invalid(ProjectErrorCode code, const char* detail) {
    return std::unexpected(ProjectError{code, detail});
}

bool finite(Vector2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }
int sign(double value) { return (value > 0) - (value < 0); }

// Contraction and reassociation are disabled for this translation unit.
double dot(double a, double b, double x, double y) {
    const double first = a * x;
    const double second = b * y;
    return first + second;
}

Vector2 map_point(const Transform2D& t, Vector2 p) {
    const auto& m = t.linear;
    return {dot(m.m00, m.m01, p.x, p.y) + t.translation.x,
            dot(m.m10, m.m11, p.x, p.y) + t.translation.y};
}

Transform2D compose(const Transform2D& a, const Transform2D& b) {
    const auto& x = a.linear;
    const auto& y = b.linear;
    return {{dot(x.m00, x.m01, y.m00, y.m10), dot(x.m00, x.m01, y.m01, y.m11),
             dot(x.m10, x.m11, y.m00, y.m10), dot(x.m10, x.m11, y.m01, y.m11)},
            map_point(a, b.translation)};
}

int conditioned_sign(const Transform2D& t) {
    const auto [a, b, c, d] = t.linear;
    if (!finite({a, b}) || !finite({c, d}) || !finite(t.translation)) return 0;
    const double scale = std::max({std::abs(a), std::abs(b), std::abs(c), std::abs(d)});
    if (scale == 0) return 0;
    const double determinant = (a / scale) * (d / scale) - (b / scale) * (c / scale);
    return std::abs(determinant) > conditioning_limit ? sign(determinant) : 0;
}

ProjectResult<Transform2D> projection_transform(Transform2D mesh_to_bind, WeightProjectionPlacement placement) {
    const auto local = placement.artwork_offset
        ? compose(placement.attachment, *placement.artwork_offset) : placement.attachment;
    const auto map = compose(mesh_to_bind, local);
    if (!conditioned_sign(map))
        return invalid(ProjectErrorCode::invalid_transform, "Projection composed transform is singular, ill-conditioned or nonfinite");
    return map;
}

// Signed integer times a power of 2^32. The exponent keeps small geometry from
// requiring padding down to the least subnormal. Products use portable 32-bit limbs.
class Dyadic {
public:
    explicit Dyadic(double value = 0) {
        const auto bits = std::bit_cast<std::uint64_t>(value);
        const int exponent = static_cast<int>((bits >> 52) & 0x7ff);
        const auto mantissa = (bits & ((std::uint64_t{1} << 52) - 1)) |
            (exponent == 0 ? 0 : std::uint64_t{1} << 52);
        if (!mantissa) return;
        direction_ = (bits >> 63) ? -1 : 1;
        const int binary_exponent = std::max(exponent, 1) - 1075;
        const int shift = (binary_exponent % 32 + 32) % 32;
        exponent_ = (binary_exponent - shift) / 32;
        const std::uint64_t low = (mantissa & 0xffffffff) << shift;
        const std::uint64_t high = ((mantissa >> 32) << shift) + (low >> 32);
        words_ = {static_cast<Word>(low), static_cast<Word>(high), static_cast<Word>(high >> 32)};
        trim();
    }

    [[nodiscard]] int sign() const { return direction_; }

    friend Dyadic operator+(const Dyadic& a, const Dyadic& b) { return combine(a, b, b.sign()); }
    friend Dyadic operator-(const Dyadic& a, const Dyadic& b) { return combine(a, b, -b.sign()); }

    friend Dyadic operator*(const Dyadic& a, const Dyadic& b) {
        Dyadic result;
        if (!a.sign() || !b.sign()) return result;
        result.exponent_ = a.exponent_ + b.exponent_;
        result.direction_ = a.sign() * b.sign();
        result.words_.resize(a.words_.size() + b.words_.size());
        for (std::size_t i = 0; i < a.words_.size(); ++i) {
            std::uint64_t carry = 0;
            for (std::size_t j = 0; j < b.words_.size(); ++j) {
                const auto sum = std::uint64_t{a.words_[i]} * b.words_[j] + result.words_[i + j] + carry;
                result.words_[i + j] = static_cast<Word>(sum);
                carry = sum >> 32;
            }
            result.words_[i + b.words_.size()] = static_cast<Word>(carry);
        }
        result.trim();
        return result;
    }

    [[nodiscard]] Dyadic magnitude() const {
        auto value = *this;
        value.direction_ = std::abs(direction_);
        return value;
    }

    // The final weight is in [0, 1]. Divide in units of its binary64 spacing,
    // then round once from the exact remainder, including on the subnormal grid.
    [[nodiscard]] double rounded_unit_quotient(const Dyadic& denominator) const {
        if (!sign()) return 0;
        int top = highest_bit() - denominator.highest_bit();
        if (top >= -1022 && (*this - denominator * Dyadic{std::ldexp(1.0, top)}).sign() < 0)
            --top;
        const int unit = std::max(-1074, top - 52);
        const auto quantum = denominator * Dyadic{std::ldexp(1.0, unit)};
        auto remainder = *this;
        std::uint64_t significand = 0;
        for (int bit = top - unit; bit >= 0 && remainder.sign(); --bit) {
            auto difference = remainder - quantum * Dyadic{std::ldexp(1.0, bit)};
            if (difference.sign() < 0) continue;
            significand |= std::uint64_t{1} << bit;
            remainder = std::move(difference);
        }
        const int midpoint = (remainder + remainder - quantum).sign();
        if (midpoint > 0 || (midpoint == 0 && (significand & 1))) ++significand;
        return std::ldexp(static_cast<double>(significand), unit);
    }

private:
    using Word = std::uint32_t;
    int direction_ = 0;
    int exponent_ = 0;
    std::vector<Word> words_;

    [[nodiscard]] int end() const { return exponent_ + static_cast<int>(words_.size()); }
    [[nodiscard]] int highest_bit() const {
        return 32 * (end() - 1) + static_cast<int>(std::bit_width(words_.back())) - 1;
    }
    [[nodiscard]] Word word(int index) const {
        return index < exponent_ || index >= end() ? 0 : words_[static_cast<std::size_t>(index - exponent_)];
    }

    void trim() {
        while (!words_.empty() && words_.back() == 0) words_.pop_back();
        const auto first = std::ranges::find_if(words_, [](Word word) { return word != 0; });
        exponent_ += static_cast<int>(first - words_.begin());
        words_.erase(words_.begin(), first);
        if (words_.empty()) direction_ = 0;
    }

    static Dyadic combine(const Dyadic& a, const Dyadic& b, int b_sign) {
        if (!b_sign) return a;
        if (!a.sign()) {
            auto result = b;
            result.direction_ = b_sign;
            return result;
        }
        const int begin = std::min(a.exponent_, b.exponent_);
        const int end = std::max(a.end(), b.end());
        Dyadic result;
        result.exponent_ = begin;
        result.direction_ = a.sign();
        result.words_.reserve(static_cast<std::size_t>(end - begin + 1));
        if (a.sign() == b_sign) {
            std::uint64_t carry = 0;
            for (int i = begin; i < end; ++i) {
                const auto sum = std::uint64_t{a.word(i)} + b.word(i) + carry;
                result.words_.push_back(static_cast<Word>(sum));
                carry = sum >> 32;
            }
            if (carry) result.words_.push_back(static_cast<Word>(carry));
        } else {
            auto* larger = &a;
            auto* smaller = &b;
            for (int i = end - 1; i >= begin; --i) {
                if (a.word(i) == b.word(i)) continue;
                if (a.word(i) < b.word(i)) {
                    std::swap(larger, smaller);
                    result.direction_ = b_sign;
                }
                break;
            }
            std::uint64_t borrow = 0;
            for (int i = begin; i < end; ++i) {
                const std::uint64_t upper = larger->word(i);
                const auto lower = std::uint64_t{smaller->word(i)} + borrow;
                result.words_.push_back(static_cast<Word>(upper - lower));
                borrow = upper < lower ? 1 : 0;
            }
        }
        result.trim();
        return result;
    }
};

Dyadic exact_area(Vector2 a, Vector2 b, Vector2 c) {
    return (Dyadic{b.x} - Dyadic{a.x}) * (Dyadic{c.y} - Dyadic{a.y}) -
           (Dyadic{b.y} - Dyadic{a.y}) * (Dyadic{c.x} - Dyadic{a.x});
}

int orientation(Vector2 a, Vector2 b, Vector2 c) {
    if (a == c || b == c || a == b) return 0;
    const double x = b.x - a.x, y = b.y - a.y, u = c.x - a.x, v = c.y - a.y;
    const double left = x * v, right = y * u;
    const double area = left - right;
    const auto regular = [](double value) { return value == 0 || std::isnormal(value); };
    const auto safe_product = [](double product, double first, double second) {
        return std::isnormal(product) || first == 0 || second == 0;
    };
    const double error = 8 * std::numeric_limits<double>::epsilon() * (std::abs(left) + std::abs(right));
    if (regular(x) && regular(y) && regular(u) && regular(v) &&
        safe_product(left, x, v) && safe_product(right, y, u) &&
        std::isnormal(error) && std::isnormal(area) && std::abs(area) > error)
        return sign(area);
    return exact_area(a, b, c).sign();
}

using Triangle = std::array<Vector2, 3>;
using Segment = std::array<Vector2, 2>;
using Edge = std::pair<std::size_t, std::size_t>;
using Row = std::map<ObjectId, double>;

BoundingBox2D bounds(std::span<const Vector2> points) {
    BoundingBox2D box;
    for (const auto point : points) box.expand(point);
    return box;
}

bool intersects(const BoundingBox2D& a, const BoundingBox2D& b) {
    return a.minimum.x <= b.maximum.x && b.minimum.x <= a.maximum.x &&
           a.minimum.y <= b.maximum.y && b.minimum.y <= a.maximum.y;
}

bool on_segment(Vector2 p, Vector2 a, Vector2 b) {
    return p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x) &&
           p.y >= std::min(a.y, b.y) && p.y <= std::max(a.y, b.y) && orientation(a, b, p) == 0;
}

// Mapped triangles are stored counterclockwise. A separating edge with equality
// permits contact but excludes positive area intersection.
bool interior_overlap(const Triangle& a, const Triangle& b) {
    const auto separates = [](const Triangle& first, const Triangle& other) {
        for (std::size_t i = 0; i < 3; ++i)
            if (std::ranges::none_of(other, [&](Vector2 p) {
                return orientation(first[i], first[(i + 1) % 3], p) > 0;
            })) return true;
        return false;
    };
    return !separates(a, b) && !separates(b, a);
}

struct Face {
    MeshFaceId id;
    std::array<std::size_t, 3> indices;
    Triangle mapped, rest;
    BoundingBox2D box, rest_box;
};

struct MappedMesh {
    std::map<MeshVertexId, std::size_t> indices;
    std::vector<Vector2> points;
    std::vector<Face> faces;
};

ProjectResult<MappedMesh> map_mesh(const WeightCopyEndpoint& endpoint, const Transform2D& transform, int winding) {
    const auto& geometry = endpoint.geometry;
    MappedMesh mesh;
    std::vector<bool> used_by_face(geometry.vertices.size());
    for (const auto& vertex : geometry.vertices) {
        const auto point = map_point(transform, vertex.position);
        if (!finite(point)) return invalid(ProjectErrorCode::invalid_transform, "Projection mapped coordinate is not finite");
        mesh.indices.emplace(vertex.id, mesh.points.size());
        mesh.points.push_back(point);
    }
    for (const auto& triangle : geometry.triangles) {
        Face face{triangle.id, {}, {}, {}, {}, {}};
        for (std::size_t i = 0; i < 3; ++i) {
            face.indices[i] = mesh.indices.at(triangle.vertices[i]);
            used_by_face[face.indices[i]] = true;
            face.mapped[i] = mesh.points[face.indices[i]];
            face.rest[i] = geometry.vertices[face.indices[i]].position;
        }
        const auto& [a, b, c] = face.mapped;
        const auto ab = b - a, ac = c - a, bc = c - b;
        if (a == b || a == c || b == c || !finite(ab) || !finite(ac) || !finite(bc))
            return invalid(ProjectErrorCode::malformed, "Projection mapped geometry has a collapsed or nonfinite edge");
        const double scale = std::max({std::abs(ab.x), std::abs(ab.y), std::abs(ac.x),
                                      std::abs(ac.y), std::abs(bc.x), std::abs(bc.y)});
        const double area = (ab.x / scale) * (ac.y / scale) - (ab.y / scale) * (ac.x / scale);
        const int mapped_winding = orientation(a, b, c);
        if (std::abs(area) <= conditioning_limit || !mapped_winding ||
            mapped_winding != winding * orientation(face.rest[0], face.rest[1], face.rest[2]))
            return invalid(ProjectErrorCode::malformed, "Projection mapped geometry has a collapsed or reversed face");
        if (mapped_winding < 0) {
            std::swap(face.indices[1], face.indices[2]);
            std::swap(face.mapped[1], face.mapped[2]);
            std::swap(face.rest[1], face.rest[2]);
        }
        face.box = bounds(face.mapped);
        face.rest_box = bounds(face.rest);
        mesh.faces.push_back(face);
    }

    // Sweep both coordinate systems so lost contacts also enter the check.
    const auto validate = [](const Face& a, const Face& b) {
        const auto mapped_touch = intersects(a.box, b.box);
        const auto rest_touch = intersects(a.rest_box, b.rest_box);
        if (mapped_touch && interior_overlap(a.mapped, b.mapped)) return false;
        const auto incidence_matches = [&](const Face& points, const Face& edges) {
            for (std::size_t edge = 0; edge < 3; ++edge)
                for (std::size_t point = 0; point < 3; ++point) {
                    const auto next = (edge + 1) % 3;
                    if (points.indices[point] == edges.indices[edge] ||
                        points.indices[point] == edges.indices[next]) continue;
                    const bool before = rest_touch && on_segment(points.rest[point], edges.rest[edge], edges.rest[next]);
                    const bool after = mapped_touch && on_segment(points.mapped[point], edges.mapped[edge], edges.mapped[next]);
                    if (before != after) return false;
                }
            return true;
        };
        return incidence_matches(a, b) && incidence_matches(b, a);
    };
    const auto sweep = [&](auto extent, auto check) {
        std::ranges::sort(mesh.faces, {}, [&](const Face& face) { return extent(face).minimum.x; });
        for (auto first = mesh.faces.begin(); first != mesh.faces.end(); ++first)
            for (auto next = first + 1; next != mesh.faces.end() &&
                    extent(*next).minimum.x <= extent(*first).maximum.x; ++next)
                if (intersects(extent(*first), extent(*next)) && !check(*first, *next)) return false;
        return true;
    };
    if (!sweep([](const Face& f) { return f.box; }, validate) ||
        !sweep([](const Face& f) { return f.rest_box; }, [&](const Face& a, const Face& b) {
            return intersects(a.box, b.box) || validate(a, b);
        }))
        return invalid(ProjectErrorCode::malformed, "Projection mapped geometry changes overlap or incidence");

    // Face pairs cover vertices referenced by triangles. Loose vertices can
    // also touch an edge, even when they are outside the current selection.
    for (std::size_t vertex = 0; vertex < mesh.points.size(); ++vertex) {
        if (used_by_face[vertex]) continue;
        const auto rest = geometry.vertices[vertex].position;
        const auto mapped = mesh.points[vertex];
        for (const auto& face : mesh.faces) {
            const bool rest_candidate = intersects(face.rest_box, {rest, rest});
            const bool mapped_candidate = intersects(face.box, {mapped, mapped});
            if (!rest_candidate && !mapped_candidate) continue;
            for (std::size_t edge = 0; edge < 3; ++edge) {
                const auto next = (edge + 1) % 3;
                const bool before = rest_candidate && on_segment(rest, face.rest[edge], face.rest[next]);
                const bool after = mapped_candidate && on_segment(mapped, face.mapped[edge], face.mapped[next]);
                if (before != after)
                    return invalid(ProjectErrorCode::malformed, "Projection mapped geometry changes overlap or incidence");
            }
        }
    }
    std::ranges::sort(mesh.faces, {}, &Face::id);
    return mesh;
}

struct Fraction {
    Dyadic numerator;
    Dyadic denominator{1};

    friend bool operator<(const Fraction& a, const Fraction& b) {
        return (a.numerator * b.denominator - b.numerator * a.denominator).sign() < 0;
    }
};

struct Interval {
    Fraction first{Dyadic{0}}, last{Dyadic{1}};
};

// Clip the segment parameter to three half planes using exact dyadic ratios.
std::optional<Interval> clip(const Segment& line, const Triangle& triangle, bool interior = false) {
    Interval result;
    for (std::size_t edge = 0; edge < 3; ++edge) {
        const auto a = triangle[edge], b = triangle[(edge + 1) % 3];
        const int first = orientation(a, b, line[0]), last = orientation(a, b, line[1]);
        if ((first < 0 && last < 0) || (interior && first <= 0 && last <= 0)) return {};
        if (first >= 0 && last >= 0) continue;
        auto at_start = exact_area(a, b, line[0]).magnitude();
        auto sum = at_start + exact_area(a, b, line[1]).magnitude();
        Fraction crossing{std::move(at_start), std::move(sum)};
        if (first < 0) result.first = std::max(result.first, crossing);
        else result.last = std::min(result.last, crossing);
    }
    if (!(result.first < result.last)) return {};
    return result;
}

bool covered_edge(const Segment& edge, const MappedMesh& source, const Interval& wanted = {}, bool across = false) {
    const auto box = bounds(edge);
    std::vector<Interval> intervals;
    for (const auto& face : source.faces) {
        if (!intersects(box, face.box)) continue;
        if (across && std::ranges::none_of(face.mapped, [&](Vector2 point) {
            return orientation(edge[0], edge[1], point) < 0;
        })) continue;
        if (auto interval = clip(edge, face.mapped)) intervals.push_back(std::move(*interval));
    }
    std::ranges::sort(intervals, [](const Interval& a, const Interval& b) { return a.first < b.first; });
    auto until = wanted.first;
    for (const auto& interval : intervals) {
        if (until < interval.first) break;
        until = std::max(until, interval.last);
        if (!(until < wanted.last)) return true;
    }
    return false;
}

bool covered_face(const Face& target, const MappedMesh& source, const std::map<Edge, unsigned>& incidence) {
    bool has_interior = false;
    for (const auto& face : source.faces) {
        if (!intersects(target.box, face.box)) continue;
        if (!has_interior) has_interior = interior_overlap(target.mapped, face.mapped);
        for (std::size_t i = 0; i < 3; ++i) {
            const auto next = (i + 1) % 3;
            if (incidence.at(std::minmax(face.indices[i], face.indices[next])) == 2) continue;
            const Segment boundary{face.mapped[i], face.mapped[next]};
            const auto inside = clip(boundary, target.mapped, true);
            if (inside && !covered_edge(boundary, source, *inside, true)) return false;
        }
    }
    // A partially covered interior has exposed source boundary inside it.
    // An entirely uncovered interior has no positive triangle overlap.
    return has_interior;
}

struct SampledRow {
    std::map<ObjectId, Dyadic> masses;
    Dyadic total;
};

bool equivalent(const SampledRow& a, const SampledRow& b) {
    if (a.masses.empty() != b.masses.empty()) return false;
    const auto tolerance = Dyadic{1e-12} * a.total * b.total;
    const auto agrees = [&](const SampledRow& first, const SampledRow& other) {
        for (const auto& [bone, mass] : first.masses) {
            const auto entry = other.masses.find(bone);
            const auto other_mass = entry == other.masses.end() ? Dyadic{} : entry->second;
            const auto difference = (mass * other.total - other_mass * first.total).magnitude();
            if ((difference - tolerance).sign() > 0) return false;
        }
        return true;
    };
    return agrees(a, b) && agrees(b, a);
}

ProjectResult<SampledRow> sample(Vector2 point, const MappedMesh& mesh,
                                std::span<const MeshVertex> vertices, std::span<const Dyadic> row_totals) {
    std::vector<SampledRow> hits;
    for (const auto& face : mesh.faces) {
        if (!intersects(face.box, {point, point})) continue;
        const auto& triangle = face.mapped;
        std::array<int, 3> signs{};
        for (std::size_t i = 0; i < 3; ++i)
            signs[i] = orientation(triangle[(i + 1) % 3], triangle[(i + 2) % 3], point);
        if (std::ranges::any_of(signs, [](int value) { return value < 0; })) continue;
        bool rigid = false, weighted = false;
        for (std::size_t i = 0; i < 3; ++i) {
            if (!signs[i]) continue;
            const bool empty = !row_totals[face.indices[i]].sign();
            rigid |= empty;
            weighted |= !empty;
        }
        if (rigid && weighted)
            return invalid(ProjectErrorCode::malformed, "Projection mixes rigid and weighted corners");
        SampledRow row;
        const auto area = exact_area(triangle[0], triangle[1], triangle[2]);
        for (std::size_t i = 0; i < 3; ++i) {
            if (!signs[i]) continue;
            const auto numerator = exact_area(triangle[(i + 1) % 3], triangle[(i + 2) % 3], point);
            if (numerator.sign() <= 0 || (area - numerator).sign() < 0)
                return invalid(ProjectErrorCode::malformed, "Projection barycentrics are out of range");
            // Clear the face area and source row denominators. Keeping each
            // contribution exact preserves positive support until lock redistribution.
            auto factor = numerator;
            for (std::size_t j = 0; j < 3; ++j)
                if (j != i && signs[j]) factor = factor * row_totals[face.indices[j]];
            for (const auto& influence : vertices[face.indices[i]].influences) {
                if (influence.weight == 0) continue;
                auto& mass = row.masses[influence.bone];
                mass = mass + factor * Dyadic{influence.weight};
            }
        }
        for (const auto& entry : row.masses) row.total = row.total + entry.second;
        if (weighted && row.total.sign() <= 0)
            return invalid(ProjectErrorCode::malformed, "Projection interpolated row cannot be normalized");
        if (std::ranges::any_of(hits, [&](const SampledRow& other) { return !equivalent(row, other); }))
            return invalid(ProjectErrorCode::malformed, "Projection has unequal ambiguous source hits");
        hits.push_back(std::move(row));
    }
    if (hits.empty()) return invalid(ProjectErrorCode::malformed, "Projection topology does not cover a selected vertex");
    return std::move(hits.front()); // The stable face order resolves equivalent hits.
}

ProjectResult<std::vector<MeshInfluence>> apply_locks(const SampledRow& row, const MeshVertex& target,
                                                     const std::set<ObjectId>& locks) {
    Row result;
    Dyadic residual{1};
    for (const auto& [bone, weight] : target.influences) {
        if (!locks.contains(bone)) continue;
        result.emplace(bone, weight);
        residual = residual - Dyadic{weight};
    }
    if (row.masses.empty()) {
        if (result.empty()) return std::vector<MeshInfluence>{};
        return invalid(ProjectErrorCode::malformed, "Projection locks prevent a rigid row");
    }
    Dyadic unlocked;
    for (const auto& [bone, mass] : row.masses)
        if (!locks.contains(bone)) unlocked = unlocked + mass;
    if (residual.sign() < 0 || (residual.sign() > 0 && !unlocked.sign()))
        return invalid(ProjectErrorCode::malformed, "Projection locks leave impossible unlocked mass");
    if (residual.sign() > 0) {
        for (const auto& [bone, mass] : row.masses) {
            if (locks.contains(bone)) continue;
            const double scaled = (mass * residual).rounded_unit_quotient(unlocked);
            if (!(scaled > 0 && std::isfinite(scaled)))
                return invalid(ProjectErrorCode::malformed, "Projection unlocked mass cannot be normalized");
            result.emplace(bone, scaled);
        }
    }
    std::vector<MeshInfluence> output;
    output.reserve(result.size());
    for (const auto& [bone, weight] : result) output.push_back({bone, weight});
    return output;
}

} // namespace

ProjectResult<Transform2D> weight_projection_bind_transform(
    Transform2D mesh_to_bind, WeightProjectionPlacement placement) {
    const ProjectionEnvironment environment;
    if (!environment.ready)
        return invalid(ProjectErrorCode::invalid_transform, "Projection cannot establish binary64 arithmetic");
    return projection_transform(mesh_to_bind, placement);
}

ProjectResult<EditMeshVertices> plan_weight_projection(
    WeightCopyEndpoint source, WeightProjectionPlacement source_placement,
    WeightCopyEndpoint target, WeightProjectionPlacement target_placement,
    std::span<const MeshVertexId> selection, std::span<const ObjectId> locked) {
    const ProjectionEnvironment environment;
    if (!environment.ready)
        return invalid(ProjectErrorCode::invalid_transform, "Projection cannot establish binary64 arithmetic");
    if (!source.rig || source.rig != target.rig || !source.attachment || !target.attachment ||
        source.attachment == target.attachment || !source.mesh || !target.mesh || source.mesh == target.mesh)
        return invalid(ProjectErrorCode::invalid_reference, "Projection requires distinct attachments and meshes in one rig");
    const auto palette = [](const MeshDefinition& mesh) -> std::optional<std::map<ObjectId, Transform2D>> {
        std::map<ObjectId, Transform2D> bones;
        for (const auto& bone : mesh.bones)
            if (!bone.id || !bone.world.inverse() || !bones.emplace(bone.id, bone.world).second) return {};
        return bones;
    };
    const auto source_palette = palette(source.geometry), target_palette = palette(target.geometry);
    if (!source_palette || !target_palette || source_palette != target_palette)
        return invalid(ProjectErrorCode::malformed, "Projection requires matching saved bind palettes");

    const auto from = projection_transform(source.geometry.mesh_to_bind, source_placement);
    const auto to = projection_transform(target.geometry.mesh_to_bind, target_placement);
    if (!from) return std::unexpected(from.error());
    if (!to) return std::unexpected(to.error());
    if (!source.geometry.mesh_to_bind.inverse() || !target.geometry.mesh_to_bind.inverse())
        return invalid(ProjectErrorCode::invalid_transform, "Projection requires invertible mesh-to-bind transforms");

    const auto compile = [](const WeightCopyEndpoint& endpoint) {
        const auto& mesh = endpoint.geometry;
        return compile_mesh({endpoint.mesh, mesh.topology_revision, mesh.vertices, mesh.triangles},
                            mesh.mesh_to_bind, mesh.bones);
    };
    const auto source_rest = compile(source);
    if (!source_rest) return std::unexpected(source_rest.error());
    const auto target_rest = compile(target);
    if (!target_rest) return std::unexpected(target_rest.error());
    const auto mapped_source = map_mesh(source, *from, conditioned_sign(*from));
    if (!mapped_source) return std::unexpected(mapped_source.error());
    const auto mapped_target = map_mesh(target, *to, conditioned_sign(*to));
    if (!mapped_target) return std::unexpected(mapped_target.error());

    const std::set<MeshVertexId> selected(selection.begin(), selection.end());
    if (selected.empty() || selected.size() != selection.size())
        return invalid(ProjectErrorCode::invalid_reference, "Projection requires unique selected target vertices");
    std::set<std::size_t> selected_indices;
    for (const auto id : selected) {
        const auto found = mapped_target->indices.find(id);
        if (found == mapped_target->indices.end())
            return invalid(ProjectErrorCode::invalid_reference, "Projection target selection is stale");
        selected_indices.insert(found->second);
    }
    std::set<Edge> checked_edges;
    std::map<Edge, unsigned> incidence;
    for (const auto& face : mapped_source->faces)
        for (std::size_t i = 0; i < 3; ++i)
            ++incidence[std::minmax(face.indices[i], face.indices[(i + 1) % 3])];
    for (const auto& face : mapped_target->faces) {
        for (std::size_t i = 0; i < 3; ++i) {
            const auto a = face.indices[i], b = face.indices[(i + 1) % 3];
            if (selected_indices.contains(a) && selected_indices.contains(b) &&
                checked_edges.insert(std::minmax(a, b)).second &&
                !covered_edge({mapped_target->points[a], mapped_target->points[b]}, *mapped_source))
                return invalid(ProjectErrorCode::malformed, "Projection topology does not cover a selected edge");
        }
        if (std::ranges::all_of(face.indices, [&](std::size_t i) { return selected_indices.contains(i); }) &&
            !covered_face(face, *mapped_source, incidence))
            return invalid(ProjectErrorCode::malformed, "Projection topology does not cover a selected face");
    }

    const std::set<ObjectId> locks(locked.begin(), locked.end());
    std::vector<Dyadic> row_totals(source.geometry.vertices.size());
    for (std::size_t i = 0; i < row_totals.size(); ++i)
        for (const auto& influence : source.geometry.vertices[i].influences)
            row_totals[i] = row_totals[i] + Dyadic{influence.weight};
    EditMeshVertices result{target.mesh, target.geometry.topology_revision, {}};
    for (const auto id : selected) {
        const auto index = mapped_target->indices.at(id);
        const auto weights = sample(mapped_target->points[index], *mapped_source, source.geometry.vertices, row_totals);
        if (!weights) return std::unexpected(weights.error());
        const auto& existing = target.geometry.vertices[index];
        auto row = apply_locks(*weights, existing, locks);
        if (!row) return std::unexpected(row.error());
        if (!std::ranges::is_permutation(*row, existing.influences))
            result.edits.push_back({id, {}, {}, std::move(*row)});
    }
    return result;
}

} // namespace foundation
