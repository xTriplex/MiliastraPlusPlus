#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

#include "MiliastraPlusPlusGiaExportContext.h"

namespace MiliastraPlusPlus
{
    class GiaClientBooleanFilterBeyondPackage final
    {
    public:
        static constexpr std::string_view SourceRevision = "26bdf2a9a3fadba934423940489236f0b53eb3ea";
        static constexpr GiaExportTargetProfile TargetProfile = GiaExportTargetProfile::ClientBooleanFilter;
        static constexpr GiaExportMode Mode = GiaExportMode::Beyond;
        static constexpr std::uint32_t BackendMappingSchemaVersion = 1U;

        [[nodiscard]] static std::expected<GiaExportContext, DiagnosticCollection> CreateContext(
            GiaGraphIdentifier GraphIdentifier,
            std::string GraphName,
            GiaUniqueIdentifier UniqueIdentifier,
            GiaGraphIdentifier LevelIdentifier = {},
            std::uint64_t TimestampSeconds = 0U,
            std::string AssetFileName = {});
    };
}
