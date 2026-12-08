#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "gia.pb.h"

#include "MiliastraPlusPlusGiaClientBooleanFilterBeyondPackage.h"
#include "MiliastraPlusPlusGiaExporter.h"
#include "MiliastraPlusPlusGraphBuilder.h"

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
    constexpr GiaGraphIdentifier GraphIdentifier(65001);
    constexpr GiaUniqueIdentifier UniqueIdentifier(65002);
    constexpr std::string_view GraphName = "P6.5 First Fixture Graph";
    constexpr std::int32_t BooleanBackendType = 5;
    constexpr std::int32_t EnumBackendType = 13;
    constexpr std::int64_t BooleanFilterReturnValue = 1000010;
    constexpr std::string_view CursorActiveIdentity = "200284";

    [[nodiscard]] bool BytesEqual(std::span<const std::byte> Left, std::span<const std::byte> Right)
    {
        return Left.size() == Right.size() && std::equal(Left.begin(), Left.end(), Right.begin());
    }

    [[nodiscard]] std::expected<GiaExportContext, DiagnosticCollection> MakeIndependentReferenceContext()
    {
        const EnumTypeIdentity ReturnType("filter_return_type");
        std::vector<NormalizedPinRecord> Pins;
        Pins.emplace_back(
            "Boolean result",
            TypeDesc::Boolean(),
            PinDirection::Input,
            PinCategory::Data,
            PinCardinality::Single,
            true,
            LiteralValue(LiteralValue::Data{false}));
        Pins.emplace_back(
            "Filter return type",
            TypeDesc::Enum(ReturnType),
            PinDirection::Input,
            PinCategory::Data,
            PinCardinality::Single,
            true,
            LiteralValue(LiteralValue::Data{EnumLiteralValue(ReturnType, BooleanFilterReturnValue)}));

        std::vector<NormalizedNodeDescriptorRecord> Records;
        Records.emplace_back(
            ExternalNodeIdentity("200000"),
            "Boolean filter result",
            std::vector<NodeAvailability>{NodeAvailability::Client},
            std::move(Pins),
            std::nullopt,
            SourceProvenance("Phase8Milestone1Tests.cpp", "independent bool_filter golden"));

        const auto Catalogue = DescriptorCatalogueBuilder::Build(
            "test.independent-client-filter",
            "independent-reference-v1",
            CurrentDescriptorCatalogueSemanticSchemaVersion,
            std::move(Records));
        if (!Catalogue.has_value())
        {
            return std::unexpected(Catalogue.error());
        }

        const auto Snapshot = DescriptorCatalogueSnapshot::Create(*Catalogue);
        if (!Snapshot.has_value())
        {
            return std::unexpected(Snapshot.error());
        }

        const auto Registry = DescriptorCatalogueRegistryContext::Materialize(*Snapshot);
        if (!Registry.has_value())
        {
            return std::unexpected(Registry.error());
        }

        auto MappingPackage = GiaBackendMappingPackage::Create(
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
                    {
                        GiaBackendPinMapping(
                            PinIndex(0U), GiaPinKind::InputParameter, GiaPinIndex(0), std::nullopt,
                            GiaBackendTypeCode(BooleanBackendType), GiaLiteralEncodingKind::Boolean,
                            GiaPinEmissionPolicy::Emit, true),
                        GiaBackendPinMapping(
                            PinIndex(1U), GiaPinKind::InputParameter, GiaPinIndex(1), std::nullopt,
                            GiaBackendTypeCode(EnumBackendType), GiaLiteralEncodingKind::Enum,
                            GiaPinEmissionPolicy::Emit, true)
                    })
            });
        if (!MappingPackage.has_value())
        {
            return std::unexpected(MappingPackage.error());
        }

        auto Configuration = GiaExportConfiguration::Create(
            GiaExportTargetProfile::ClientBooleanFilter,
            GiaExportMode::Beyond,
            GraphIdentifier,
            std::string(GraphName),
            UniqueIdentifier);
        if (!Configuration.has_value())
        {
            return std::unexpected(Configuration.error());
        }

        return GiaExportContext::Create(
            DescriptorCatalogueBinding(Catalogue->GetIdentity()),
            *Registry,
            std::move(*Configuration),
            std::move(*MappingPackage));
    }

    [[nodiscard]] std::expected<GiaEncodedGia, DiagnosticCollection> ExportOneResultNode(const GiaExportContext& Context)
    {
        const DescriptorCatalogueEntry* Entry = Context.GetRegistryContext().GetCatalogue().FindByExternalIdentity(
            ExternalNodeIdentity("200000"));
        MPP_CHECK(Entry != nullptr);

        GraphBuilder Builder(Context.GetRegistryContext().GetRegistry());
        const auto Node = Builder.AddNode(Entry->GetDescriptorIdentifier());
        if (!Node.has_value())
        {
            return std::unexpected(Node.error());
        }

        auto Graph = std::move(Builder).Finalize();
        if (!Graph.has_value())
        {
            return std::unexpected(Graph.error());
        }

        return GiaExporter::Export(*Graph, Context);
    }

    [[nodiscard]] const DescriptorCatalogueEntry* FindEntry(
        const GiaExportContext& Context,
        std::string_view ExternalIdentity)
    {
        return Context.GetRegistryContext().GetCatalogue().FindByExternalIdentity(
            ExternalNodeIdentity(std::string(ExternalIdentity)));
    }

    [[nodiscard]] std::expected<GiaEncodedGia, DiagnosticCollection> ExportConnectedCursorPredicate(
        const GiaExportContext& Context)
    {
        const DescriptorCatalogueEntry* CursorEntry = FindEntry(Context, CursorActiveIdentity);
        const DescriptorCatalogueEntry* ResultEntry = FindEntry(Context, "200000");
        MPP_CHECK(CursorEntry != nullptr && ResultEntry != nullptr);

        GraphBuilder Builder(Context.GetRegistryContext().GetRegistry());
        const auto CursorNode = Builder.AddNode(CursorEntry->GetDescriptorIdentifier());
        if (!CursorNode.has_value())
        {
            return std::unexpected(CursorNode.error());
        }

        const auto ResultNode = Builder.AddNode(ResultEntry->GetDescriptorIdentifier());
        if (!ResultNode.has_value())
        {
            return std::unexpected(ResultNode.error());
        }

        const auto CursorValue = Builder.GetOutput<bool>(*CursorNode, PinIndex(0U));
        if (!CursorValue.has_value())
        {
            return std::unexpected(CursorValue.error());
        }

        const auto Binding = Builder.BindInput<bool>(
            *ResultNode,
            PinIndex(0U),
            ValueOrExpr<bool>(*CursorValue));
        if (!Binding.has_value())
        {
            return std::unexpected(Binding.error());
        }

        auto Graph = std::move(Builder).Finalize();
        if (!Graph.has_value())
        {
            return std::unexpected(Graph.error());
        }

        return GiaExporter::Export(*Graph, Context);
    }

    [[nodiscard]] bool HasCode(const DiagnosticCollection& Diagnostics, DiagnosticCode Code)
    {
        return std::any_of(Diagnostics.begin(), Diagnostics.end(),
            [Code](const Diagnostic& DiagnosticValue)
            {
                return DiagnosticValue.Code == Code;
            });
    }

    [[nodiscard]] Root DecodeArtifact(const GiaEncodedGia& Artifact)
    {
        constexpr std::size_t GiaHeaderSize = 20U;
        constexpr std::size_t GiaTailSize = 4U;
        const std::span<const std::byte> Bytes = Artifact.GetBytes();
        MPP_CHECK(Bytes.size() > GiaHeaderSize + GiaTailSize);

        const std::size_t PayloadSize = Bytes.size() - GiaHeaderSize - GiaTailSize;
        MPP_CHECK(PayloadSize <= static_cast<std::size_t>(std::numeric_limits<int>::max()));

        Root Decoded;
        MPP_CHECK(Decoded.ParseFromArray(
            reinterpret_cast<const char*>(Bytes.data() + GiaHeaderSize),
            static_cast<int>(PayloadSize)));
        return Decoded;
    }

    void TestProductionPackageIdentity()
    {
        const auto First = GiaClientBooleanFilterBeyondPackage::CreateContext(
            GraphIdentifier, std::string(GraphName), UniqueIdentifier);
        const auto Repeated = GiaClientBooleanFilterBeyondPackage::CreateContext(
            GraphIdentifier, std::string(GraphName), UniqueIdentifier);
        MPP_CHECK(First.has_value() && Repeated.has_value());
        MPP_CHECK(First->IsValid() && Repeated->IsValid());
        MPP_CHECK(First->GetConfiguration().GetTargetProfile() == GiaExportTargetProfile::ClientBooleanFilter);
        MPP_CHECK(First->GetConfiguration().GetMode() == GiaExportMode::Beyond);
        MPP_CHECK(First->GetRegistryContext().GetCatalogueIdentity().GetSourceNamespace() == "genshin-ts.client-nodegraph");
        MPP_CHECK(First->GetRegistryContext().GetCatalogueIdentity().GetSourceRevision() ==
            GiaClientBooleanFilterBeyondPackage::SourceRevision);
        MPP_CHECK(First->GetRegistryContext().GetCatalogueIdentity().GetSemanticSchemaVersion() ==
            CurrentDescriptorCatalogueSemanticSchemaVersion);
        MPP_CHECK(First->GetMappingPackage().GetIdentity().GetSchemaVersion().GetValue() ==
            GiaClientBooleanFilterBeyondPackage::BackendMappingSchemaVersion);
        MPP_CHECK(First->GetMappingPackage().GetIdentity().GetTargetProfile() == GiaExportTargetProfile::ClientBooleanFilter);
        MPP_CHECK(First->GetMappingPackage().GetIdentity().GetMode() == GiaExportMode::Beyond);
        MPP_CHECK(First->GetRegistryContext().GetCatalogue().GetEntryCount() == 3U);
        MPP_CHECK(First->GetRegistryContext().GetRegistry().Size() == 3U);
        MPP_CHECK(First->GetMappingPackage().GetNodeMappingCount() == 3U);
        MPP_CHECK(First->GetRegistryContext().GetCatalogueIdentity() == Repeated->GetRegistryContext().GetCatalogueIdentity());
        MPP_CHECK(First->GetMappingPackage() == Repeated->GetMappingPackage());
    }

    void TestPublicGraphBuilderPreservesReferenceBytes()
    {
        const auto ProductionContext = GiaClientBooleanFilterBeyondPackage::CreateContext(
            GraphIdentifier, std::string(GraphName), UniqueIdentifier);
        const auto ReferenceContext = MakeIndependentReferenceContext();
        MPP_CHECK(ProductionContext.has_value() && ReferenceContext.has_value());

        const auto ProductionArtifact = ExportOneResultNode(*ProductionContext);
        const auto ReferenceArtifact = ExportOneResultNode(*ReferenceContext);
        MPP_CHECK(ProductionArtifact.has_value() && ReferenceArtifact.has_value());
        MPP_CHECK(BytesEqual(ProductionArtifact->GetBytes(), ReferenceArtifact->GetBytes()));

        const Root Decoded = DecodeArtifact(*ProductionArtifact);
        MPP_CHECK(Decoded.has_graph());
        MPP_CHECK(Decoded.filepath() == "65002-0-65001-\\P6.5 First Fixture Graph.gia");
        MPP_CHECK(Decoded.gameversion() == "7.2.0");
        MPP_CHECK(Decoded.graph().id().type() == GraphUnit::Id::ClientGraph);
        MPP_CHECK(Decoded.graph().id().id() == GraphIdentifier.GetValue());
        MPP_CHECK(Decoded.graph().name() == GraphName);
        MPP_CHECK(Decoded.graph().which() == GraphUnit::BooleanFilter);
        const NodeGraph& ResultGraph = Decoded.graph().graph().inner().graph();
        MPP_CHECK(ResultGraph.id().type() == NodeGraph::Id::BooleanFilter);
        MPP_CHECK(ResultGraph.entryslotindex() == 1);
        MPP_CHECK(ResultGraph.evaluationinterval() == 0.3F);
        MPP_CHECK(ResultGraph.nodes_size() == 1);
        const GraphNode& ResultNode = ResultGraph.nodes(0);
        MPP_CHECK(ResultNode.genericid().nodeid() == 200000);
        MPP_CHECK(ResultNode.concreteid().nodeid() == 0);
        MPP_CHECK(ResultNode.pins_size() == 2);
        MPP_CHECK(ResultNode.pins(0).value().benum().val() == 0);
        MPP_CHECK(ResultNode.pins(0).value().has_benum());
        MPP_CHECK(!ResultNode.pins(0).value().alreadysetval());
        MPP_CHECK(ResultNode.pins(1).value().benum().val() == BooleanFilterReturnValue);
        MPP_CHECK(!ResultNode.pins(1).value().alreadysetval());
    }

    void TestSandboxProjectMetadataCanBeSet()
    {
        constexpr GiaGraphIdentifier SandboxLevelIdentifier(1073741865);
        constexpr std::uint64_t SandboxTimestamp = 1796729801U;
        const auto Context = GiaClientBooleanFilterBeyondPackage::CreateContext(
            GiaGraphIdentifier(1082130433),
            "Test Boolean Filter Node Graph",
            GiaUniqueIdentifier(725401187),
            SandboxLevelIdentifier,
            SandboxTimestamp,
            "TestBooleanFilterNodeGraph.gia");
        MPP_CHECK(Context.has_value());

        const auto Artifact = ExportOneResultNode(*Context);
        MPP_CHECK(Artifact.has_value());
        const Root Decoded = DecodeArtifact(*Artifact);
        MPP_CHECK(Decoded.filepath() == "725401187-1796729801-1073741865-\\TestBooleanFilterNodeGraph.gia");
        MPP_CHECK(Decoded.gameversion() == "7.2.0");
        MPP_CHECK(Decoded.graph().id().id() == 1082130433);
        MPP_CHECK(Decoded.graph().name() == "Test Boolean Filter Node Graph");
        MPP_CHECK(Decoded.graph().graph().inner().graph().id().id() == 1082130433);
    }

    void TestConnectedRuntimePredicate()
    {
        const auto Context = GiaClientBooleanFilterBeyondPackage::CreateContext(
            GiaGraphIdentifier(82001), "CursorActiveFilter", GiaUniqueIdentifier(82002));
        MPP_CHECK(Context.has_value());

        const auto Artifact = ExportConnectedCursorPredicate(*Context);
        MPP_CHECK(Artifact.has_value());
        const Root Decoded = DecodeArtifact(*Artifact);
        MPP_CHECK(Decoded.has_graph());
        MPP_CHECK(Decoded.graph().which() == GraphUnit::BooleanFilter);

        const NodeGraph& NodeGraphValue = Decoded.graph().graph().inner().graph();
        MPP_CHECK(NodeGraphValue.nodes_size() == 2);
        const GraphNode* CursorNode = nullptr;
        const GraphNode* ResultNode = nullptr;
        for (const GraphNode& Node : NodeGraphValue.nodes())
        {
            if (Node.genericid().nodeid() == 200284)
            {
                CursorNode = &Node;
            }
            else if (Node.genericid().nodeid() == 200000)
            {
                ResultNode = &Node;
            }
        }

        MPP_CHECK(CursorNode != nullptr && ResultNode != nullptr);
        MPP_CHECK(CursorNode->concreteid().nodeid() == 1088);
        MPP_CHECK(CursorNode->pins_size() == 1);
        MPP_CHECK(CursorNode->pins(0).i1().kind() == NodePin::Index::OutParam);
        MPP_CHECK(CursorNode->pins(0).i1().index() == 0);
        MPP_CHECK(CursorNode->pins(0).value().itemtype().type_client().type() ==
            static_cast<ClientVarType>(BooleanBackendType));
        MPP_CHECK(!CursorNode->pins(0).value().alreadysetval());
        MPP_CHECK(CursorNode->pins(0).value().has_benum());
        MPP_CHECK(CursorNode->pins(0).value().benum().val() == 0);

        MPP_CHECK(ResultNode->pins_size() == 2);
        const NodePin& PredicateInput = ResultNode->pins(0);
        MPP_CHECK(PredicateInput.i1().kind() == NodePin::Index::InParam);
        MPP_CHECK(PredicateInput.i1().index() == 0);
        MPP_CHECK(!PredicateInput.value().alreadysetval());
        MPP_CHECK(PredicateInput.value().has_benum());
        MPP_CHECK(PredicateInput.connects_size() == 1);
        MPP_CHECK(PredicateInput.connects(0).id() == CursorNode->nodeindex());
        MPP_CHECK(PredicateInput.connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(PredicateInput.connects(0).connect().index() == 0);
        MPP_CHECK(PredicateInput.connects(0).connect2().kind() == NodePin::Index::OutParam);
        MPP_CHECK(PredicateInput.connects(0).connect2().index() == 0);
        MPP_CHECK(ResultNode->pins(1).value().benum().val() == BooleanFilterReturnValue);
        MPP_CHECK(ResultNode->pins(1).value().has_benum());
        MPP_CHECK(!ResultNode->pins(1).value().alreadysetval());
    }

    void TestInvalidOutputBindingIsRejected()
    {
        const auto Context = GiaClientBooleanFilterBeyondPackage::CreateContext(
            GiaGraphIdentifier(82011), "InvalidCursorOutput", GiaUniqueIdentifier(82012));
        MPP_CHECK(Context.has_value());

        const DescriptorCatalogueEntry* CursorEntry = FindEntry(*Context, CursorActiveIdentity);
        const DescriptorCatalogueEntry* ResultEntry = FindEntry(*Context, "200000");
        MPP_CHECK(CursorEntry != nullptr && ResultEntry != nullptr);

        GraphIR Graph;
        Graph.AddNode({NodeInstanceId(1U), CursorEntry->GetDescriptorIdentifier(), std::nullopt});
        Graph.AddNode({NodeInstanceId(2U), ResultEntry->GetDescriptorIdentifier(), std::nullopt});
        Graph.BindInput(
            NodeInstanceId(2U),
            PinIndex(0U),
            OutputReference{NodeInstanceId(1U), PinIndex(1U)},
            TypeDesc::Boolean());

        const auto Result = GiaExporter::Export(Graph, *Context);
        MPP_CHECK(!Result.has_value());
        MPP_CHECK(HasCode(Result.error(), DiagnosticCode::InvalidGraphIRPinReference));
    }
}

int main()
{
    TestProductionPackageIdentity();
    TestPublicGraphBuilderPreservesReferenceBytes();
    TestSandboxProjectMetadataCanBeSet();
    TestConnectedRuntimePredicate();
    TestInvalidOutputBindingIsRejected();
    return EXIT_SUCCESS;
}
