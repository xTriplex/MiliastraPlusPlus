#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "MiliastraPlusPlusDiagnostics.h"
#include "MiliastraPlusPlusGiaExporter.h"

namespace MiliastraPlusPlus
{
    enum class ArtifactExistingDestinationPolicy
    {
        FailIfExists,
        CreateOrReplace
    };

    enum class ArtifactParentDirectoryPolicy
    {
        RequireExisting,
        CreateMissing
    };

    class ArtifactWriteRequest final
    {
    public:
        ArtifactWriteRequest(
            std::filesystem::path Destination,
            ArtifactExistingDestinationPolicy ExistingDestinationPolicy,
            ArtifactParentDirectoryPolicy ParentDirectoryPolicy)
            : m_Destination(std::move(Destination))
            , m_ExistingDestinationPolicy(ExistingDestinationPolicy)
            , m_ParentDirectoryPolicy(ParentDirectoryPolicy)
        {
        }

        ArtifactWriteRequest(const ArtifactWriteRequest&) = default;
        ArtifactWriteRequest(ArtifactWriteRequest&&) noexcept = default;
        ArtifactWriteRequest& operator=(const ArtifactWriteRequest&) = default;
        ArtifactWriteRequest& operator=(ArtifactWriteRequest&&) noexcept = default;
        ~ArtifactWriteRequest() = default;

        [[nodiscard]] const std::filesystem::path& GetDestination() const noexcept
        {
            return m_Destination;
        }

        [[nodiscard]] ArtifactExistingDestinationPolicy GetExistingDestinationPolicy() const noexcept
        {
            return m_ExistingDestinationPolicy;
        }

        [[nodiscard]] ArtifactParentDirectoryPolicy GetParentDirectoryPolicy() const noexcept
        {
            return m_ParentDirectoryPolicy;
        }

    private:
        std::filesystem::path m_Destination;
        ArtifactExistingDestinationPolicy m_ExistingDestinationPolicy;
        ArtifactParentDirectoryPolicy m_ParentDirectoryPolicy;
    };

    class ArtifactWriter final
    {
    public:
        [[nodiscard]] static std::expected<void, DiagnosticCollection> WriteBytes(
            std::span<const std::byte> Bytes,
            const ArtifactWriteRequest& Request);

        [[nodiscard]] static std::expected<void, DiagnosticCollection> WriteText(
            std::string_view Text,
            const ArtifactWriteRequest& Request);
    };

    using GiaExistingDestinationPolicy = ArtifactExistingDestinationPolicy;
    using GiaParentDirectoryPolicy = ArtifactParentDirectoryPolicy;
    using GiaArtifactWriteRequest = ArtifactWriteRequest;

    class GiaArtifactWriter final
    {
    public:
        [[nodiscard]] static std::expected<void, DiagnosticCollection> Write(
            const GiaEncodedGia& Artifact,
            const GiaArtifactWriteRequest& Request);
    };

#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
    namespace GiaArtifactWriterTestAccess
    {
        enum class FailureStage
        {
            None,
            TemporaryCreate,
            TemporaryNameCollision,
            TemporaryWriteAfterPrefix,
            TemporaryFlush,
            TemporaryClose,
            Publish,
            Cleanup
        };

        void ConfigureFailure(FailureStage Stage, std::size_t PrefixBytes = 0U, bool FailCleanup = false);
        [[nodiscard]] std::vector<std::filesystem::path> GetObservedTemporaryPaths();
        void Reset();
    }
#endif
}
