#pragma once

#include "foundation/project.hpp"

namespace foundation {

/// Canonical lowercase hexadecimal ID conversion. Invalid IDs encode as an empty string.
[[nodiscard]] std::string id_string(ObjectId id);
[[nodiscard]] std::string id_string(AssetId id);
[[nodiscard]] std::string id_string(DocumentId id);
[[nodiscard]] ObjectId parse_object_id(std::string_view text) noexcept;
[[nodiscard]] AssetId parse_asset_id(std::string_view text) noexcept;
[[nodiscard]] DocumentId parse_document_id(std::string_view text) noexcept;

/// Native authoring JSON. Successful loads start with empty history and a clean checkpoint.
class ProjectFormat {
public:
    static constexpr std::uint64_t version = 6;
    static constexpr std::size_t max_bytes = 256 * 1024 * 1024;
    [[nodiscard]] static ProjectResult<std::string> encode(const Project& project);
    [[nodiscard]] static ProjectResult<std::unique_ptr<Project>> decode(std::string_view text,
                                                                       HistoryLimits limits = {});
    [[nodiscard]] static ProjectResult<std::unique_ptr<Project>> load(const std::filesystem::path& path,
                                                                     HistoryLimits limits = {});
    /// Replaces a file after completely writing and closing a same-volume temporary file.
    /// Marks this document clean only after successful replacement.
    /// Explicitly loads and validates a pinned external dependency without writing to it.
    [[nodiscard]] static ProjectResult<std::unique_ptr<Project>>
    load_rig_dependency(const Project& owner, ObjectId character, const std::filesystem::path& directory);
    /// Verifies the reviewed source pin and atomically registers its relative path and character.
    [[nodiscard]] static ProjectResult<EditReceipt>
    link_rig_dependency(Project& owner, const std::filesystem::path& directory,
                        const std::filesystem::path& source, ExternalRigPin expected,
                        ObjectId rig, std::string name, EditContext context = {});
    /// Validates a replacement pin and applies the refresh through the project command API.
    [[nodiscard]] static ProjectResult<EditReceipt>
    refresh_rig_dependency(Project& owner, ObjectId character, const std::filesystem::path& directory,
                           EditContext context = {});
    /// Materializes a pinned external rig and its portable texture references through MakeUnique.
    [[nodiscard]] static ProjectResult<EditReceipt>
    make_external_unique(Project& owner, ObjectId character, std::string name,
                         const std::filesystem::path& directory, EditContext context = {});
    /// Atomically imports selected skeletons and clips. A clip target of zero
    /// imports it with its selected source skeleton. Nonzero targets use
    /// compatible bone-only transfer into an existing destination skeleton.
    [[nodiscard]] static ProjectResult<EditReceipt>
    merge(Project& destination, const Project& source, const std::filesystem::path& source_directory,
          const std::filesystem::path& destination_directory, std::span<const ObjectId> rigs,
          std::span<const std::pair<ObjectId, ObjectId>> clips, EditContext context = {});
    /// Saves a relocated authoring copy. The source session is untouched.
    [[nodiscard]] static ProjectResult<std::unique_ptr<Project>>
    save_as(const Project& source, const std::filesystem::path& source_directory,
            const std::filesystem::path& destination);
    [[nodiscard]] static ProjectResult<void> save(Project& project, const std::filesystem::path& path);
};

} // namespace foundation
