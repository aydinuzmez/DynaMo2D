#pragma once

#include <foundation/animation.hpp>

#include <QObject>
#include <QThreadPool>
#include <atomic>
#include <functional>
#include <memory>
#include <set>
#include <string>

namespace foundation {

/// Thins out the keys of a clip beside the editor, because a clip with a key on every frame can take seconds.
/// It works on a copy of the project. Only the latest request reports a result.
class ClipReducer final {
  public:
    using Done = std::function<void(ProjectResult<ClipReduction>)>;

    ClipReducer();
    ~ClipReducer();
    ClipReducer(const ClipReducer&) = delete;
    ClipReducer& operator=(const ClipReducer&) = delete;
    /// Ends earlier work and starts again. Empty `keys` stands for every key. `done` runs later on the calling thread.
    void start(const Project& project, AnimationDefinition clip, double limit, std::set<std::uint64_t> keys, Done done);
    /// Drops the work. Its result is not reported.
    void cancel();

  private:
    QObject receiver_;
    QThreadPool pool_;
    std::shared_ptr<std::atomic_bool> cancelled_;
    /// The project as text, kept while its revision stays.
    std::shared_ptr<const std::string> snapshot_;
    std::pair<DocumentId, Revision> snapshot_key_{};
};

} // namespace foundation
