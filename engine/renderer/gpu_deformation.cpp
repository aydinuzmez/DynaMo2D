#include "renderer/gpu_deformation.hpp"
#include <algorithm>
#include <foundation/skeleton.hpp>

#include <cmath>
#include <limits>

namespace foundation::render {
namespace {

constexpr const char* skin_shader = R"(
struct SourceVertex { rest: vec2f, offset: vec2f, first: u32, count: u32 };
struct Influence { bone: u32, weight: f32 };
struct Affine { x: vec4f, y: vec4f };
@group(0) @binding(0) var<storage, read> vertices: array<SourceVertex>;
@group(0) @binding(1) var<storage, read> influences: array<Influence>;
@group(0) @binding(2) var<storage, read> palette: array<Affine>;
@group(0) @binding(3) var<storage, read_write> output: array<vec2f>;
fn apply(m: Affine, point: vec2f) -> vec2f {
    let p = vec3f(point, 1.0);
    return vec2f(dot(m.x.xyz, p), dot(m.y.xyz, p));
}
@compute @workgroup_size(64)
fn skin(@builtin(global_invocation_id) index: vec3u) {
    let i = index.x;
    if (i >= arrayLength(&vertices)) { return; }
    let v = vertices[i];
    let point = v.rest + v.offset;
    if (v.count == 0u) {
        output[i] = apply(palette[0u], point);
        return;
    }
    var result = vec2f(0.0);
    for (var j = 0u; j < v.count; j++) {
        let influence = influences[v.first + j];
        result += influence.weight * apply(palette[1u + influence.bone], point);
    }
    output[i] = result;
}
)";

constexpr const char* warp_shader = R"(
struct Point {
    rest: vec2f, columns: u32, unused: u32,
    x: vec4u, y: vec4u, wx: vec4f, wy: vec4f
};
@group(0) @binding(0) var<storage, read> points: array<Point>;
@group(0) @binding(1) var<storage, read> controls: array<vec2f>;
@group(0) @binding(2) var<storage, read_write> output: array<vec2f>;
@compute @workgroup_size(64)
fn warp(@builtin(global_invocation_id) index: vec3u) {
    let i = index.x;
    if (i >= arrayLength(&points)) { return; }
    let point = points[i];
    var displacement = vec2f(0.0);
    for (var y = 0u; y < 4u; y++) {
        for (var x = 0u; x < 4u; x++) {
            displacement += controls[point.y[y] * point.columns + point.x[x]] * (point.wx[x] * point.wy[y]);
        }
    }
    output[i] = point.rest + displacement;
}
)";

