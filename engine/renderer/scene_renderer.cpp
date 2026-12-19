#include "renderer/scene_renderer.hpp"
#include <chrono>
#include <cmath>
#include <algorithm>

#include <cstring>
#include <iostream>
#include <limits>
#include <string_view>
#include <utility>

namespace foundation {
namespace {

void report_error(std::string_view stage, std::string_view message) {
    std::cerr << "level=error event=gpu." << stage << " message=\"" << message << "\"\n";
}

} // namespace

struct SceneRenderer::Initialization {
    wgpu::Adapter adapter;
    wgpu::Device device;
    bool failed = false;
    bool lost = false;
    bool capture_inflight = false;
    bool query_inflight = false;
    Capture capture;
    std::uint64_t capture_trace_id{};
    std::chrono::steady_clock::time_point capture_started{};
    wgpu::Buffer capture_buffer, query_buffer;
    std::optional<double> gpu_ms, deformation_gpu_ms;
    bool device_requested = false;
};

SceneRenderer::SceneRenderer(const wgpu::SurfaceDescriptor& descriptor, wgpu::BackendType backend,
                             bool test_device_failure)
    : SceneRenderer(&descriptor, backend, test_device_failure) {}

SceneRenderer::SceneRenderer(wgpu::BackendType backend)
    : SceneRenderer(nullptr, backend, false) {}

SceneRenderer::SceneRenderer(const wgpu::SurfaceDescriptor* descriptor, wgpu::BackendType backend,
                             bool test_device_failure)
    : initialization_(std::make_shared<Initialization>()), instance_(wgpu::CreateInstance()),
      test_device_failure_(test_device_failure) {
    if (!instance_) {
        report_error("instance", "Could not create Dawn instance");
        initialization_->failed = true;
        return;
    }
    if (descriptor) surface_ = instance_.CreateSurface(descriptor);
    if (descriptor && !surface_) {
        report_error("surface", "Could not create native presentation surface");
        initialization_->failed = true;
        return;
    }
    wgpu::RequestAdapterOptions options{};
    options.backendType = backend;
    options.compatibleSurface = surface_;
    const std::weak_ptr<Initialization> state = initialization_;
    instance_.RequestAdapter(
        &options, wgpu::CallbackMode::AllowProcessEvents,
        [state, backend](wgpu::RequestAdapterStatus status, wgpu::Adapter adapter, wgpu::StringView message) {
            const auto init = state.lock();
            if (!init) {
                return;
            }
            if (status != wgpu::RequestAdapterStatus::Success) {
                report_error("adapter", message);
                init->failed = true;
                return;
            }
            wgpu::AdapterInfo info;
            if (adapter.GetInfo(&info) != wgpu::Status::Success || info.backendType != backend ||
                info.adapterType == wgpu::AdapterType::CPU) {
                report_error("adapter", "Could not verify a hardware adapter for the requested backend");
                init->failed = true;
                return;
            }
            std::clog << "level=info event=gpu.adapter backend="
                      << (backend == wgpu::BackendType::Metal ? "Metal" : "Direct3D12") << " device=\""
                      << std::string_view(info.device) << "\" description=\""
                      << std::string_view(info.description) << "\"\n";
            init->adapter = std::move(adapter);
        });
}

SceneRenderer::~SceneRenderer() {
    if (initialization_->capture_trace_id && capture_pending())
        std::clog << "Capture owner destroyed " << initialization_->capture_trace_id
                  << " inflight=" << initialization_->capture_inflight << '\n';
    initialization_.reset();
    if (width_ != 0) {
        surface_.Unconfigure();
    }
}

bool SceneRenderer::request_pipeline() {
    if (!surface_) {
        format_ = view_format_ = wgpu::TextureFormat::RGBA8UnormSrgb;
        return scene_.initialize(device_, view_format_);
    }
    wgpu::SurfaceCapabilities capabilities;
    if (surface_.GetCapabilities(initialization_->adapter, &capabilities) != wgpu::Status::Success ||
        capabilities.formatCount == 0) {
        report_error("capabilities", "Surface has no supported texture format");
        return false;
    }
    copy_source_ = (capabilities.usages & wgpu::TextureUsage::CopySrc) != wgpu::TextureUsage::None;
    format_ = capabilities.formats[0];
    for (std::size_t i = 0; i < capabilities.formatCount; ++i) {
        const auto candidate = capabilities.formats[i];
        if (candidate == wgpu::TextureFormat::BGRA8UnormSrgb ||
            candidate == wgpu::TextureFormat::RGBA8UnormSrgb) {
            format_ = candidate;
            break;
        }
    }
    view_format_ = format_;
    if (format_ == wgpu::TextureFormat::BGRA8Unorm)
        view_format_ = wgpu::TextureFormat::BGRA8UnormSrgb;
    if (format_ == wgpu::TextureFormat::RGBA8Unorm)
        view_format_ = wgpu::TextureFormat::RGBA8UnormSrgb;
    if (view_format_ != wgpu::TextureFormat::BGRA8UnormSrgb &&
        view_format_ != wgpu::TextureFormat::RGBA8UnormSrgb) {
        report_error("format", "No supported sRGB presentation view");
        return false;
    }
    return scene_.initialize(device_, view_format_);
}

bool SceneRenderer::render_offscreen(std::uint32_t width, std::uint32_t height,
                                    const render::Geometry& geometry, const render::Camera& camera,
                                    const render::Images& images, wgpu::Color background, Capture callback) {
    if (!ready_ || !callback || capture_pending() || initialization_->failed || initialization_->lost ||
        width == 0 || height == 0 || width > 4096 || height > 4096)
        return false;
    wgpu::TextureDescriptor texture_spec{};
    texture_spec.size = {width, height, 1};
    texture_spec.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
    texture_spec.format = view_format_;
    auto texture = device_.CreateTexture(&texture_spec);
    texture_spec.usage = wgpu::TextureUsage::RenderAttachment;
    texture_spec.format = wgpu::TextureFormat::Stencil8;
    auto stencil_texture = device_.CreateTexture(&texture_spec);
    auto encoder = device_.CreateCommandEncoder();
    if (!scene_.prepare(encoder, geometry, nullptr, gpu_deformation_)) return false;
    wgpu::RenderPassColorAttachment color{};
    color.view = texture.CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = background;
    wgpu::RenderPassDepthStencilAttachment stencil{};
    stencil.view = stencil_texture.CreateView();
    stencil.stencilLoadOp = wgpu::LoadOp::Clear;
    stencil.stencilStoreOp = wgpu::StoreOp::Discard;
    wgpu::RenderPassDescriptor pass_description{};
    pass_description.colorAttachmentCount = 1;
    pass_description.colorAttachments = &color;
    pass_description.depthStencilAttachment = &stencil;
    auto pass = encoder.BeginRenderPass(&pass_description);
    const auto encoded = scene_.encode(pass, geometry, camera, images);
    pass.End();
    if (!encoded) return false;

    const auto stride = (width * 4 + 255) & ~255U;
    const auto size = std::size_t{stride} * height;
    wgpu::BufferDescriptor buffer_spec{};
    buffer_spec.size = size;
    buffer_spec.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
    auto buffer = device_.CreateBuffer(&buffer_spec);
    wgpu::TexelCopyTextureInfo source{};
    source.texture = texture;
    wgpu::TexelCopyBufferInfo destination{};
    destination.buffer = buffer;
    destination.layout.bytesPerRow = stride;
    destination.layout.rowsPerImage = height;
    const wgpu::Extent3D extent{width, height, 1};
    encoder.CopyTextureToBuffer(&source, &destination, &extent);
    const auto commands = encoder.Finish();
    device_.GetQueue().Submit(1, &commands);

    initialization_->capture_inflight = true;
    const std::weak_ptr<Initialization> weak = initialization_;
    const bool bgra = view_format_ == wgpu::TextureFormat::BGRA8UnormSrgb;
    buffer.MapAsync(wgpu::MapMode::Read, 0, size, wgpu::CallbackMode::AllowProcessEvents,
        [weak, buffer, width, height, stride, size, bgra, callback = std::move(callback)](
            wgpu::MapAsyncStatus status, wgpu::StringView) {
            const auto state = weak.lock();
            if (!state) return;
            render::Image image{};
            if (status == wgpu::MapAsyncStatus::Success) {
                const auto* bytes = static_cast<const std::uint8_t*>(buffer.GetConstMappedRange(0, size));
                if (bytes) {
                    image.width = width;
                    image.height = height;
                    image.rgba.resize(std::size_t{width} * height * 4);
                    for (std::size_t row = 0; row < height; ++row)
                        std::memcpy(image.rgba.data() + row * width * 4, bytes + row * stride, std::size_t{width} * 4);
                    for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
                        auto* pixel = image.rgba.data() + i;
                        if (bgra) std::swap(pixel[0], pixel[2]);
                        if (pixel[3] == 255) continue;
                        for (std::size_t channel = 0; channel < 3; ++channel) {
                            const auto srgb = static_cast<double>(pixel[channel]) / 255;
                            const auto linear = srgb <= 0.04045 ? srgb / 12.92 :
                                std::pow((srgb + 0.055) / 1.055, 2.4);
                            const auto straight = pixel[3] ? std::min(1.0, linear * 255 / pixel[3]) : 0.0;
                            const auto encoded_channel = straight <= 0.0031308 ? straight * 12.92 :
                                1.055 * std::pow(straight, 1 / 2.4) - 0.055;
                            pixel[channel] = static_cast<std::uint8_t>(std::lround(encoded_channel * 255));
                        }
                    }
                }
                buffer.Unmap();
            }
            state->capture_inflight = false;
            callback(std::move(image));
        });
    return true;
}

