#include "renderer/gpu_scene.hpp"
#include <algorithm>
#include <bit>
#include <chrono>

namespace foundation::render {
namespace {
constexpr auto code = R"(
struct View { center: vec2f, clip_scale: vec2f }
@group(0) @binding(0) var<uniform> camera: View;
@group(0) @binding(1) var image: texture_2d<f32>;
@group(0) @binding(2) var sampling: sampler;
struct Output {
  @builtin(position) position: vec4f,
  @location(0) uv: vec2f,
  @location(1) tint: vec4f,
  @location(2) secondary_tint: vec3f
}
@vertex fn vs(@location(0) position: vec2f, @location(1) uv: vec2f, @location(2) tint: vec4f, @location(3) secondary_tint: vec3f) -> Output {
  return Output(vec4f((position-camera.center)*camera.clip_scale,0,1),uv,tint,secondary_tint);
}
@fragment fn fs(input: Output) -> @location(0) vec4f {
  let image_color=textureSample(image,sampling,input.uv);
  let alpha=image_color.a*input.tint.a;
  let rgb = image_color.rgb * input.tint.rgb + max(vec3f(0), vec3f(image_color.a) - image_color.rgb) * input.secondary_tint;
  return vec4f(rgb * input.tint.a, alpha);
}
)";
std::vector<std::uint8_t> premultiply(const Image& image) {
    // Store sRGB-encoded premultiplied linear RGB so hardware filtering interpolates premultiplied values.
    static const auto table = [] {
        std::array<std::array<std::uint8_t, 256>, 256> values{};
        for (std::size_t encoded = 0; encoded < 256; ++encoded) {
            const double srgb = static_cast<double>(encoded) / 255;
            const auto linear = srgb <= 0.04045 ? srgb / 12.92 : std::pow((srgb + 0.055) / 1.055, 2.4);
            for (std::size_t alpha = 0; alpha < 256; ++alpha) {
                const auto value = linear * static_cast<double>(alpha) / 255;
                const auto output =
                    value <= 0.0031308 ? 12.92 * value : 1.055 * std::pow(value, 1 / 2.4) - 0.055;
                values[encoded][alpha] = static_cast<std::uint8_t>(std::lround(output * 255));
            }
        }
        return values;
    }();
    auto rgba = image.rgba;
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        const auto alpha = rgba[i + 3];
        for (std::size_t c = 0; c < 3; ++c)
            rgba[i + c] = table[rgba[i + c]][alpha];
    }
    return rgba;
}

