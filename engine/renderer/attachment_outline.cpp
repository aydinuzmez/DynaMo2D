#include "renderer/attachment_outline.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace foundation::render {

std::vector<BoundaryEdge> mesh_boundary(std::span<const std::uint32_t> indices) {
    std::vector<BoundaryEdge> edges;
    edges.reserve(indices.size());
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
        for (std::size_t side = 0; side < 3; ++side) {
            const auto [a, b] = std::minmax(indices[i + side], indices[i + (side + 1) % 3]);
            if (a != b) edges.push_back({a, b});
        }
    }
    std::ranges::sort(edges);
    auto write = edges.begin();
    for (auto current = edges.begin(); current != edges.end();) {
        const auto next = std::upper_bound(current, edges.end(), *current);
        if (next - current == 1) *write++ = *current;
        current = next;
    }
    edges.erase(write, edges.end());
    return edges;
}

std::vector<std::vector<std::uint32_t>> boundary_paths(std::span<const BoundaryEdge> edges) {
    std::map<std::uint32_t, std::vector<std::size_t>> incident;
    for (std::size_t i = 0; i < edges.size(); ++i)
        for (const auto vertex : edges[i]) incident[vertex].push_back(i);
    std::vector<bool> used(edges.size());
    std::vector<std::vector<std::uint32_t>> result;
    for (const auto& [start, start_edges] : incident) {
        for (auto edge : start_edges) {
            if (used[edge]) continue;
            auto& path = result.emplace_back(1, start);
            auto vertex = start;
            while (true) {
                used[edge] = true;
                vertex = edges[edge][edges[edge][0] == vertex ? 1 : 0];
                path.push_back(vertex);
                const auto& neighbors = incident.at(vertex);
                const auto next = std::ranges::find_if(neighbors, [&](std::size_t candidate) {
                    return !used[candidate];
                });
                if (next == neighbors.end()) break;
                edge = *next;
            }
        }
    }
    return result;
}