constexpr const char* viewport_skin_shader = R"(
struct Rest { position: vec2f, first: u32, count: u32 };
struct Influence { bone: u32, weight: f32 };
struct Affine { x: vec4f, y: vec4f };
struct Work {
    offset: vec2f, vertex: u32, palette: u32, output: u32, pad: u32,
    first_warp: u32, warp_count: u32, warp_linear: vec4f
};
struct Lattice {
    minimum: vec2f, maximum: vec2f, cells: vec2u, first_control: u32, parent: u32,
    strength: f32, cubic_mode: u32, unused: vec2u
};
struct Axis { indices: vec4u, weights: vec4f };
@group(0) @binding(0) var<storage, read> vertices: array<Rest>;
@group(0) @binding(1) var<storage, read> influences: array<Influence>;
@group(0) @binding(2) var<storage, read> palette: array<Affine>;
@group(0) @binding(3) var<storage, read> jobs: array<Work>;
@group(0) @binding(4) var<storage, read> warps: array<Lattice>;
@group(0) @binding(5) var<storage, read> controls: array<vec2f>;
@group(0) @binding(6) var<storage, read_write> draw: array<f32>;
fn lattice_axis(normalized: f32, count: u32, cubic_mode: u32) -> Axis {
    let position = normalized * f32(count - 1u);
    let cell = i32(min(u32(position), count - 2u));
    let t = position - f32(cell);
    if (cubic_mode == 0u) {
        return Axis(vec4u(u32(cell), u32(cell + 1), 0u, 0u), vec4f(1.0 - t, t, 0.0, 0.0));
    }
    let square = t * t;
    let cube = square * t;
    let rest = 1.0 - t;
    let index = vec4u(clamp(vec4i(cell - 1, cell, cell + 1, cell + 2), vec4i(0), vec4i(i32(count) - 1)));
    return Axis(index, vec4f(rest * rest * rest, 4.0 - 6.0 * square + 3.0 * cube,
                            1.0 + 3.0 * t + 3.0 * square - 3.0 * cube, cube) / 6.0);
}
fn lattice_delta(lattice: Lattice, point: vec2f) -> vec2f {
    let clamped = (clamp(point, lattice.minimum, lattice.maximum) - lattice.minimum) /
                  (lattice.maximum - lattice.minimum);
    let x = lattice_axis(clamped.x, lattice.cells.x, lattice.cubic_mode);
    let y = lattice_axis(clamped.y, lattice.cells.y, lattice.cubic_mode);
    let taps = select(2u, 4u, lattice.cubic_mode != 0u);
    var delta = vec2f(0.0);
    for (var j = 0u; j < taps; j++) {
        for (var i = 0u; i < taps; i++) {
            let offset = lattice.first_control + y.indices[j] * lattice.cells.x + x.indices[i];
            delta += controls[offset] * (x.weights[i] * y.weights[j]);
        }
    }
    return delta * lattice.strength;
}
fn warp_offset(job: Work, rest: vec2f) -> vec2f {
    var local: array<vec2f, 8>;
    var roots = vec2f(0.0);
    for (var i = 0u; i < job.warp_count; i++) {
        let lattice = warps[job.first_warp + i];
        var displacement = local[i];
        if (lattice.strength > 0.0) {
            displacement += lattice_delta(lattice, rest + displacement);
        }
        if (lattice.parent < job.warp_count) {
            local[lattice.parent] += displacement;
        } else {
            roots += displacement;
        }
    }
    return vec2f(dot(job.warp_linear.xy, roots), dot(job.warp_linear.zw, roots));
}
fn apply(m: Affine, point: vec2f) -> vec2f {
    let p = vec3f(point, 1.0);
    return vec2f(dot(m.x.xyz, p), dot(m.y.xyz, p));
}
@compute @workgroup_size(64)
fn skin(@builtin(global_invocation_id) index: vec3u) {
    if (index.x >= arrayLength(&jobs)) { return; }
    let job = jobs[index.x];
    let v = vertices[job.vertex];
    var point = v.position + job.offset;
    if (job.warp_count > 0u) {
        point += warp_offset(job, v.position);
    }
    var xy = vec2f(0.0);
    if (v.count == 0u) {
        xy = apply(palette[job.palette], point);
    } else {
        for (var i = 0u; i < v.count; i++) {
            let influence = influences[v.first + i];
            xy += influence.weight * apply(palette[job.palette + 1u + influence.bone], point);
        }
    }
    // Preserve the CPU-uploaded coordinates if float32 arithmetic exceeds its range.
    if (all(abs(xy) <= vec2f(3.40282346e+38))) {
        draw[job.output * 11u] = xy.x;
        draw[job.output * 11u + 1u] = xy.y;
    }
}
)";
struct ViewportRest { float x, y; std::uint32_t first, count; };
struct ViewportJob {
    float dx, dy;
    std::uint32_t vertex, palette, output, pad, first_warp, warp_count;
    std::array<float, 4> warp_linear;
};
struct ViewportWarp {
    float x0, y0, x1, y1;
    std::uint32_t columns, rows, first_control, parent;
    float strength;
    std::uint32_t smooth, pad0, pad1;
};
static_assert(sizeof(ViewportRest) == 16 && sizeof(ViewportJob) == 48 && sizeof(ViewportWarp) == 48 && sizeof(Vertex) == 44);

struct SourcePoint {
    float x, y;
    std::uint32_t columns, padding;
    std::array<std::uint32_t, 4> ix, iy;
    std::array<float, 4> wx, wy;
};
static_assert(sizeof(SourcePoint) == 80);

struct SourceVertex { float x, y, offset_x, offset_y; std::uint32_t first, count; };
struct Influence { std::uint32_t bone; float weight; };
using Affine = std::array<float, 8>;
static_assert(sizeof(SourceVertex) == 24 && sizeof(Influence) == 8 && sizeof(Affine) == 32);

