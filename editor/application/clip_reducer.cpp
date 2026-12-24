#include "clip_reducer.hpp"

#include <foundation/project_format.hpp>

#include <QMetaObject>

namespace foundation {

ClipReducer::ClipReducer() { pool_.setMaxThreadCount(1); }

ClipReducer::~ClipReducer() {
    cancel();
    pool_.waitForDone();
}

void ClipReducer::cancel() {
    if (cancelled_) *cancelled_ = true;
    cancelled_.reset();
}

void ClipReducer::start(const Project& project, AnimationDefinition clip, double limit, std::set<std::uint64_t> keys, Done done) {
    cancel();
    cancelled_ = std::make_shared<std::atomic_bool>(false);
    const auto report = [this, cancelled = cancelled_, done = std::move(done)](ProjectResult<ClipReduction> result) {
        QMetaObject::invokeMethod(&receiver_, [cancelled, done, result = std::move(result)]() mutable {
            if (!*cancelled) done(std::move(result));
        }, Qt::QueuedConnection);
    };
    if (const std::pair key{project.id(), project.revision()}; !snapshot_ || snapshot_key_ != key) {
        auto text = ProjectFormat::encode(project);
        if (!text) return report(std::unexpected(text.error()));
        snapshot_ = std::make_shared<const std::string>(std::move(*text));
        snapshot_key_ = key;
    }
    pool_.start([report, cancelled = cancelled_, text = snapshot_, clip = std::move(clip), limit, keys = std::move(keys)] {
        if (*cancelled) return;
        const auto copy = ProjectFormat::decode(*text);
        if (!copy) return report(std::unexpected(copy.error()));
        report(reduce_clip_keys(**copy, clip, limit,
            [&](const AnimationKey& key) { return keys.empty() || keys.contains(key.id); },
            [](const AnimationKey&) { return false; }, [&] { return cancelled->load(); }));
    });
}

} // namespace foundation
