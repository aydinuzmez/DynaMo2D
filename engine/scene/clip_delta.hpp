#pragma once

#include "foundation/project.hpp"

#include <algorithm>
#include <ranges>
#include <set>
#include <utility>
#include <vector>

namespace foundation::project_detail {

/// One changed range of a list. Everything around it is the same on both sides.
template <typename T>
struct Splice {
    std::size_t at = 0;
    std::vector<T> before, after;

    Splice() = default;
    Splice(const std::vector<T>& from, const std::vector<T>& to) {
        const auto shorter = std::min(from.size(), to.size());
        while (at < shorter && from[at] == to[at]) ++at;
        std::size_t tail = 0;
        while (tail < shorter - at && from[from.size() - tail - 1] == to[to.size() - tail - 1]) ++tail;
        const auto start = static_cast<std::ptrdiff_t>(at), end = static_cast<std::ptrdiff_t>(tail);
        before.assign(from.begin() + start, from.end() - end);
        after.assign(to.begin() + start, to.end() - end);
    }

    /// The other side of `current`, which is the `after` side when `reverse` is set.
    [[nodiscard]] std::vector<T> apply(const std::vector<T>& current, bool reverse) const {
        const auto& old = reverse ? after : before;
        const auto& next = reverse ? before : after;
        const auto start = static_cast<std::ptrdiff_t>(at), end = start + static_cast<std::ptrdiff_t>(old.size());
        std::vector<T> result;
        result.reserve(current.size() - old.size() + next.size());
        result.insert(result.end(), current.begin(), current.begin() + start);
        result.insert(result.end(), next.begin(), next.end());
        result.insert(result.end(), current.begin() + end, current.end());
        return result;
    }
};

/// What an edit changed in one clip. The history keeps this in place of the whole clip before and after the edit.
struct ClipDelta {
    struct Keys {
        /// Place among the tracks that both sides have.
        std::size_t track;
        Splice<AnimationKey> keys;
    };
    struct Track {
        /// Place in the whole list of the side that has the track.
        std::size_t at;
        AnimationTrack value;
    };

    /// Both sides without tracks and events.
    ObjectRecord before, after;
    std::vector<Keys> changed;
    std::vector<Track> removed, added;
    Splice<AnimationEvent> events;

    /// Both records must hold a clip.
    ClipDelta(const ObjectRecord& from, const ObjectRecord& to)
        : before(header(from)), after(header(to)), events(clip(from).events, clip(to).events) {
        const auto& old = clip(from).tracks;
        const auto& next = clip(to).tracks;
        const auto old_names = names(old), new_names = names(next);
        std::vector<std::size_t> old_shared, new_shared;
        for (std::size_t i = 0; i < old.size(); ++i)
            if (new_names.contains(name(old[i]))) old_shared.push_back(i);
        for (std::size_t i = 0; i < next.size(); ++i)
            if (old_names.contains(name(next[i]))) new_shared.push_back(i);
        // Reordered or repeated tracks have no clear match. Every track then counts as replaced.
        if (old_names.size() != old.size() || new_names.size() != next.size() ||
            !std::ranges::equal(old_shared, new_shared, {}, [&](auto i) { return name(old[i]); },
                                [&](auto i) { return name(next[i]); })) {
            old_shared.clear();
            new_shared.clear();
        }
        for (std::size_t i = 0; i < old_shared.size(); ++i) {
            const auto& was = old[old_shared[i]].keys;
            const auto& is = next[new_shared[i]].keys;
            if (was != is) changed.push_back({i, {was, is}});
        }
        only_here(old, old_shared, removed);
        only_here(next, new_shared, added);
    }

    /// The other side of `current`, which is the `after` side when `reverse` is set.
    [[nodiscard]] ObjectRecord apply(const ObjectRecord& current, bool reverse) const {
        const auto& gone = reverse ? added : removed;
        const auto& back = reverse ? removed : added;
        const auto& tracks = clip(current).tracks;
        auto result = reverse ? before : after;
        auto& target = std::get<AnimationDefinition>(result.rig);
        target.events = events.apply(clip(current).events, reverse);
        target.tracks.reserve(tracks.size() - gone.size() + back.size());
        auto skip = gone.begin();
        auto insert = back.begin();
        auto edit = changed.begin();
        const auto insert_ready = [&] {
            for (; insert != back.end() && insert->at == target.tracks.size(); ++insert)
                target.tracks.push_back(insert->value);
        };
        std::size_t shared = 0;
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            if (skip != gone.end() && skip->at == i) {
                ++skip;
                continue;
            }
            insert_ready();
            if (edit != changed.end() && edit->track == shared) {
                target.tracks.push_back({tracks[i].target, tracks[i].channel, edit->keys.apply(tracks[i].keys, reverse)});
                ++edit;
            } else {
                target.tracks.push_back(tracks[i]);
            }
            ++shared;
        }
        insert_ready();
        return result;
    }

  private:
    using Name = std::pair<ObjectId, AnimationChannel>;
    static Name name(const AnimationTrack& track) { return {track.target, track.channel}; }
    static const AnimationDefinition& clip(const ObjectRecord& record) { return std::get<AnimationDefinition>(record.rig); }
    static std::set<Name> names(const std::vector<AnimationTrack>& tracks) {
        std::set<Name> result;
        for (const auto& track : tracks) result.insert(name(track));
        return result;
    }
    /// Naming every field makes a new field a compile error here, so that the history cannot lose it.
    static ObjectRecord header(const ObjectRecord& record) {
        const auto& [id, title, parent, local, asset, rig, sibling_order] = record;
        const auto& [target, duration, rate, loop, tracks, events, last_identity, audio_offset] =
            std::get<AnimationDefinition>(rig);
        static_cast<void>(tracks);
        static_cast<void>(events);
        return {id, title, parent, local, asset,
                AnimationDefinition{target, duration, rate, loop, {}, {}, last_identity, audio_offset}, sibling_order};
    }
    static void only_here(const std::vector<AnimationTrack>& tracks, const std::vector<std::size_t>& shared,
                          std::vector<Track>& result) {
        auto next = shared.begin();
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            if (next != shared.end() && *next == i) ++next;
            else result.push_back({i, tracks[i]});
        }
    }
};

} // namespace foundation::project_detail