std::vector<OutlineSegment> alpha_outline(std::span<const std::uint8_t> rgba,
    std::uint32_t width, std::uint32_t height, std::array<float, 4> crop) {
    if (!width || !height || rgba.size() / 4 / width < height ||
        !std::ranges::all_of(crop, [](float coordinate) { return std::isfinite(coordinate); }))
        return {};
    const auto left = static_cast<double>(std::min(crop[0], crop[2]));
    const auto right = static_cast<double>(std::max(crop[0], crop[2]));
    const auto top = static_cast<double>(std::min(crop[1], crop[3]));
    const auto bottom = static_cast<double>(std::max(crop[1], crop[3]));
    if (left == right || top == bottom) return {};

    // Duplicate crop edges to put a virtual transparent sample directly outside the crop.
    const auto axis = [](double low, double high, std::uint32_t size) {
        std::vector<double> positions{low, low};
        const auto first = static_cast<std::uint32_t>(std::floor(std::clamp(low, 0.0, 1.0) * size));
        const auto end = static_cast<std::uint32_t>(std::ceil(std::clamp(high, 0.0, 1.0) * size));
        for (auto i = first; i < end; ++i) {
            const auto center = (static_cast<double>(i) + 0.5) / size;
            if (center > low && center < high) positions.push_back(center);
        }
        positions.push_back(high);
        positions.push_back(high);
        return positions;
    };
    const auto x = axis(left, right, width), y = axis(top, bottom, height);
    struct Sample {
        std::uint32_t first, next;
        double fraction;
    };
    const auto samples = [](const std::vector<double>& axis_positions, std::uint32_t size) {
        std::vector<Sample> result;
        result.reserve(axis_positions.size());
        for (const auto uv : axis_positions) {
            const auto at = std::clamp(uv * size - 0.5, 0.0, static_cast<double>(size - 1));
            const auto first = static_cast<std::uint32_t>(at);
            result.push_back({first, std::min(first + 1, size - 1), at - first});
        }
        return result;
    };
    const auto columns = samples(x, width), rows = samples(y, height);
    const auto alpha = [&](std::uint32_t column, std::uint32_t row) {
        return static_cast<double>(rgba[(std::size_t{row} * width + column) * 4 + 3]);
    };
    const auto fill = [&](std::vector<double>& values, std::size_t row) {
        if (row + 1 == y.size()) {
            std::ranges::fill(values, 0.0);
            return;
        }
        const auto [a, b, fy] = rows[row];
        for (std::size_t i = 1; i + 1 < x.size(); ++i) {
            const auto [left_cell, right_cell, fx] = columns[i];
            values[i] = std::lerp(std::lerp(alpha(left_cell, a), alpha(right_cell, a), fx),
                                  std::lerp(alpha(left_cell, b), alpha(right_cell, b), fx), fy);
        }
    };
    // An iso-value of 127.5 includes integer alpha 128 and excludes integer alpha 127.
    constexpr double threshold = 127.5;
    const auto crossing = [](double a, double b) { return (threshold - a) / (b - a); };
    std::vector<double> above(x.size()), below(x.size());
    std::vector<OutlineSegment> segments;
    for (std::size_t row = 1; row < y.size(); ++row) {
        fill(below, row);
        for (std::size_t column = 1; column < x.size(); ++column) {
            const auto a = above[column - 1], b = above[column];
            const auto c = below[column], d = below[column - 1];
            const bool inside_a = a >= threshold, inside_b = b >= threshold,
                       inside_c = c >= threshold, inside_d = d >= threshold;
            std::array<Vector2, 4> points{};
            std::size_t count = 0;
            const auto left_edge = x[column - 1], right_edge = x[column];
            const auto top_edge = y[row - 1], bottom_edge = y[row];
            if (inside_a != inside_b)
                points[count++] = {std::lerp(left_edge, right_edge, crossing(a, b)), top_edge};
            if (inside_b != inside_c)
                points[count++] = {right_edge, std::lerp(top_edge, bottom_edge, crossing(b, c))};
            if (inside_d != inside_c)
                points[count++] = {std::lerp(left_edge, right_edge, crossing(d, c)), bottom_edge};
            if (inside_a != inside_d)
                points[count++] = {left_edge, std::lerp(top_edge, bottom_edge, crossing(a, d))};
            if (count == 2) {
                if (points[0] != points[1]) segments.push_back({points[0], points[1]});
            } else if (count == 4) {
                const auto center_filled = (a + b + c + d) * 0.25 >= threshold;
                const std::size_t adjacent = center_filled == inside_a ? 1 : 3;
                if (points[0] != points[adjacent]) segments.push_back({points[0], points[adjacent]});
                if (points[2] != points[4 - adjacent]) segments.push_back({points[2], points[4 - adjacent]});
            }
        }
        above.swap(below);
    }

    // Collapse collinear sequences, particularly along opaque cropped rectangles.
    std::map<std::pair<double, double>, std::uint32_t> ids;
    std::vector<Vector2> positions;
    std::vector<BoundaryEdge> edges;
    edges.reserve(segments.size());
    const auto id = [&](Vector2 point) {
        auto [entry, inserted] = ids.try_emplace({point.x, point.y}, static_cast<std::uint32_t>(positions.size()));
        if (inserted) positions.push_back(point);
        return entry->second;
    };
    for (const auto& segment : segments) edges.push_back({id(segment.a), id(segment.b)});
    segments.clear();
    for (const auto& path : boundary_paths(edges)) {
        auto start = positions[path.front()], last = positions[path[1]];
        for (std::size_t i = 2; i < path.size(); ++i) {
            const auto next = positions[path[i]];
            const auto before = last - start, after = next - last;
            const auto cross = before.x * after.y - before.y * after.x;
            if (std::abs(cross) > 1e-14 || before.x * after.x + before.y * after.y <= 0) {
                segments.push_back({start, last});
                start = last;
            }
            last = next;
        }
        if (start != last) segments.push_back({start, last});
    }
    return segments;
}
} // namespace foundation::render