void SceneRenderer::capture(Capture callback, std::uint64_t trace_id) {
    initialization_->capture = std::move(callback);
    initialization_->capture_trace_id = trace_id;
    if (trace_id) initialization_->capture_started = std::chrono::steady_clock::now();
}
bool SceneRenderer::capture_pending() const noexcept {
    return initialization_->capture || initialization_->capture_inflight;
}
std::optional<std::vector<Vector2>> SceneRenderer::verify_skin_positions(const render::Item& item) {
    if (!ready_ || !gpu_deformation_) return {};
    render::Geometry geometry;
    geometry.append(std::span(&item, 1));
    if (geometry.skin_ranges.size() != 1 || geometry.vertices.empty()) return {};
    wgpu::BufferDescriptor descriptor{};
    descriptor.size = geometry.vertices.size() * sizeof(render::Vertex);
    descriptor.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::Storage |
        wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::CopySrc;
    const auto draw = device_.CreateBuffer(&descriptor);
    descriptor.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
    const auto readback = device_.CreateBuffer(&descriptor);
    const auto queue = device_.GetQueue();
    queue.WriteBuffer(draw, 0, geometry.vertices.data(), descriptor.size);
    const auto encoder = device_.CreateCommandEncoder();
    render::ViewportSkinning skinning(device_);
    if (skinning.encode(encoder, geometry, draw) != geometry.vertices.size()) return {};
    encoder.CopyBufferToBuffer(draw, 0, readback, 0, descriptor.size);
    const auto commands = encoder.Finish();
    queue.Submit(1, &commands);
    auto status = std::make_shared<std::optional<bool>>();
    readback.MapAsync(wgpu::MapMode::Read, 0, descriptor.size, wgpu::CallbackMode::AllowProcessEvents,
        [status](wgpu::MapAsyncStatus result, wgpu::StringView) {
            *status = result == wgpu::MapAsyncStatus::Success;
        });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while (!status->has_value() && std::chrono::steady_clock::now() < deadline)
        instance_.ProcessEvents();
    if (!status->value_or(false)) return {};
    const auto* mapped = static_cast<const render::Vertex*>(readback.GetConstMappedRange(0, descriptor.size));
    if (!mapped) return {};
    std::vector<Vector2> result;
    result.reserve(geometry.vertices.size());
    for (std::size_t i = 0; i < geometry.vertices.size(); ++i)
        result.push_back({mapped[i].x, mapped[i].y});
    readback.Unmap();
    return result;
}