bool representable(double value) {
    return std::isfinite(value) && std::abs(value) <= std::numeric_limits<float>::max();
}
std::optional<Affine> pack(Transform2D matrix) {
    const auto [a, b, c, d] = matrix.linear;
    const auto [x, y] = matrix.translation;
    if (!representable(a) || !representable(b) || !representable(c) || !representable(d) ||
        !representable(x) || !representable(y))
        return {};
    return Affine{static_cast<float>(a), static_cast<float>(b), static_cast<float>(x), 0,
                  static_cast<float>(c), static_cast<float>(d), static_cast<float>(y), 0};
}
std::unexpected<ProjectError> invalid(const char* message) {
    return std::unexpected(ProjectError{ProjectErrorCode::malformed, message});
}
wgpu::ComputePipeline pipeline(const wgpu::Device& device, const char* text, const char* entry) {
    wgpu::ShaderSourceWGSL source{};
    source.code = text;
    wgpu::ShaderModuleDescriptor module{};
    module.nextInChain = &source;
    wgpu::ComputePipelineDescriptor descriptor{};
    descriptor.compute.module = device.CreateShaderModule(&module);
    descriptor.compute.entryPoint = entry;
    return device.CreateComputePipeline(&descriptor);
}

wgpu::Buffer storage(const wgpu::Device& device, std::size_t size, wgpu::BufferUsage extra) {
    wgpu::BufferDescriptor descriptor{};
    descriptor.size = size;
    descriptor.usage = wgpu::BufferUsage::Storage | extra;
    return device.CreateBuffer(&descriptor);
}
template <typename T>
wgpu::Buffer upload(const wgpu::Device& device, const std::vector<T>& values) {
    const auto view = std::span(values);
    auto result = storage(device, view.size_bytes(), wgpu::BufferUsage::CopyDst);
    device.GetQueue().WriteBuffer(result, 0, view.data(), view.size_bytes());
    return result;
}
template <std::size_t Count>
void dispatch(const wgpu::Device& device, const wgpu::CommandEncoder& encoder, const wgpu::ComputePipeline& compute,
              const std::array<wgpu::Buffer, Count>& resources, std::size_t points) {
    std::array<wgpu::BindGroupEntry, Count> entries{};
    for (std::uint32_t i = 0; i < entries.size(); ++i) {
        entries[i].binding = i;
        entries[i].buffer = resources[i];
        entries[i].size = resources[i].GetSize();
    }
    wgpu::BindGroupDescriptor descriptor{};
    descriptor.layout = compute.GetBindGroupLayout(0);
    descriptor.entryCount = entries.size();
    descriptor.entries = entries.data();
    const auto bindings = device.CreateBindGroup(&descriptor);
    const auto pass = encoder.BeginComputePass();
    pass.SetPipeline(compute);
    pass.SetBindGroup(0, bindings);
    pass.DispatchWorkgroups(static_cast<std::uint32_t>((points + 63) / 64));
    pass.End();
}
} // namespace

GpuSkinning::GpuSkinning(wgpu::Device device)
    : device_(std::move(device)), pipeline_(pipeline(device_, skin_shader, "skin")) {}

