#include "renderer/gpu_deformation.hpp"
#include <foundation/skeleton.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <iostream>
#include <thread>

namespace {
using namespace foundation;

template <typename Ready>
bool wait(const wgpu::Instance& instance, Ready ready) {
    for (int attempt = 0; attempt < 5000 && !ready(); ++attempt) {
        instance.ProcessEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return ready();
}
} // namespace

int main() {
    using namespace foundation;
    const auto instance = wgpu::CreateInstance();
    if (!instance)
        return 1;
    wgpu::RequestAdapterOptions options{};
#ifdef __APPLE__
    options.backendType = wgpu::BackendType::Metal;
#elif defined(_WIN32)
    options.backendType = wgpu::BackendType::D3D12;
#endif
    wgpu::Adapter adapter;
    bool adapter_ready = false;
    instance.RequestAdapter(&options, wgpu::CallbackMode::AllowProcessEvents,
        [&](wgpu::RequestAdapterStatus status, wgpu::Adapter result, wgpu::StringView message) {
            adapter_ready = true;
            if (status == wgpu::RequestAdapterStatus::Success)
                adapter = std::move(result);
            else
                std::cerr << std::string_view(message) << '\n';
        });
    if (!wait(instance, [&] { return adapter_ready; }) || !adapter)
        return 2;

    wgpu::AdapterInfo info{};
    if (adapter.GetInfo(&info) != wgpu::Status::Success || info.backendType != options.backendType ||
        info.adapterType == wgpu::AdapterType::CPU)
        return 3;
    std::cout << "adapter " << std::string_view(info.device) << '\n';
    wgpu::Device device;
    bool device_ready = false;
    wgpu::DeviceDescriptor device_descriptor{};
    device_descriptor.SetUncapturedErrorCallback([](const wgpu::Device&, wgpu::ErrorType,
                                                    wgpu::StringView message) {
        std::cerr << std::string_view(message) << '\n';
    });
    adapter.RequestDevice(&device_descriptor, wgpu::CallbackMode::AllowProcessEvents,
        [&](wgpu::RequestDeviceStatus status, wgpu::Device result, wgpu::StringView message) {
            device_ready = true;
            if (status == wgpu::RequestDeviceStatus::Success)
                device = std::move(result);
            else
                std::cerr << std::string_view(message) << '\n';
        });
    if (!wait(instance, [&] { return device_ready; }) || !device)
        return 4;

    MeshGeometry geometry{{1, 1}, 1, {}, {}};
    std::vector<Vector2> offsets;
    const std::array<MeshBindBone, 2> bind{{{{2, 1}, {{}, {3, 5}}}, {{2, 2}, {{2, 0.25, 0, 3}, {-4, 1}}}}};
    const std::array pose{Transform2D{{-2, 0.3, 0.25, 0.5}, {12, 2}}, Transform2D{{1, 0.3, 0, 1.5}, {2, -1}}};
    for (std::uint64_t i = 0; i < 129; ++i) {
        auto influences = i % 3 == 0 ? std::vector<MeshInfluence>{} :
            std::vector<MeshInfluence>{{{2, 1}, 1}, {{2, 2}, static_cast<double>(i % 8)}};
        geometry.vertices.push_back({{3, i + 1}, {static_cast<double>(i) / 7, static_cast<double>(i % 13)}, {},
                                     std::move(influences)});
        offsets.push_back({static_cast<double>(i % 5) / 8, -0.25});
    }
    const auto mesh = compile_mesh(geometry, Transform2D{{}, {4, 2}}, bind);
    if (!mesh)
        return 5;
    std::vector<Vector2> expected(offsets.size());
    if (!(*mesh)->skin(pose, expected, offsets))
        return 6;
    const render::GpuSkinning gpu(device);
    const auto encoder = device.CreateCommandEncoder();
    const auto output = gpu.encode(encoder, **mesh, pose, offsets);
    if (!output) {
        std::cerr << output.error().detail << '\n';
        return 7;
    }
    std::vector<Vector2> rest;
    for (const auto& vertex : geometry.vertices)
        rest.push_back(vertex.position);
    std::array<std::vector<Vector2>, 2> expected_warp;
    std::array<wgpu::Buffer, 2> warp_output;
    const render::GpuWarp gpu_warp(device);
    for (std::size_t i = 0; i < warp_output.size(); ++i) {
        const auto mode = i == 0 ? WarpInterpolation::bilinear : WarpInterpolation::cubic_bspline;
        const auto warp = compile_warp({{2, 2}, {16, 10}, 3, 3, mode}, rest);
        if (!warp)
            return 12;
        std::array<Vector2, 9> controls{};
        controls[1] = {0.5, -0.9};
        controls[4] = {1.3, 2.7};
        controls[7] = {-1.7, 0.3};
        expected_warp[i].resize(rest.size());
        if (!warp->evaluate(controls, 0.6, expected_warp[i]))
            return 13;
        const auto result = gpu_warp.encode(encoder, *warp, controls, 0.6);
        if (!result)
            return 14;
        warp_output[i] = *result;
    }
    const WarpGrid child_grid{{2, 2}, {16, 10}, 2, 2, WarpInterpolation::bilinear};
    const WarpGrid parent_grid{{0, 0}, {20, 14}, 3, 3, WarpInterpolation::cubic_bspline};
    const auto child = compile_warp(child_grid, rest);
    const auto parent = compile_warp(parent_grid, rest);
    if (!child || !parent)
        return 15;
    std::array<Vector2, 13> controls{};
    controls[0] = {2, 1}; controls[3] = {0.75, -1};
    controls[5] = {-2, 3}; controls[8] = {5, -1.25};
    const std::array<PoseWarp, 2> nested{{{child_grid, 0, 1, 0.5}, {parent_grid, 4, PoseWarp::root, 0.75}}};
    std::vector<Vector2> child_delta(rest.size()), final_local(rest.size()), combined(rest.size());
    if (!child->evaluate(std::span(controls).first(4), 0.5, child_delta))
        return 16;
    for (std::size_t i = 0; i < rest.size(); ++i)
        child_delta[i] = child_delta[i] - rest[i];
    if (!parent->evaluate_shifted(std::span(controls).subspan(4), 0.75, child_delta, final_local))
        return 17;
    const Matrix2 post_warp{0.9, 0.25, -0.15, 0.7};
    for (std::size_t i = 0; i < rest.size(); ++i)
        combined[i] = post_warp * (final_local[i] - rest[i]) + offsets[i];
    const Transform2D attachment{{0.8, 0.15, 0, 1}, {4, -2}};
    const Transform2D placement{{-1, 0, 0, 1}, {15, 5}};
    std::vector<Vector2> production_expected(rest.size());
    if (!(*mesh)->skin(pose, production_expected, combined, attachment))
        return 18;
    for (auto& point : production_expected)
        point = placement.local_to_world(point);

    render::Geometry frame;
    const render::Vertex initial{22, 33, 0.25F, 0.75F, {0.1F, 0.5F, 0.8F, 1}};
    frame.vertices.assign(rest.size() + 2, initial);
    frame.skin_ranges.push_back({1, {mesh->get(), pose, offsets, attachment, nested, controls, post_warp}, placement});
    wgpu::BufferDescriptor draw_desc{};
    draw_desc.size = frame.vertices.size() * sizeof(render::Vertex);
    draw_desc.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::Storage |
                      wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::CopySrc;
    const auto draw = device.CreateBuffer(&draw_desc);
    device.GetQueue().WriteBuffer(draw, 0, frame.vertices.data(), draw_desc.size);
    render::ViewportSkinning production(device);
    if (production.encode(encoder, frame, draw) != rest.size())
        return 19;
    wgpu::BufferDescriptor descriptor{};
    const auto span_size = (*output).GetSize();
    const auto production_offset = span_size * (1 + warp_output.size());
    descriptor.size = production_offset + draw_desc.size;
    descriptor.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
    const auto readback = device.CreateBuffer(&descriptor);
    encoder.CopyBufferToBuffer(*output, 0, readback, 0, span_size);
    for (std::size_t i = 0; i < warp_output.size(); ++i)
        encoder.CopyBufferToBuffer(warp_output[i], 0, readback, span_size * (i + 1), span_size);
    encoder.CopyBufferToBuffer(draw, 0, readback, production_offset, draw_desc.size);
    const auto work = encoder.Finish();
    device.GetQueue().Submit(1, &work);
    bool mapped = false, callback = false;
    readback.MapAsync(wgpu::MapMode::Read, 0, descriptor.size, wgpu::CallbackMode::AllowProcessEvents,
        [&](wgpu::MapAsyncStatus status, wgpu::StringView message) {
            callback = true;
            mapped = status == wgpu::MapAsyncStatus::Success;
            if (!mapped)
                std::cerr << std::string_view(message) << '\n';
        });
    if (!wait(instance, [&] { return callback; }) || !mapped)
        return 8;
    const auto* actual = static_cast<const float*>(readback.GetConstMappedRange(0, descriptor.size));
    if (!actual)
        return 9;
    const auto error = [&](std::span<const Vector2> reference, std::size_t block) {
        double max_error = 0;
        const auto* values = actual + block * expected.size() * 2;
        for (std::size_t i = 0; i < reference.size(); ++i) {
            if (!std::isfinite(values[i * 2]) || !std::isfinite(values[i * 2 + 1]))
                return std::numeric_limits<double>::infinity();
            max_error = std::max(max_error, std::abs(values[i * 2] - reference[i].x));
            max_error = std::max(max_error, std::abs(values[i * 2 + 1] - reference[i].y));
        }
        return max_error;
    };
    const auto skin_error = error(expected, 0);
    const auto bilinear_error = error(expected_warp[0], 1);
    const auto cubic_error = error(expected_warp[1], 2);
    const auto* drawn = reinterpret_cast<const render::Vertex*>(
        reinterpret_cast<const std::byte*>(actual) + production_offset);
    double production_error = 0;
    for (std::size_t i = 0; i < frame.vertices.size(); ++i) {
        const auto& v = drawn[i];
        if (v.u != initial.u || v.v != initial.v || v.color != initial.color ||
            !std::isfinite(v.x) || !std::isfinite(v.y))
            return 20;
        const auto reference = i > 0 && i + 1 < frame.vertices.size() ? production_expected[i - 1] :
            Vector2{initial.x, initial.y};
        production_error = std::max({production_error, std::abs(v.x - reference.x), std::abs(v.y - reference.y)});
    }
    readback.Unmap();
    std::cout << "vertices " << expected.size() << " skin_max_absolute_error " << skin_error
              << " bilinear_max_absolute_error " << bilinear_error
              << " cubic_max_absolute_error " << cubic_error << " production_max_absolute_error " << production_error << '\n';
    return std::max({skin_error, bilinear_error, cubic_error, production_error}) <= 2e-5 ? 0 : 11;
}