bool SceneRenderer::poll_capture() {
    if (initialization_->capture_inflight)
        instance_.ProcessEvents();
    return initialization_->capture_inflight;
}
std::optional<double> SceneRenderer::gpu_ms() const noexcept { return initialization_->gpu_ms; }

void SceneRenderer::configure(std::uint32_t width, std::uint32_t height) {
    wgpu::SurfaceConfiguration configuration{};
    configuration.device = device_;
    if (copy_source_)
        configuration.usage |= wgpu::TextureUsage::CopySrc;
    configuration.format = format_;
    if (view_format_ != format_) {
        configuration.viewFormatCount = 1;
        configuration.viewFormats = &view_format_;
    }
    configuration.width = width;
    configuration.height = height;
    configuration.presentMode = wgpu::PresentMode::Fifo;
    surface_.Configure(&configuration);
    width_ = width;
    height_ = height;
    reconfigure_ = false;
}

std::optional<double> SceneRenderer::deformation_gpu_ms() const noexcept {
    return initialization_->deformation_gpu_ms;
}

FrameResult SceneRenderer::draw(std::uint32_t width, std::uint32_t height, const render::Geometry& geometry,
                                const render::Camera& camera, const render::Images& images,
                                wgpu::Color background, const std::shared_ptr<ResizeTiming>& resize_timing) {
    if (initialization_->failed) {
        return FrameResult::failed;
    }
    initialization_->gpu_ms.reset();
    initialization_->deformation_gpu_ms.reset();
    instance_.ProcessEvents();
    // A rejected device request can also raise device loss. It is still an initialization failure.
    if (initialization_->failed)
        return FrameResult::failed;
    if (initialization_->lost && (device_ || initialization_->device))
        return FrameResult::lost;
    if (initialization_->adapter && !initialization_->device_requested) {
        initialization_->device_requested = true;
        wgpu::DeviceDescriptor description{};
        wgpu::Limits test_limits{};
        if (test_device_failure_) {
            test_limits.maxTextureDimension2D = std::numeric_limits<std::uint32_t>::max() - 1;
            description.requiredLimits = &test_limits;
        }
        const std::weak_ptr<Initialization> state = initialization_;
        const auto timing = wgpu::FeatureName::TimestampQuery;
        if (profiling_ && initialization_->adapter.HasFeature(timing)) {
            description.requiredFeatureCount = 1;
            description.requiredFeatures = &timing;
        }
        description.SetDeviceLostCallback(
            wgpu::CallbackMode::AllowProcessEvents,
            [state](const wgpu::Device&, wgpu::DeviceLostReason, wgpu::StringView message) {
                if (const auto init = state.lock()) {
                    report_error("device_lost", message);
                    init->lost = true;
                }
            });
        description.SetUncapturedErrorCallback(
            [](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView message) {
                report_error("validation", message);
            });
        initialization_->adapter.RequestDevice(
            &description, wgpu::CallbackMode::AllowProcessEvents,
            [state](wgpu::RequestDeviceStatus status, wgpu::Device device, wgpu::StringView message) {
                if (const auto init = state.lock()) {
                    if (status == wgpu::RequestDeviceStatus::Success) {
                        init->device = std::move(device);
                    } else {
                        report_error("device", message);
                        init->failed = true;
                    }
                }
            });
    }
    if (!device_ && initialization_->device) {
        device_ = std::move(initialization_->device);
        if (!(ready_ = request_pipeline())) {
            return FrameResult::failed;
        }
    }
    if (!ready_ || !surface_ || width == 0 || height == 0) {
        return FrameResult::waiting;
    }
    const bool measure_resize = resize_timing && !resize_timing->submitted;
    if (reconfigure_ || width != width_ || height != height_) {
        const auto resize_start = measure_resize ? std::chrono::steady_clock::now() :
                                                  std::chrono::steady_clock::time_point{};
        configure(width, height);
        wgpu::TextureDescriptor stencil_spec{};
        stencil_spec.size = {width, height, 1};
        stencil_spec.usage = wgpu::TextureUsage::RenderAttachment;
        stencil_spec.format = wgpu::TextureFormat::Stencil8;
        stencil_ = device_.CreateTexture(&stencil_spec);
        if (measure_resize)
            resize_timing->surface_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - resize_start).count();
    }

    wgpu::SurfaceTexture frame{};
    surface_.GetCurrentTexture(&frame);
    if (frame.status == wgpu::SurfaceGetCurrentTextureStatus::Outdated) {
        reconfigure_ = true;
        return FrameResult::waiting;
    }
    if (frame.status == wgpu::SurfaceGetCurrentTextureStatus::Timeout) {
        return FrameResult::waiting;
    }
    if (frame.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
        frame.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) {
        report_error("acquire", "Could not acquire a presentation texture");
        return FrameResult::failed;
    }

    if (profiling_ && !queries_ && device_.HasFeature(wgpu::FeatureName::TimestampQuery)) {
        wgpu::QuerySetDescriptor spec{};
        spec.type = wgpu::QueryType::Timestamp;
        spec.count = 4;
        queries_ = device_.CreateQuerySet(&spec);
        wgpu::BufferDescriptor buffer{};
        buffer.size = 32;
        buffer.usage = wgpu::BufferUsage::QueryResolve | wgpu::BufferUsage::CopySrc;
        query_result_ = device_.CreateBuffer(&buffer);
        buffer.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
        initialization_->query_buffer = device_.CreateBuffer(&buffer);
    }
    wgpu::RenderPassColorAttachment color{};
    wgpu::TextureViewDescriptor presentation{};
    presentation.format = view_format_;
    color.view = frame.texture.CreateView(&presentation);
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = background;
    wgpu::RenderPassDescriptor description{};
    description.colorAttachmentCount = 1;
    description.colorAttachments = &color;
    wgpu::RenderPassDepthStencilAttachment stencil{};
    stencil.view = stencil_.CreateView();
    stencil.stencilLoadOp = wgpu::LoadOp::Clear;
    stencil.stencilStoreOp = wgpu::StoreOp::Discard;
    description.depthStencilAttachment = &stencil;

    const bool sample = queries_ && !initialization_->query_inflight;
    wgpu::PassTimestampWrites timing{};
    if (sample) {
        timing.querySet = queries_;
        timing.beginningOfPassWriteIndex = 0;
        timing.endOfPassWriteIndex = 1;
        description.timestampWrites = &timing;
    }
    auto encoder = device_.CreateCommandEncoder();
    auto deformation_timing = timing;
    deformation_timing.beginningOfPassWriteIndex = 2;
    deformation_timing.endOfPassWriteIndex = 3;
    if (!scene_.prepare(encoder, geometry, sample ? &deformation_timing : nullptr, gpu_deformation_)) {
        report_error("budget", "Geometry exceeds buffer capacity");
        return FrameResult::failed;
    }
    const bool sample_deformation = sample && scene_.stats().skinned_vertices > 0;
    const std::uint32_t timestamp_count = sample_deformation ? 4 : 2;
    const auto timestamp_bytes = timestamp_count * sizeof(std::uint64_t);
    auto pass = encoder.BeginRenderPass(&description);
    if (!scene_.encode(pass, geometry, camera, images)) {
        pass.End();
        report_error("budget", "Geometry exceeds buffer capacity");
        return FrameResult::failed;
    }
    pass.End();
    if (sample) {
        encoder.ResolveQuerySet(queries_, 0, timestamp_count, query_result_, 0);
        encoder.CopyBufferToBuffer(query_result_, 0, initialization_->query_buffer, 0, timestamp_bytes);
    }
    if (initialization_->capture && !copy_source_) {
        auto callback = std::exchange(initialization_->capture, {});
        callback({});
    }
    const bool grab = initialization_->capture && !initialization_->capture_inflight;
    const auto stride = (width * 4 + 255) & ~255U;
    if (grab) {
        wgpu::BufferDescriptor spec{};
        spec.label = "Presented frame capture";
        spec.size = std::uint64_t{stride} * height;
        spec.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
        initialization_->capture_buffer = device_.CreateBuffer(&spec);
        wgpu::TexelCopyTextureInfo src{};
        src.texture = frame.texture;
        wgpu::TexelCopyBufferInfo dst{};
        dst.buffer = initialization_->capture_buffer;
        dst.layout.bytesPerRow = stride;
        dst.layout.rowsPerImage = height;
        const wgpu::Extent3D size{width, height, 1};
        encoder.CopyTextureToBuffer(&src, &dst, &size);
    }
    const auto commands = encoder.Finish();
    const auto submit_start =
        profiling_ || measure_resize ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const auto queue = device_.GetQueue();
    queue.Submit(1, &commands);
    if (measure_resize) {
        resize_timing->submitted = true;
        queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowProcessEvents,
            [resize_timing, submit_start](wgpu::QueueWorkDoneStatus status, wgpu::StringView) {
                if (status != wgpu::QueueWorkDoneStatus::Success) {
                    resize_timing->failed = true;
                    return;
                }
                resize_timing->completion_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - submit_start).count();
            });
    }
    if (profiling_)
        submit_ms_ =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submit_start)
                .count();
    const std::weak_ptr<Initialization> weak = initialization_;
    if (sample) {
        initialization_->query_inflight = true;
        initialization_->query_buffer.MapAsync(
            wgpu::MapMode::Read, 0, timestamp_bytes, wgpu::CallbackMode::AllowProcessEvents,
            [weak, timestamp_bytes, sample_deformation](wgpu::MapAsyncStatus status, wgpu::StringView) {
                if (const auto state = weak.lock()) {
                    if (status == wgpu::MapAsyncStatus::Success) {
                        std::array<std::uint64_t, 4> stamps{};
                        if (const auto* mapped = state->query_buffer.GetConstMappedRange(0, timestamp_bytes)) {
                            std::memcpy(stamps.data(), mapped, timestamp_bytes);
                            if (stamps[1] >= stamps[0])
                                state->gpu_ms = static_cast<double>(stamps[1] - stamps[0]) / 1e6;
                            if (sample_deformation && stamps[3] >= stamps[2])
                                state->deformation_gpu_ms = static_cast<double>(stamps[3] - stamps[2]) / 1e6;
                        }
                        state->query_buffer.Unmap();
                    }
                    state->query_inflight = false;
                }
            });
    }
    if (grab) {
        initialization_->capture_inflight = true;
        const auto trace_id = initialization_->capture_trace_id;
        const auto started = initialization_->capture_started;
        if (trace_id)
            std::clog << "Capture submitted " << trace_id << " drawable=" << static_cast<unsigned>(frame.status)
                      << " width=" << width << " height=" << height << " stride=" << stride
                      << " elapsed_ms=" << std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - started).count() << '\n';
        const bool bgra =
            format_ == wgpu::TextureFormat::BGRA8Unorm || format_ == wgpu::TextureFormat::BGRA8UnormSrgb;
        initialization_->capture_buffer.MapAsync(
            wgpu::MapMode::Read, 0, std::size_t{stride} * height, wgpu::CallbackMode::AllowProcessEvents,
            [weak, width, height, stride, bgra, trace_id, started](wgpu::MapAsyncStatus status, wgpu::StringView) {
                if (trace_id)
                    std::clog << "Capture map callback " << trace_id << " status=" << static_cast<unsigned>(status)
                              << " owner_alive=" << !weak.expired() << " elapsed_ms="
                              << std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - started).count() << '\n';
                if (const auto state = weak.lock()) {
                    render::Image image{};
                    if (status == wgpu::MapAsyncStatus::Success) {
                        const auto mapped_size = std::size_t{stride} * height;
                        const auto* bytes = static_cast<const std::uint8_t*>(
                            state->capture_buffer.GetConstMappedRange(0, mapped_size));
                        if (trace_id)
                            std::clog << "Capture range " << trace_id << " bytes=" << mapped_size
                                      << " valid=" << (bytes != nullptr) << '\n';
                        if (bytes) {
                            image.width = width;
                            image.height = height;
                            image.rgba.resize(std::size_t{width} * height * 4);
                            for (std::size_t y = 0; y < height; ++y)
                                std::memcpy(image.rgba.data() + y * width * 4, bytes + y * stride,
                                            std::size_t{width} * 4);
                            if (bgra)
                                for (std::size_t i = 0; i < image.rgba.size(); i += 4)
                                    std::swap(image.rgba[i], image.rgba[i + 2]);
                        }
                        state->capture_buffer.Unmap();
                    }
                    state->capture_buffer = nullptr;
                    state->capture_inflight = false;
                    auto callback = std::exchange(state->capture, {});
                    if (callback)
                        callback(std::move(image));
                }
            });
    }
    if (surface_.Present() != wgpu::Status::Success) {
        report_error("present", "Surface presentation failed");
        return FrameResult::failed;
    }
    if (frame.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) {
        // The next redraw reconfigures after the acquired texture and view have been released.
        reconfigure_ = true;
    }
    return FrameResult::presented;
}

} // namespace foundation