wgpu::BlendState blend_state(Blend mode) {
    using enum wgpu::BlendFactor;
    wgpu::BlendState state{};
    state.color.srcFactor = mode == Blend::multiply ? Dst : One;
    state.color.dstFactor = mode == Blend::additive ? One
                            : mode == Blend::screen ? OneMinusSrc
                                                    : OneMinusSrcAlpha;
    state.alpha.srcFactor = One;
    state.alpha.dstFactor = OneMinusSrcAlpha;
    return state;
}
} // namespace
bool GpuScene::initialize(wgpu::Device device, wgpu::TextureFormat format) {
    device_ = std::move(device);
    queue_ = device_.GetQueue();
    wgpu::BufferDescriptor uniform{};
    uniform.label = "Viewport camera";
    uniform.size = 16;
    uniform.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    uniform_ = device_.CreateBuffer(&uniform);
    std::array<wgpu::BindGroupLayoutEntry, 3> bindings{};
    bindings[0].binding = 0;
    bindings[0].visibility = wgpu::ShaderStage::Vertex;
    bindings[0].buffer.type = wgpu::BufferBindingType::Uniform;
    bindings[1].binding = 1;
    bindings[1].visibility = wgpu::ShaderStage::Fragment;
    bindings[1].texture.sampleType = wgpu::TextureSampleType::Float;
    bindings[1].texture.viewDimension = wgpu::TextureViewDimension::e2D;
    bindings[2].binding = 2;
    bindings[2].visibility = wgpu::ShaderStage::Fragment;
    bindings[2].sampler.type = wgpu::SamplerBindingType::Filtering;
    wgpu::BindGroupLayoutDescriptor bind_layout{};
    bind_layout.label = "Camera and image";
    bind_layout.entryCount = bindings.size();
    bind_layout.entries = bindings.data();
    layout_ = device_.CreateBindGroupLayout(&bind_layout);
    wgpu::PipelineLayoutDescriptor pipeline_layout{};
    pipeline_layout.bindGroupLayoutCount = 1;
    pipeline_layout.bindGroupLayouts = &layout_;
    const auto pipeline_layout_handle = device_.CreatePipelineLayout(&pipeline_layout);
    wgpu::ShaderSourceWGSL source{};
    source.code = code;
    wgpu::ShaderModuleDescriptor shader_desc{};
    shader_desc.nextInChain = &source;
    shader_desc.label = "Textured 2D WGSL";
    const auto shader = device_.CreateShaderModule(&shader_desc);
    std::array<wgpu::VertexAttribute, 4> attributes{};
    attributes[0].format = wgpu::VertexFormat::Float32x2;
    attributes[1].format = wgpu::VertexFormat::Float32x2;
    attributes[1].offset = offsetof(Vertex, u);
    attributes[1].shaderLocation = 1;
    attributes[2].format = wgpu::VertexFormat::Float32x4;
    attributes[2].offset = offsetof(Vertex, color);
    attributes[2].shaderLocation = 2;
    wgpu::VertexBufferLayout vertex{};
    attributes[3].offset = offsetof(Vertex, secondary_tint);
    attributes[3].format = wgpu::VertexFormat::Float32x3;
    attributes[3].shaderLocation = 3;
    vertex.arrayStride = sizeof(Vertex);
    vertex.attributeCount = attributes.size();
    vertex.attributes = attributes.data();
    wgpu::ColorTargetState target{};
    target.format = format;
    wgpu::FragmentState fragment{};
    fragment.module = shader;
    fragment.entryPoint = "fs";
    fragment.targetCount = 1;
    fragment.targets = &target;
    wgpu::RenderPipelineDescriptor spec{};
    spec.label = "2D blend pipeline";
    spec.layout = pipeline_layout_handle;
    spec.vertex.module = shader;
    spec.vertex.entryPoint = "vs";
    spec.vertex.bufferCount = 1;
    spec.vertex.buffers = &vertex;
    spec.fragment = &fragment;
    wgpu::DepthStencilState stencil{};
    stencil.format = wgpu::TextureFormat::Stencil8;
    stencil.stencilWriteMask = 0;
    spec.depthStencil = &stencil;
    for (std::size_t i = 0; i < pipelines_.size(); ++i) {
        stencil.stencilFront.compare = stencil.stencilBack.compare = wgpu::CompareFunction::Always;
        const auto state = blend_state(static_cast<Blend>(i));
        target.blend = &state;
        pipelines_[i] = device_.CreateRenderPipeline(&spec);
        stencil.stencilFront.compare = stencil.stencilBack.compare = wgpu::CompareFunction::Equal;
        clipped_pipelines_[i] = device_.CreateRenderPipeline(&spec);
    }
    target.blend = nullptr;
    target.writeMask = wgpu::ColorWriteMask::None;
    stencil.stencilFront.compare = stencil.stencilBack.compare = wgpu::CompareFunction::Always;
    stencil.stencilFront.passOp = stencil.stencilBack.passOp = wgpu::StencilOperation::Replace;
    stencil.stencilWriteMask = 1;
    mask_pipeline_ = device_.CreateRenderPipeline(&spec);
    stats_.pipelines = pipelines_.size() + clipped_pipelines_.size() + 1;
    for (std::size_t i = 0; i < samplers_.size(); ++i) {
        wgpu::SamplerDescriptor sampler{};
        sampler.minFilter = sampler.magFilter = i == 0 ? wgpu::FilterMode::Nearest : wgpu::FilterMode::Linear;
        samplers_[i] = device_.CreateSampler(&sampler);
    }
    return texture(0, {});
}
bool GpuScene::texture(TextureKey key, std::shared_ptr<const Image> image) {
    if (const auto it = textures_.find(key); it != textures_.end() && it->second.source == image)
        return true;
    if (image && (!image->width || !image->height || image->width > 4096 || image->height > 4096 ||
                  image->rgba.size() != std::size_t{image->width} * image->height * 4))
        return false;
    constexpr std::array<std::uint8_t, 4> white_pixel{255, 255, 255, 255};
    const std::uint32_t w = image ? image->width : 1, h = image ? image->height : 1;
    wgpu::TextureDescriptor spec{};
    spec.label = "RGBA sRGB image";
    spec.size = {w, h, 1};
    spec.format = wgpu::TextureFormat::RGBA8UnormSrgb;
    spec.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
    const auto handle = device_.CreateTexture(&spec);
    wgpu::TexelCopyTextureInfo dest{};
    dest.texture = handle;
    wgpu::TexelCopyBufferLayout layout{};
    layout.bytesPerRow = w * 4;
    layout.rowsPerImage = h;
    const auto upload = image ? premultiply(*image) : std::vector<std::uint8_t>{};
    queue_.WriteTexture(&dest, image ? upload.data() : white_pixel.data(), std::size_t{w} * h * 4, &layout,
                        &spec.size);
    stats_.uploaded += std::size_t{w} * h * 4;
    const auto view = handle.CreateView();
    Texture result{std::move(image), {}};
    for (std::size_t i = 0; i < result.groups.size(); ++i) {
        std::array<wgpu::BindGroupEntry, 3> entries{};
        entries[0].buffer = uniform_;
        entries[0].size = 16;
        entries[1].binding = 1;
        entries[1].textureView = view;
        entries[2].binding = 2;
        entries[2].sampler = samplers_[i];
        wgpu::BindGroupDescriptor group{};
        group.label = "Viewport image binding";
        group.layout = layout_;
        group.entryCount = entries.size();
        group.entries = entries.data();
        result.groups[i] = device_.CreateBindGroup(&group);
    }
    textures_.insert_or_assign(key, std::move(result));
    return true;
}
bool GpuScene::reserve(wgpu::Buffer& buffer, std::size_t& capacity, std::size_t size, wgpu::BufferUsage usage,
                       const char* label) {
    if (size <= capacity)
        return true;
    constexpr std::size_t budget = 128U * 1024U * 1024U;
    if (size > budget)
        return false;
    capacity = std::bit_ceil(std::max(size, std::size_t{4096}));
    wgpu::BufferDescriptor spec{};
    spec.label = label;
    spec.size = capacity;
    spec.usage = usage | wgpu::BufferUsage::CopyDst;
    buffer = device_.CreateBuffer(&spec);
    return static_cast<bool>(buffer);
}
bool GpuScene::prepare(const wgpu::CommandEncoder& encoder, const Geometry& geometry,
                       const wgpu::PassTimestampWrites* timing, bool gpu_deformation) {
    stats_.draws = stats_.uploaded = stats_.skinned_vertices = 0;
    stats_.cpu_ms = stats_.deformation_cpu_ms = 0;
    stats_.vertices = geometry.vertices.size();
    stats_.triangles = geometry.indices.size() / 3;
    ++stats_.frames;
    if (geometry.indices.empty())
        return true;
    const auto vb = geometry.vertices.size() * sizeof(Vertex);
    const auto ib = geometry.indices.size() * sizeof(std::uint32_t);
    if (!reserve(vertices_, vertex_capacity_, vb, wgpu::BufferUsage::Vertex | wgpu::BufferUsage::Storage,
                 "2D vertices") || !reserve(indices_, index_capacity_, ib, wgpu::BufferUsage::Index, "2D indices"))
        return false;
    queue_.WriteBuffer(vertices_, 0, geometry.vertices.data(), vb);
    stats_.uploaded += vb;
    if (gpu_deformation && !geometry.skin_ranges.empty()) {
        const auto start = std::chrono::steady_clock::now();
        if (!skinning_)
            skinning_.emplace(device_);
        stats_.skinned_vertices = skinning_->encode(encoder, geometry, vertices_, timing);
        stats_.uploaded += skinning_->uploaded();
        stats_.deformation_cpu_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
    return true;
}
bool GpuScene::encode(const wgpu::RenderPassEncoder& pass, const Geometry& geometry, const Camera& camera,
                      const Images& images) {
    const auto start = std::chrono::steady_clock::now();
    std::erase_if(textures_, [&](const auto& entry) { return entry.first != 0 && !images.contains(entry.first); });
    if (geometry.indices.empty())
        return true;
    const auto ib = geometry.indices.size() * sizeof(std::uint32_t);
    if (previous_indices_ != geometry.indices) {
        queue_.WriteBuffer(indices_, 0, geometry.indices.data(), ib);
        previous_indices_ = geometry.indices;
        stats_.uploaded += ib;
    }
    const std::array<float, 4> uniform{static_cast<float>(camera.center.x),
                                       static_cast<float>(camera.center.y),
                                       static_cast<float>((camera.flipped_x ? -2 : 2) * camera.zoom / camera.viewport.x),
                                       static_cast<float>(2 * camera.zoom / camera.viewport.y)};
    queue_.WriteBuffer(uniform_, 0, uniform.data(), sizeof(uniform));
    stats_.uploaded += sizeof(uniform);
    pass.SetVertexBuffer(0, vertices_);
    pass.SetIndexBuffer(indices_, wgpu::IndexFormat::Uint32);
    const Batch* last = nullptr;
    TextureKey bound_key = 0;
    ClipRange active;
    for (const auto& batch : geometry.batches) {
        if (active != batch.clip) {
            pass.SetPipeline(mask_pipeline_);
            pass.SetBindGroup(0, textures_.at(0).groups[0]);
            if (active.count) {
                pass.SetStencilReference(0);
                pass.DrawIndexed(active.count, 1, active.first);
            }
            active = batch.clip;
            if (active.count) {
                pass.SetStencilReference(1);
                pass.DrawIndexed(active.count, 1, active.first);
                pass.SetStencilReference(active.inverse ? 0 : 1);
            }
            last = nullptr;
        }
        const auto found = images.find(batch.texture);
        const auto key = found == images.end() || !texture(found->first, found->second) ? 0 : found->first;
        if (!last || last->blend != batch.blend)
            pass.SetPipeline((active.count ? clipped_pipelines_ : pipelines_)[static_cast<unsigned>(batch.blend)]);
        if (!last || key != bound_key || last->filter != batch.filter)
            pass.SetBindGroup(0, textures_.at(key).groups[static_cast<unsigned>(batch.filter)]);
        pass.DrawIndexed(batch.count, 1, batch.first);
        ++stats_.draws;
        last = &batch;
        bound_key = key;
    }
    stats_.textures = textures_.size();
    stats_.bytes = vertex_capacity_ + index_capacity_ + 16 + (skinning_ ? skinning_->bytes() : 0);
    for (const auto& [key, entry] : textures_) {
        static_cast<void>(key);
        stats_.bytes += entry.source ? entry.source->rgba.size() : 4;
    }
    stats_.cpu_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return true;
}
} // namespace foundation::render