ProjectResult<wgpu::Buffer> GpuSkinning::encode(const wgpu::CommandEncoder& encoder, const CompiledMesh& mesh,
                                              std::span<const Transform2D> pose, std::span<const Vector2> offsets) const {
    const auto vertices = mesh.vertices();
    if (vertices.empty() || pose.size() != mesh.mesh_to_bone().size() ||
        (!offsets.empty() && offsets.size() != vertices.size()))
        return invalid("GPU skinning buffers do not match the compiled mesh");

    wgpu::Limits limits;
    if (device_.GetLimits(&limits) != wgpu::Status::Success ||
        (vertices.size() + 63) / 64 > limits.maxComputeWorkgroupsPerDimension ||
        vertices.size() > limits.maxStorageBufferBindingSize / sizeof(SourceVertex) ||
        pose.size() + 1 > limits.maxStorageBufferBindingSize / sizeof(Affine))
        return invalid("GPU skinning exceeds device dispatch or palette limits");

    std::vector<Affine> palette;
    palette.reserve(pose.size() + 1);
    const auto bind = pack(mesh.mesh_to_bind());
    if (!bind)
        return invalid("GPU mesh bind transform exceeds float32 range");
    palette.push_back(*bind);
    for (std::size_t i = 0; i < pose.size(); ++i) {
        const auto transform = pack(pose[i] * mesh.mesh_to_bone()[i]);
        if (!transform)
            return invalid("GPU skinning palette exceeds float32 range");
        palette.push_back(*transform);
    }

    std::vector<SourceVertex> source;
    std::vector<Influence> influences;
    source.reserve(vertices.size());
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const auto point = vertices[i].rest;
        const auto offset = offsets.empty() ? Vector2{} : offsets[i];
        const auto weights = mesh.influences(i);
        if (!representable(point.x) || !representable(point.y) || !representable(offset.x) || !representable(offset.y) ||
            influences.size() + weights.size() > limits.maxStorageBufferBindingSize / sizeof(Influence) ||
            influences.size() + weights.size() > std::numeric_limits<std::uint32_t>::max())
            return invalid("GPU mesh vertices or influence storage exceed device limits");
        source.push_back({static_cast<float>(point.x), static_cast<float>(point.y),
                         static_cast<float>(offset.x), static_cast<float>(offset.y),
                         static_cast<std::uint32_t>(influences.size()), static_cast<std::uint32_t>(weights.size())});
        for (const auto& influence : weights)
            influences.push_back({static_cast<std::uint32_t>(influence.bone), static_cast<float>(influence.weight)});
    }
    if (influences.empty())
        influences.push_back({});

    const auto output = storage(device_, vertices.size() * sizeof(float) * 2,
                                wgpu::BufferUsage::CopySrc | wgpu::BufferUsage::Vertex);
    dispatch(device_, encoder, pipeline_, std::array{upload(device_, source), upload(device_, influences),
                                                    upload(device_, palette), output}, vertices.size());
    return output;
}

ViewportSkinning::ViewportSkinning(wgpu::Device device)
    : device_(std::move(device)), pipeline_(pipeline(device_, viewport_skin_shader, "skin")) {}

bool ViewportSkinning::write(Buffer& buffer, std::span<const std::byte> data) {
    if (data.empty())
        return false;
    if (buffer.value && std::ranges::equal(data, buffer.previous))
        return true;
    if (data.size() > buffer.capacity) {
        auto created = storage(device_, data.size(), wgpu::BufferUsage::CopyDst);
        if (!created)
            return false;
        buffer = {std::move(created), data.size(), {}};
    }
    device_.GetQueue().WriteBuffer(buffer.value, 0, data.data(), data.size());
    buffer.previous.assign(data.begin(), data.end());
    uploaded_ += data.size();
    return true;
}

std::size_t ViewportSkinning::bytes() const noexcept {
    std::size_t size = 0;
    for (const auto& buffer : buffers_)
        size += buffer.capacity;
    return size;
}

