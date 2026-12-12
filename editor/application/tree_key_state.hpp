#pragma once

#include "foundation/animation.hpp"

namespace foundation {

// A read-only index over authored keys in one validated clip.
class TreeKeyState {
  public:
    using Channels = std::vector<AnimationChannel>;
    using Rows = std::map<ObjectId, Channels>;

    void assign(const AnimationDefinition* clip) {
        authored_.clear();
        ticks_.clear();
        if (!clip) return;
        for (const auto& track : clip->tracks) {
            if (track.keys.empty()) continue;
            authored_[track.target].push_back(track.channel);
            for (const auto& key : track.keys)
                ticks_[key.time][track.target].push_back(track.channel);
        }
    }

    [[nodiscard]] const Rows& authored() const noexcept { return authored_; }
    [[nodiscard]] const Rows& at(AnimationTick tick) const {
        const auto found = ticks_.find(tick);
        static const Rows empty;
        return found == ticks_.end() ? empty : found->second;
    }

  private:
    Rows authored_;
    std::map<AnimationTick, Rows> ticks_;
};

} // namespace foundation
