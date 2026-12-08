#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#define NOMINMAX
#include <Windows.h>

#include "MiliastraPlusPlusGiaArtifactWriter.h"
#include "MiliastraPlusPlusGenshinClientBooleanFilterResultNodeSourceAdapter.h"

using namespace MiliastraPlusPlus;

#define MPP_CHECK(Expression)                                                   \
    do                                                                          \
    {                                                                           \
        if (!(Expression))                                                      \
        {                                                                       \
            std::fprintf(stderr, "Check failed at line %d.\n", __LINE__);      \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

namespace
{
    constexpr std::int32_t BooleanType = 5;
    constexpr std::int32_t EnumType = 13;

    constexpr char NodeMetadataJson[] = R"json([
{
    "subType": "bool_filter",
    "nodeType": "node_graph_end_boolean",
    "displayName": "\u8282\u70b9\u56fe\u7ed3\u675f(\u5e03\u5c14\u578b)",
    "graphType": 20001,
    "genericId": 200000,
    "concreteId": 0,
    "inputs": [
        {
            "index": 0,
            "kind": "input",
            "type": "bool",
            "clientVarType": 5,
            "defaultValue": 0,
            "name": "\u8f93\u51fa\u7ed3\u679c\uff08\u5e03\u5c14\u578b\uff09",
            "connectable": true,
            "connectionType": 5
        },
        {
            "index": 1,
            "kind": "input",
            "type": "enum",
            "clientVarType": 13,
            "defaultValue": 1000010,
            "name": "filter\u8fd4\u56de\u7c7b\u578b",
            "connectable": true,
            "connectionType": 210040
        }
    ],
    "outputs": [],
    "sampleFile": "\u5e03\u5c14\u8fc7\u6ee4\u5668\u8282\u70b9\\\u67e5\u8be2\u5b9e\u4f53\u662f\u5426\u5728\u573a_\u8fde\u7ebf.gia",
    "flows": []
}
])json";

    constexpr char ModesJson[] = R"json({
    "format": 1,
    "graphs": {
        "bool_filter": {
            "entryGenericId": 200000,
            "beyond": { "status": "available" }
        }
    }
})json";

    constexpr char EnumEvidenceJson[] = R"json({
    "family": "filter_return_type",
    "ioc": 38,
    "members": [
        { "identity": "filter_return_type_return_boolean", "value": 1000010 },
        { "identity": "filter_return_type_return_integer", "value": 10000011 }
    ]
})json";

    class ScratchDirectory final
    {
    public:
        ScratchDirectory()
        {
            const std::filesystem::path Root = std::filesystem::temp_directory_path();
            for (std::size_t Attempt = 0U; Attempt < 100U; ++Attempt)
            {
                const std::uint64_t Identifier = ScratchCounter.fetch_add(1U, std::memory_order_relaxed);
                m_Path = Root / (L"MiliastraPlusPlus-P7.2-" +
                    std::to_wstring(GetCurrentProcessId()) + L"-" +
                    std::to_wstring(GetCurrentThreadId()) + L"-" +
                    std::to_wstring(Identifier));
                std::error_code Error;
                if (std::filesystem::create_directory(m_Path, Error))
                {
                    return;
                }

                MPP_CHECK(Error == std::errc::file_exists);
            }

            MPP_CHECK(false);
        }

        ScratchDirectory(const ScratchDirectory&) = delete;
        ScratchDirectory& operator=(const ScratchDirectory&) = delete;

        ~ScratchDirectory()
        {
            std::error_code Error;
            std::filesystem::remove_all(m_Path, Error);
        }

        [[nodiscard]] const std::filesystem::path& GetPath() const noexcept
        {
            return m_Path;
        }

    private:
        inline static std::atomic_uint64_t ScratchCounter = 0U;
        std::filesystem::path m_Path;
    };

    NormalizedNodeDescriptorRecord MakeRecord(std::string Identity, std::vector<NormalizedPinRecord> Pins)
    {
        return NormalizedNodeDescriptorRecord(
            ExternalNodeIdentity(std::move(Identity)),
            "P7.2 authentic artifact fixture",
            {NodeAvailability::Client},
            std::move(Pins),
            std::nullopt,
            SourceProvenance("p72.fixture", "record"));
    }

    NormalizedNodeDescriptorRecord MakeBooleanInputRecord(std::string Identity, std::optional<LiteralValue> DefaultValue = std::nullopt)
    {
        return MakeRecord(
            std::move(Identity),
            {
                NormalizedPinRecord(
                    "Input",
                    TypeDesc::Boolean(),
                    PinDirection::Input,
                    PinCategory::Data,
                    PinCardinality::Single,
                    true,
                    std::move(DefaultValue))
            });
    }

    GiaBackendPinMapping MakeInputMapping(std::uint32_t SemanticPin, std::int32_t BackendTypeCode, GiaLiteralEncodingKind Encoding)
    {
        return GiaBackendPinMapping(
            PinIndex(SemanticPin),
            GiaPinKind::InputParameter,
            GiaPinIndex(static_cast<std::int32_t>(SemanticPin)),
            std::nullopt,
            GiaBackendTypeCode(BackendTypeCode),
            Encoding,
            GiaPinEmissionPolicy::Emit,
            true);
    }

    [[nodiscard]] GiaExportContext MakeContext()
    {
        const auto ResultNode = GenshinClientBooleanFilterResultNodeSourceAdapter::Adapt(NodeMetadataJson, ModesJson, EnumEvidenceJson);
        MPP_CHECK(ResultNode.has_value());

        std::vector<NormalizedNodeDescriptorRecord> Records;
        Records.reserve(2U);
        Records.push_back(MakeBooleanInputRecord("legacy-unused", LiteralValue(LiteralValue::Data{false})));
        Records.push_back(*ResultNode);

        const auto Catalogue = DescriptorCatalogueBuilder::Build(
            "p72.authentic",
            "p72.fixture@1",
            CurrentDescriptorCatalogueSemanticSchemaVersion,
            std::move(Records));
        MPP_CHECK(Catalogue.has_value());

        const auto Snapshot = DescriptorCatalogueSnapshot::Create(*Catalogue);
        MPP_CHECK(Snapshot.has_value());
        const auto Registry = DescriptorCatalogueRegistryContext::Materialize(*Snapshot);
        MPP_CHECK(Registry.has_value());

        const auto Configuration = GiaExportConfiguration::Create(
            GiaExportTargetProfile::ClientBooleanFilter,
            GiaExportMode::Beyond,
            GiaGraphIdentifier(72001),
            "P7.2 artifact fixture",
            GiaUniqueIdentifier(72002));
        MPP_CHECK(Configuration.has_value());

        std::vector<GiaBackendPinMapping> Pins;
        Pins.push_back(MakeInputMapping(0U, BooleanType, GiaLiteralEncodingKind::Boolean));
        Pins.push_back(MakeInputMapping(1U, EnumType, GiaLiteralEncodingKind::Enum));

        const auto Mapping = GiaBackendMappingPackage::Create(
            GiaBackendMappingIdentity(
                Catalogue->GetIdentity(),
                GiaBackendMappingSchemaVersion(1U),
                GiaExportTargetProfile::ClientBooleanFilter,
                GiaExportMode::Beyond),
            {
                GiaBackendNodeMapping(
                    ExternalNodeIdentity("200000"),
                    GiaNodeGenericId(200000),
                    GiaNodeConcreteId(0),
                    std::move(Pins),
                    SourceProvenance("p72.fixture", "result-node"))
            });
        MPP_CHECK(Mapping.has_value());

        const auto Context = GiaExportContext::Create(
            DescriptorCatalogueBinding(Catalogue->GetIdentity()),
            *Registry,
            *Configuration,
            *Mapping);
        MPP_CHECK(Context.has_value());
        return *Context;
    }

    [[nodiscard]] GiaEncodedGia MakeArtifact()
    {
        const GiaExportContext Context = MakeContext();
        const auto* Entry = Context.GetRegistryContext().GetCatalogue().FindByExternalIdentity(ExternalNodeIdentity("200000"));
        MPP_CHECK(Entry != nullptr);

        GraphIR Graph;
        Graph.AddNode({NodeInstanceId(1U), Entry->GetDescriptorIdentifier(), std::nullopt});
        const auto Artifact = GiaExporter::Export(Graph, Context);
        MPP_CHECK(Artifact.has_value());
        return std::move(*Artifact);
    }

    [[nodiscard]] std::vector<std::byte> ReadBytes(const std::filesystem::path& Path)
    {
        std::ifstream Stream(Path, std::ios::binary);
        MPP_CHECK(Stream.is_open());
        std::vector<char> Characters((std::istreambuf_iterator<char>(Stream)), std::istreambuf_iterator<char>());
        std::vector<std::byte> Bytes;
        Bytes.reserve(Characters.size());
        for (const char Character : Characters)
        {
            Bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(Character)));
        }

        return Bytes;
    }

    void WriteText(const std::filesystem::path& Path, std::string_view Text)
    {
        std::ofstream Stream(Path, std::ios::binary | std::ios::trunc);
        MPP_CHECK(Stream.is_open());
        Stream.write(Text.data(), static_cast<std::streamsize>(Text.size()));
        MPP_CHECK(Stream.good());
    }

    [[nodiscard]] bool HasCode(const DiagnosticCollection& Diagnostics, DiagnosticCode Code)
    {
        return std::any_of(Diagnostics.begin(), Diagnostics.end(),
            [Code](const Diagnostic& DiagnosticValue)
            {
                return DiagnosticValue.Code == Code;
            });
    }

    [[nodiscard]] GiaArtifactWriteRequest MakeRequest(
        const std::filesystem::path& Destination,
        GiaExistingDestinationPolicy Existing = GiaExistingDestinationPolicy::FailIfExists,
        GiaParentDirectoryPolicy Parent = GiaParentDirectoryPolicy::RequireExisting)
    {
        return GiaArtifactWriteRequest(Destination, Existing, Parent);
    }

    void TestWritesExactBytes()
    {
        const GiaEncodedGia Artifact = MakeArtifact();
        const std::vector<std::byte> OriginalBytes(Artifact.GetBytes().begin(), Artifact.GetBytes().end());
        ScratchDirectory Scratch;
        const std::filesystem::path Destination = Scratch.GetPath() / L"output.without-extension";

        const auto Result = GiaArtifactWriter::Write(Artifact, MakeRequest(Destination));
        MPP_CHECK(Result.has_value());
        MPP_CHECK(std::filesystem::file_size(Destination) == Artifact.GetBytes().size());
        MPP_CHECK(ReadBytes(Destination) == OriginalBytes);
        MPP_CHECK(std::equal(Artifact.GetBytes().begin(), Artifact.GetBytes().end(), OriginalBytes.begin()));
        MPP_CHECK(std::filesystem::directory_iterator(Scratch.GetPath()) != std::filesystem::directory_iterator{});
        MPP_CHECK(std::distance(std::filesystem::directory_iterator(Scratch.GetPath()), std::filesystem::directory_iterator{}) == 1);
    }

    void TestParentPolicies()
    {
        const GiaEncodedGia Artifact = MakeArtifact();
        ScratchDirectory Scratch;
        const std::filesystem::path Parent = Scratch.GetPath() / L"missing" / L"nested";
        const std::filesystem::path Destination = Parent / L"output.gia";

        const auto Required = GiaArtifactWriter::Write(Artifact, MakeRequest(Destination));
        MPP_CHECK(!Required.has_value());
        MPP_CHECK(HasCode(Required.error(), DiagnosticCode::GiaArtifactParentDirectoryFailure));
        MPP_CHECK(!std::filesystem::exists(Parent));

        const auto Created = GiaArtifactWriter::Write(
            Artifact,
            MakeRequest(Destination, GiaExistingDestinationPolicy::FailIfExists, GiaParentDirectoryPolicy::CreateMissing));
        MPP_CHECK(Created.has_value());
        MPP_CHECK(ReadBytes(Destination) == std::vector<std::byte>(Artifact.GetBytes().begin(), Artifact.GetBytes().end()));
    }

    void TestExistingDestinationPolicies()
    {
        const GiaEncodedGia Artifact = MakeArtifact();
        ScratchDirectory Scratch;
        const std::filesystem::path Destination = Scratch.GetPath() / L"existing.gia";
        WriteText(Destination, "keep this file");

        const auto Conflict = GiaArtifactWriter::Write(Artifact, MakeRequest(Destination));
        MPP_CHECK(!Conflict.has_value());
        MPP_CHECK(HasCode(Conflict.error(), DiagnosticCode::GiaArtifactDestinationConflict));
        MPP_CHECK(ReadBytes(Destination) == std::vector<std::byte>({
            std::byte{'k'}, std::byte{'e'}, std::byte{'e'}, std::byte{'p'}, std::byte{' '}, std::byte{'t'},
            std::byte{'h'}, std::byte{'i'}, std::byte{'s'}, std::byte{' '}, std::byte{'f'}, std::byte{'i'},
            std::byte{'l'}, std::byte{'e'}
        }));

        const auto Replaced = GiaArtifactWriter::Write(
            Artifact,
            MakeRequest(Destination, GiaExistingDestinationPolicy::CreateOrReplace));
        MPP_CHECK(Replaced.has_value());
        MPP_CHECK(ReadBytes(Destination) == std::vector<std::byte>(Artifact.GetBytes().begin(), Artifact.GetBytes().end()));
    }

    void TestDestinationTypeAndPathValidation()
    {
        const GiaEncodedGia Artifact = MakeArtifact();
        ScratchDirectory Scratch;
        const std::filesystem::path Directory = Scratch.GetPath() / L"directory-destination";
        MPP_CHECK(std::filesystem::create_directory(Directory));
        const auto DirectoryResult = GiaArtifactWriter::Write(Artifact, MakeRequest(Directory));
        MPP_CHECK(!DirectoryResult.has_value());
        MPP_CHECK(HasCode(DirectoryResult.error(), DiagnosticCode::GiaArtifactDestinationTypeUnsupported));

        const auto RelativeResult = GiaArtifactWriter::Write(Artifact, MakeRequest(L"relative.gia"));
        MPP_CHECK(!RelativeResult.has_value());
        MPP_CHECK(HasCode(RelativeResult.error(), DiagnosticCode::InvalidGiaArtifactWriteRequest));

        const auto StreamResult = GiaArtifactWriter::Write(Artifact, MakeRequest(Scratch.GetPath() / L"output:stream.gia"));
        MPP_CHECK(!StreamResult.has_value());
        MPP_CHECK(HasCode(StreamResult.error(), DiagnosticCode::InvalidGiaArtifactWriteRequest));
    }

    void TestUnicodeAndSpacedDestination()
    {
        const GiaEncodedGia Artifact = MakeArtifact();
        ScratchDirectory Scratch;
        const std::filesystem::path Parent = Scratch.GetPath() / L"space and λ";
        MPP_CHECK(std::filesystem::create_directory(Parent));
        const std::filesystem::path Destination = Parent / L"authored graph.gia";
        const auto Result = GiaArtifactWriter::Write(Artifact, MakeRequest(Destination));
        MPP_CHECK(Result.has_value());
        MPP_CHECK(ReadBytes(Destination) == std::vector<std::byte>(Artifact.GetBytes().begin(), Artifact.GetBytes().end()));
    }

    void TestReparseDestinationAndParent()
    {
        const GiaEncodedGia Artifact = MakeArtifact();
        ScratchDirectory Scratch;
        const std::filesystem::path TargetFile = Scratch.GetPath() / L"target.gia";
        WriteText(TargetFile, "target");
        const std::filesystem::path FileLink = Scratch.GetPath() / L"file-link.gia";
        const DWORD Flags = SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
        if (CreateSymbolicLinkW(FileLink.c_str(), TargetFile.c_str(), Flags) != FALSE)
        {
            const auto DestinationResult = GiaArtifactWriter::Write(
                Artifact,
                MakeRequest(FileLink, GiaExistingDestinationPolicy::CreateOrReplace));
            MPP_CHECK(!DestinationResult.has_value());
            MPP_CHECK(HasCode(DestinationResult.error(), DiagnosticCode::GiaArtifactDestinationTypeUnsupported));
            MPP_CHECK(ReadBytes(TargetFile).size() == 6U);
        }
        else
        {
            const DWORD Error = GetLastError();
            if (Error != ERROR_PRIVILEGE_NOT_HELD && Error != ERROR_ACCESS_DENIED && Error != ERROR_NOT_SUPPORTED)
            {
                MPP_CHECK(false);
            }

            std::fprintf(stderr, "Symbolic-link verification unavailable; Win32 error %lu.\n", static_cast<unsigned long>(Error));
        }

        const std::filesystem::path ParentTarget = Scratch.GetPath() / L"parent-target";
        MPP_CHECK(std::filesystem::create_directory(ParentTarget));
        const std::filesystem::path ParentLink = Scratch.GetPath() / L"parent-link";
        if (CreateSymbolicLinkW(ParentLink.c_str(), ParentTarget.c_str(), Flags | SYMBOLIC_LINK_FLAG_DIRECTORY) != FALSE)
        {
            const auto ParentResult = GiaArtifactWriter::Write(Artifact, MakeRequest(ParentLink / L"child.gia"));
            MPP_CHECK(!ParentResult.has_value());
            MPP_CHECK(HasCode(ParentResult.error(), DiagnosticCode::GiaArtifactParentDirectoryFailure));
            MPP_CHECK(!std::filesystem::exists(ParentTarget / L"child.gia"));
        }
        else
        {
            const DWORD Error = GetLastError();
            if (Error != ERROR_PRIVILEGE_NOT_HELD && Error != ERROR_ACCESS_DENIED && Error != ERROR_NOT_SUPPORTED)
            {
                MPP_CHECK(false);
            }

            std::fprintf(stderr, "Symbolic-link parent verification unavailable; Win32 error %lu.\n", static_cast<unsigned long>(Error));
        }
    }

    void TestTemporaryNameCollisionDoesNotOverwrite()
    {
        const GiaEncodedGia Artifact = MakeArtifact();
        ScratchDirectory Scratch;
        const std::filesystem::path Destination = Scratch.GetPath() / L"collision-test.gia";
        GiaArtifactWriterTestAccess::Reset();
        GiaArtifactWriterTestAccess::ConfigureFailure(GiaArtifactWriterTestAccess::FailureStage::TemporaryNameCollision);

        const auto Result = GiaArtifactWriter::Write(Artifact, MakeRequest(Destination));
        MPP_CHECK(Result.has_value());
        const auto TemporaryPaths = GiaArtifactWriterTestAccess::GetObservedTemporaryPaths();
        MPP_CHECK(TemporaryPaths.size() == 2U);
        MPP_CHECK(std::filesystem::exists(TemporaryPaths.front()));
        MPP_CHECK(!std::filesystem::exists(TemporaryPaths.back()));
        MPP_CHECK(ReadBytes(Destination) == std::vector<std::byte>(Artifact.GetBytes().begin(), Artifact.GetBytes().end()));
        std::filesystem::remove(TemporaryPaths.front());
        GiaArtifactWriterTestAccess::Reset();
    }

    void TestInjectedFailuresAndCleanup()
    {
        const GiaEncodedGia Artifact = MakeArtifact();
        ScratchDirectory Scratch;
        const std::filesystem::path Destination = Scratch.GetPath() / L"existing.gia";
        WriteText(Destination, "original");

        const std::vector<std::pair<GiaArtifactWriterTestAccess::FailureStage, DiagnosticCode>> FailureCases{
            {GiaArtifactWriterTestAccess::FailureStage::TemporaryCreate, DiagnosticCode::GiaArtifactTemporaryFileFailure},
            {GiaArtifactWriterTestAccess::FailureStage::TemporaryWriteAfterPrefix, DiagnosticCode::GiaArtifactTemporaryWriteFailure},
            {GiaArtifactWriterTestAccess::FailureStage::TemporaryFlush, DiagnosticCode::GiaArtifactTemporaryFinalizeFailure},
            {GiaArtifactWriterTestAccess::FailureStage::TemporaryClose, DiagnosticCode::GiaArtifactTemporaryFinalizeFailure},
            {GiaArtifactWriterTestAccess::FailureStage::Publish, DiagnosticCode::GiaArtifactPublishFailure}
        };

        for (const auto& [Stage, ExpectedCode] : FailureCases)
        {
            GiaArtifactWriterTestAccess::Reset();
            GiaArtifactWriterTestAccess::ConfigureFailure(Stage, 7U);
            const auto Result = GiaArtifactWriter::Write(
                Artifact,
                MakeRequest(Destination, GiaExistingDestinationPolicy::CreateOrReplace));
            MPP_CHECK(!Result.has_value());
            MPP_CHECK(HasCode(Result.error(), ExpectedCode));
            MPP_CHECK(ReadBytes(Destination) == std::vector<std::byte>({
                std::byte{'o'}, std::byte{'r'}, std::byte{'i'}, std::byte{'g'},
                std::byte{'i'}, std::byte{'n'}, std::byte{'a'}, std::byte{'l'}
            }));

            const auto TemporaryPaths = GiaArtifactWriterTestAccess::GetObservedTemporaryPaths();
            if (Stage == GiaArtifactWriterTestAccess::FailureStage::TemporaryCreate)
            {
                MPP_CHECK(TemporaryPaths.empty());
            }
            else
            {
                MPP_CHECK(TemporaryPaths.size() == 1U);
                MPP_CHECK(!std::filesystem::exists(TemporaryPaths.front()));
                MPP_CHECK(TemporaryPaths.front().parent_path() == Scratch.GetPath());
            }
        }

        GiaArtifactWriterTestAccess::Reset();
        GiaArtifactWriterTestAccess::ConfigureFailure(
            GiaArtifactWriterTestAccess::FailureStage::TemporaryWriteAfterPrefix,
            7U,
            true);
        const auto CleanupFailure = GiaArtifactWriter::Write(
            Artifact,
            MakeRequest(Destination, GiaExistingDestinationPolicy::CreateOrReplace));
        MPP_CHECK(!CleanupFailure.has_value());
        MPP_CHECK(CleanupFailure.error().size() == 2U);
        MPP_CHECK(CleanupFailure.error()[0].Code == DiagnosticCode::GiaArtifactTemporaryWriteFailure);
        MPP_CHECK(CleanupFailure.error()[1].Code == DiagnosticCode::GiaArtifactCleanupFailure);
        MPP_CHECK(ReadBytes(Destination) == std::vector<std::byte>({
            std::byte{'o'}, std::byte{'r'}, std::byte{'i'}, std::byte{'g'},
            std::byte{'i'}, std::byte{'n'}, std::byte{'a'}, std::byte{'l'}
        }));
        const auto AbandonedTemporaryPaths = GiaArtifactWriterTestAccess::GetObservedTemporaryPaths();
        MPP_CHECK(AbandonedTemporaryPaths.size() == 1U);
        MPP_CHECK(std::filesystem::exists(AbandonedTemporaryPaths.front()));
        std::filesystem::remove(AbandonedTemporaryPaths.front());

        GiaArtifactWriterTestAccess::Reset();
    }

    void TestNoClobberConcurrentWriters()
    {
        const GiaEncodedGia Artifact = MakeArtifact();
        ScratchDirectory Scratch;
        const std::filesystem::path Destination = Scratch.GetPath() / L"raced.gia";
        std::atomic_uint32_t SuccessCount = 0U;
        std::atomic_uint32_t ConflictCount = 0U;

        const auto Writer = [&]
        {
            const auto Result = GiaArtifactWriter::Write(Artifact, MakeRequest(Destination));
            if (Result.has_value())
            {
                SuccessCount.fetch_add(1U, std::memory_order_relaxed);
            }
            else if (HasCode(Result.error(), DiagnosticCode::GiaArtifactDestinationConflict))
            {
                ConflictCount.fetch_add(1U, std::memory_order_relaxed);
            }
        };

        std::thread First(Writer);
        std::thread Second(Writer);
        First.join();
        Second.join();

        MPP_CHECK(SuccessCount.load(std::memory_order_relaxed) == 1U);
        MPP_CHECK(ConflictCount.load(std::memory_order_relaxed) == 1U);
        MPP_CHECK(ReadBytes(Destination) == std::vector<std::byte>(Artifact.GetBytes().begin(), Artifact.GetBytes().end()));
    }
}

int main()
{
    TestWritesExactBytes();
    TestParentPolicies();
    TestExistingDestinationPolicies();
    TestDestinationTypeAndPathValidation();
    TestUnicodeAndSpacedDestination();
    TestReparseDestinationAndParent();
    TestTemporaryNameCollisionDoesNotOverwrite();
    TestInjectedFailuresAndCleanup();
    TestNoClobberConcurrentWriters();
    return EXIT_SUCCESS;
}