std::size_t ViewportSkinning::encode(const wgpu::CommandEncoder& encoder, const Geometry& geometry,
                                    const wgpu::Buffer& draw_vertices, const wgpu::PassTimestampWrites* timing) {
    uploaded_ = 0;
    wgpu::Limits limits{};
    if (geometry.skin_ranges.empty() || !pipeline_ || device_.GetLimits(&limits) != wgpu::Status::Success ||
        geometry.vertices.size() > limits.maxStorageBufferBindingSize / sizeof(Vertex))
        return 0;
    std::vector<ViewportRest> vertices;
    std::vector<Influence> influences;
    std::vector<Affine> palette;
    std::vector<ViewportJob> jobs;
    std::vector<ViewportWarp> warps;
    std::vector<std::array<float, 2>> controls;
    std::map<const CompiledMesh*, std::uint32_t> layouts;
    const auto fits = [&](std::size_t count, std::size_t stride) {
        return count <= limits.maxStorageBufferBindingSize / stride &&
               count <= std::numeric_limits<std::uint32_t>::max();
    };
    for (const auto& range : geometry.skin_ranges) {
        const auto& mesh = *range.skin.mesh;
        const auto rest = mesh.vertices();
        const auto offsets = range.skin.offsets;
        const auto bind = mesh.mesh_to_bone();
        if (rest.empty() || range.first > geometry.vertices.size() || rest.size() > geometry.vertices.size() - range.first ||
            (!offsets.empty() && offsets.size() != rest.size()) || bind.size() != range.skin.bones.size() ||
            !fits(jobs.size() + rest.size(), sizeof(ViewportJob)) ||
            !fits(palette.size() + bind.size() + 1, sizeof(Affine)))
            return 0;
        auto [layout, inserted] = layouts.try_emplace(&mesh, static_cast<std::uint32_t>(vertices.size()));
        if (inserted) {
            if (!fits(vertices.size() + rest.size(), sizeof(ViewportRest)))
                return 0;
            for (std::size_t v = 0; v < rest.size(); ++v) {
                const auto weights = mesh.influences(v);
                const auto point = rest[v].rest;
                if (!fits(influences.size() + weights.size(), sizeof(Influence)) ||
                    !representable(point.x) || !representable(point.y))
                    return 0;
                vertices.push_back({static_cast<float>(point.x), static_cast<float>(point.y),
                                    static_cast<std::uint32_t>(influences.size()), static_cast<std::uint32_t>(weights.size())});
                for (const auto& influence : weights)
                    influences.push_back({static_cast<std::uint32_t>(influence.bone), static_cast<float>(influence.weight)});
            }
        }
        const auto palette_base = static_cast<std::uint32_t>(palette.size());
        const auto rigid = pack(range.scene_transform * mesh.mesh_to_bind() * range.skin.attachment_local);
        if (!rigid)
            return 0;
        palette.push_back(*rigid);
        for (std::size_t i = 0; i < bind.size(); ++i) {
            const auto affine = pack(range.scene_transform * range.skin.bones[i] * bind[i] * range.skin.attachment_local);
            if (!affine)
                return 0;
            palette.push_back(*affine);
        }
        const auto stage_count = range.skin.warps.size();
        const auto first_warp = static_cast<std::uint32_t>(warps.size());
        const auto first_control = static_cast<std::uint32_t>(controls.size());
        const auto warp_linear = pack({range.skin.warp_linear, {}});
        if (stage_count > 8 || !warp_linear ||
            !fits(warps.size() + stage_count, sizeof(ViewportWarp)) ||
            !fits(controls.size() + range.skin.warp_controls.size(), sizeof(controls.front())))
            return 0;
        for (std::size_t i = 0; i < stage_count; ++i) {
            const auto& stage = range.skin.warps[i];
            const auto& grid = stage.grid;
            const auto count = static_cast<std::size_t>(grid.columns) * grid.rows;
            if (!representable(grid.minimum.x) || !representable(grid.minimum.y) ||
                !representable(grid.maximum.x) || !representable(grid.maximum.y) ||
                (stage.parent != PoseWarp::root && (stage.parent <= i || stage.parent >= stage_count)) ||
                (stage.strength > 0 && (stage.first_control > range.skin.warp_controls.size() ||
                                        count > range.skin.warp_controls.size() - stage.first_control)))
                return 0;
            const auto x0 = static_cast<float>(grid.minimum.x), x1 = static_cast<float>(grid.maximum.x);
            const auto y0 = static_cast<float>(grid.minimum.y), y1 = static_cast<float>(grid.maximum.y);
            if (!(x0 < x1 && y0 < y1) || !std::isfinite(x1 - x0) || !std::isfinite(y1 - y0))
                return 0;
            warps.push_back({x0, y0, x1, y1, grid.columns, grid.rows,
                             first_control + static_cast<std::uint32_t>(stage.first_control),
                             stage.parent == PoseWarp::root ? 8U : static_cast<std::uint32_t>(stage.parent),
                             static_cast<float>(stage.strength),
                             grid.interpolation == WarpInterpolation::cubic_bspline ? 1U : 0U, 0, 0});
        }
        for (const auto point : range.skin.warp_controls) {
            if (!representable(point.x) || !representable(point.y))
                return 0;
            controls.push_back({static_cast<float>(point.x), static_cast<float>(point.y)});
        }
        for (std::uint32_t v = 0; v < rest.size(); ++v) {
            const auto offset = offsets.empty() ? Vector2{} : offsets[v];
            if (!representable(offset.x) || !representable(offset.y))
                return 0;
            jobs.push_back({static_cast<float>(offset.x), static_cast<float>(offset.y),
                            layout->second + v, palette_base, range.first + v, 0,
                            first_warp, static_cast<std::uint32_t>(stage_count),
                            {(*warp_linear)[0], (*warp_linear)[1], (*warp_linear)[4], (*warp_linear)[5]}});
        }
    }
    if ((jobs.size() + 63) / 64 > limits.maxComputeWorkgroupsPerDimension)
        return 0;
    if (influences.empty())
        influences.push_back({});
    if (warps.empty()) warps.push_back({});
    if (controls.empty()) controls.push_back({});
    const std::array data{std::as_bytes(std::span<const ViewportRest>(vertices)),
                          std::as_bytes(std::span<const Influence>(influences)),
                          std::as_bytes(std::span<const Affine>(palette)),
                          std::as_bytes(std::span<const ViewportJob>(jobs)),
                          std::as_bytes(std::span<const ViewportWarp>(warps)),
                          std::as_bytes(std::span<const std::array<float, 2>>(controls))};
    std::array<wgpu::BindGroupEntry, 7> entries{};
    for (std::uint32_t i = 0; i < buffers_.size(); ++i) {
        if (!write(buffers_[i], data[i]))
            return 0;
        entries[i].binding = i;
        entries[i].buffer = buffers_[i].value;
        entries[i].size = data[i].size();
    }
    entries[6].binding = 6;
    entries[6].buffer = draw_vertices;
    entries[6].size = geometry.vertices.size() * sizeof(Vertex);
    wgpu::BindGroupDescriptor descriptor{};
    descriptor.layout = pipeline_.GetBindGroupLayout(0);
    descriptor.entryCount = entries.size();
    descriptor.entries = entries.data();
    const auto bindings = device_.CreateBindGroup(&descriptor);
    wgpu::ComputePassDescriptor pass_descriptor{};
    pass_descriptor.timestampWrites = timing;
    const auto pass = encoder.BeginComputePass(&pass_descriptor);
    pass.SetPipeline(pipeline_);
    pass.SetBindGroup(0, bindings);
    pass.DispatchWorkgroups(static_cast<std::uint32_t>((jobs.size() + 63) / 64));
    pass.End();
    return jobs.size();
}

