#pragma once

#include "foundation/project_format.hpp"

#include <nlohmann/json.hpp>

namespace foundation::project_json {

using Json = nlohmann::json;
[[nodiscard]] ObjectId rig_id(const Json& value,bool aliases,bool optional);
/// The inverse of rig_id: an identity, {"created": index} for rig_transaction_ref, or null.
[[nodiscard]] Json rig_reference(ObjectId value);
[[nodiscard]] RigDefinition rig_definition(const Json& value,bool aliases);
[[nodiscard]] Json rig_definition(const RigDefinition& definition);

/// Strict domain parsing uses this exception internally. Boundaries convert it to ProjectError.
struct BadInput { std::string detail; };

[[nodiscard]] Json parse(std::string_view text);
void fields(const Json& value, std::initializer_list<std::string_view> required,
            std::initializer_list<std::string_view> optional = {});
[[nodiscard]] std::uint64_t unsigned_number(const Json& value);
[[nodiscard]] Properties properties(const Json& value);
[[nodiscard]] Transform2D transform(const Json& value);
[[nodiscard]] Json transform(Transform2D value);

template <typename Id, typename Parser>
Id identifier(const Json& value, Parser parser, bool optional = false) {
    if (optional && value.is_null()) return {};
    const auto id = parser(value.get_ref<const std::string&>());
    if (!id) throw BadInput{"Invalid persistent identifier"};
    return id;
}

} // namespace foundation::project_json