GpuWarp::GpuWarp(wgpu::Device device)
    : device_(std::move(device)), pipeline_(pipeline(device_, warp_shader, "warp")) {}

ProjectResult<wgpu::Buffer> GpuWarp::encode(const wgpu::CommandEncoder& encoder, const CompiledWarp& warp,
                                          std::span<const Vector2> controls, double strength) const {
    if (warp.points().empty() || controls.size() != warp.control_count() ||
        !std::isfinite(strength) || strength < 0 || strength > 1)
        return invalid("GPU warp control buffers or strength are invalid");
    wgpu::Limits limits;
    if (device_.GetLimits(&limits) != wgpu::Status::Success ||
        (warp.points().size() + 63) / 64 > limits.maxComputeWorkgroupsPerDimension ||
        warp.points().size() > limits.maxStorageBufferBindingSize / sizeof(SourcePoint) ||
        controls.size() > limits.maxStorageBufferBindingSize / sizeof(std::array<float, 2>))
        return invalid("GPU warp exceeds device limits");
    std::vector<std::array<float, 2>> gpu_controls;
    gpu_controls.reserve(controls.size());
    for (const auto control : controls) {
        if (!representable(control.x) || !representable(control.y))
            return invalid("GPU warp control exceeds float32 range");
        gpu_controls.push_back({static_cast<float>(control.x * strength), static_cast<float>(control.y * strength)});
    }
    std::vector<SourcePoint> points;
    points.reserve(warp.points().size());
    for (const auto& point : warp.points()) {
        if (!representable(point.rest.x) || !representable(point.rest.y))
            return invalid("GPU warp point exceeds float32 range");
        SourcePoint gpu{static_cast<float>(point.rest.x), static_cast<float>(point.rest.y),
                        static_cast<std::uint32_t>(warp.columns()), 0, point.x.indices, point.y.indices, {}, {}};
        for (std::size_t i = 0; i < gpu.wx.size(); ++i) {
            gpu.wx[i] = static_cast<float>(point.x.weights[i]);
            gpu.wy[i] = static_cast<float>(point.y.weights[i]);
        }
        points.push_back(gpu);
    }
    const auto output = storage(device_, points.size() * sizeof(float) * 2,
                                wgpu::BufferUsage::CopySrc | wgpu::BufferUsage::Vertex);
    dispatch(device_, encoder, pipeline_, std::array{upload(device_, points), upload(device_, gpu_controls), output},
             points.size());
    return output;
}

} // namespace foundation::render
