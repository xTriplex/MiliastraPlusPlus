#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <span>
#include <vector>

#include "gia.pb.h"

#include "MiliastraPlusPlusGiaExporter.h"
#include "MiliastraPlusPlusGiaServerEntityBeyondPackage.h"
#include "MiliastraPlusPlusGraphBuilder.h"

using namespace MiliastraPlusPlus;

#define MPP_SERVER_CHECK(Expression)                                             \
    do                                                                          \
    {                                                                           \
        if (!(Expression))                                                      \
        {                                                                       \
            std::fprintf(stderr, "Check failed at line %d.\n", __LINE__);      \
            std::exit(EXIT_FAILURE);                                            \
        }                                                                       \
    } while (false)

namespace
{
    constexpr std::int64_t GraphIdentifier = 1073741839;
    constexpr std::int64_t UniqueIdentifier = 10010002;
    constexpr std::string_view HandlerMessage = "Miliastra++ entity-created handler ran";

    [[nodiscard]] const GraphNode* FindNode(const NodeGraph& Graph, std::int32_t GenericIdentifier)
    {
        for (const GraphNode& Node : Graph.nodes())
        {
            if (Node.genericid().nodeid() == GenericIdentifier)
            {
                return &Node;
            }
        }
        return nullptr;
    }

    void TestWhenEntityCreatedPrintStringHandler()
    {
        const auto Context = GiaServerEntityBeyondPackage::CreateContext(
            GiaGraphIdentifier(GraphIdentifier),
            "Phase 10.1 Server Entity Created Handler",
            GiaUniqueIdentifier(UniqueIdentifier));
        if (!Context.has_value())
        {
            for (const Diagnostic& Value : Context.error())
            {
                std::fprintf(stderr, "%s: %s\n",
                    Value.ExternalIdentityKey.has_value() ? Value.ExternalIdentityKey->c_str() : "unknown node",
                    Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(Context.has_value());

        const DescriptorCatalogue& Catalogue = Context->GetRegistryContext().GetCatalogue();
        const DescriptorCatalogueEntry* EventEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("71"));
        const DescriptorCatalogueEntry* PrintEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("1"));
        const DescriptorCatalogueEntry* GetIntEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("339"));
        const DescriptorCatalogueEntry* AdditionEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("200"));
        const DescriptorCatalogueEntry* SetIntEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("323"));
        MPP_SERVER_CHECK(EventEntry != nullptr && PrintEntry != nullptr && GetIntEntry != nullptr &&
            AdditionEntry != nullptr && SetIntEntry != nullptr);

        // This C++ handler binds the Server event explicitly and appends its observable action.
        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        auto Counter = Builder.DeclareVariable<std::int64_t>(
            "Counter",
            LiteralValue(LiteralValue::Data{std::int64_t{7}}));
        MPP_SERVER_CHECK(Counter.has_value());
        auto EnemyIndices = Builder.DeclareVariable<std::vector<std::int64_t>>("EnemyIndices");
        auto SpawnTimes = Builder.DeclareVariable<std::vector<double>>("SpawnTimes");
        auto EnemyPrefabs = Builder.DeclareVariable<std::vector<PrefabIdValue>>("EnemyPrefabs");
        auto SpawnPointGuids = Builder.DeclareVariable<std::vector<GuidValue>>("SpawnPointGuids");
        MPP_SERVER_CHECK(EnemyIndices.has_value() && SpawnTimes.has_value() && EnemyPrefabs.has_value() &&
            SpawnPointGuids.has_value());
        auto Handler = Builder.BeginEntry(EventEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(Handler.has_value());
        auto GetCounter = Builder.AddNode(GetIntEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(GetCounter.has_value());
        auto GetCounterBinding = Builder.BindInput<std::string>(*GetCounter, PinIndex(0U),
            ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{std::string("Counter")})));
        if (!GetCounterBinding.has_value())
        {
            for (const Diagnostic& Value : GetCounterBinding.error())
            {
                std::fprintf(stderr, "%s\n", Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(GetCounterBinding.has_value());
        auto CounterValue = Builder.GetOutput<std::int64_t>(*GetCounter, PinIndex(1U));
        MPP_SERVER_CHECK(CounterValue.has_value());
        auto Addition = Builder.AddNode(AdditionEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(Addition.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(*Addition, PinIndex(0U),
            ValueOrExpr<std::int64_t>(*CounterValue)).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(*Addition, PinIndex(1U),
            ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{1}}))).has_value());
        auto IncrementedCounter = Builder.GetOutput<std::int64_t>(*Addition, PinIndex(2U));
        MPP_SERVER_CHECK(IncrementedCounter.has_value());
        auto SetCounter = Builder.AppendExecutionNode(
            Handler->Scope,
            Handler->RootOutput,
            SetIntEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(SetCounter.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::string>(SetCounter->Node, PinIndex(2U),
            ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{std::string("Counter")}))).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(SetCounter->Node, PinIndex(3U),
            ValueOrExpr<std::int64_t>(*IncrementedCounter)).has_value());
        auto Print = Builder.AppendExecutionNode(
            Handler->Scope,
            SetCounter->Output,
            PrintEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(Print.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::string>(
            Print->Node,
            PinIndex(2U),
            ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{std::string(HandlerMessage)}))).has_value());
        MPP_SERVER_CHECK(Builder.EndEntry(std::move(Handler->Scope)).has_value());

        auto SemanticGraph = std::move(Builder).Finalize();
        if (!SemanticGraph.has_value())
        {
            for (const Diagnostic& Value : SemanticGraph.error())
            {
                std::fprintf(stderr, "%s\n", Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(SemanticGraph.has_value());
        auto Encoded = GiaExporter::Export(*SemanticGraph, *Context);
        if (!Encoded.has_value())
        {
            for (const Diagnostic& Value : Encoded.error())
            {
                std::fprintf(stderr, "%s\n", Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(Encoded.has_value());

        const std::span<const std::byte> Artifact = Encoded->GetBytes();
        constexpr std::size_t HeaderBytes = 20U;
        constexpr std::size_t TailBytes = 4U;
        MPP_SERVER_CHECK(Artifact.size() > HeaderBytes + TailBytes);
        const std::size_t PayloadSize = Artifact.size() - HeaderBytes - TailBytes;
        MPP_SERVER_CHECK(PayloadSize <= static_cast<std::size_t>(std::numeric_limits<int>::max()));

        Root Decoded;
        MPP_SERVER_CHECK(Decoded.ParseFromArray(
            Artifact.data() + HeaderBytes,
            static_cast<int>(PayloadSize)));
        MPP_SERVER_CHECK(Decoded.has_graph());

        const GraphUnit& Unit = Decoded.graph();
        MPP_SERVER_CHECK(Unit.has_id());
        MPP_SERVER_CHECK(Unit.id().class_() == GraphUnit::Id::Basic);
        MPP_SERVER_CHECK(Unit.id().type() == GraphUnit::Id::ServerGraph);
        MPP_SERVER_CHECK(Unit.id().id() == GraphIdentifier);
        MPP_SERVER_CHECK(Unit.which() == GraphUnit::EntityNode);
        MPP_SERVER_CHECK(Unit.graphType_case() == GraphUnit::kGraph);
        MPP_SERVER_CHECK(Unit.graph().has_inner());
        MPP_SERVER_CHECK(Unit.graph().inner().has_graph());

        const NodeGraph& ServerGraph = Unit.graph().inner().graph();
        MPP_SERVER_CHECK(ServerGraph.has_id());
        MPP_SERVER_CHECK(ServerGraph.id().class_() == NodeGraph::Id::UserDefined);
        MPP_SERVER_CHECK(ServerGraph.id().type() == NodeGraph::Id::BasicNode);
        MPP_SERVER_CHECK(ServerGraph.id().kind() == NodeGraph::Id::NodeGraph);
        MPP_SERVER_CHECK(ServerGraph.id().id() == GraphIdentifier);
        MPP_SERVER_CHECK(!ServerGraph.has_entryslotindex());
        MPP_SERVER_CHECK(!ServerGraph.has_evaluationinterval());
        MPP_SERVER_CHECK(ServerGraph.nodes_size() == 5);
        MPP_SERVER_CHECK(ServerGraph.graphvalues_size() == 5);
        const ::GraphVariable& CounterRecord = ServerGraph.graphvalues(0);
        MPP_SERVER_CHECK(CounterRecord.name() == "Counter");
        MPP_SERVER_CHECK(CounterRecord.type() == VarType::Integer);
        MPP_SERVER_CHECK(!CounterRecord.exposed());
        MPP_SERVER_CHECK(CounterRecord.structid() == 0);
        MPP_SERVER_CHECK(static_cast<std::int32_t>(CounterRecord.keytype()) == 6);
        MPP_SERVER_CHECK(static_cast<std::int32_t>(CounterRecord.valuetype()) == 6);
        MPP_SERVER_CHECK(CounterRecord.values().class_() == VarBase::IntBase);
        MPP_SERVER_CHECK(CounterRecord.values().alreadysetval());
        MPP_SERVER_CHECK(CounterRecord.values().itemtype().classbase() == VarBase::ItemType::Server);
        MPP_SERVER_CHECK(CounterRecord.values().itemtype().type_server().type() == VarType::Integer);
        MPP_SERVER_CHECK(CounterRecord.values().itemtype().type_server().kind() == VarBase::ItemType::ServerType::Normal);
        MPP_SERVER_CHECK(CounterRecord.values().bint().val() == 7);

        const ::GraphVariable& EnemyIndicesRecord = ServerGraph.graphvalues(1);
        MPP_SERVER_CHECK(EnemyIndicesRecord.name() == "EnemyIndices");
        MPP_SERVER_CHECK(EnemyIndicesRecord.type() == VarType::IntegerList);
        MPP_SERVER_CHECK(EnemyIndicesRecord.values().class_() == VarBase::ArrayBase);
        MPP_SERVER_CHECK(EnemyIndicesRecord.values().alreadysetval());
        MPP_SERVER_CHECK(EnemyIndicesRecord.values().itemtype().classbase() == VarBase::ItemType::Server);
        MPP_SERVER_CHECK(EnemyIndicesRecord.values().itemtype().type_server().type() == VarType::IntegerList);
        MPP_SERVER_CHECK(EnemyIndicesRecord.values().barray().entries_size() == 0);

        const ::GraphVariable& SpawnTimesRecord = ServerGraph.graphvalues(2);
        MPP_SERVER_CHECK(SpawnTimesRecord.name() == "SpawnTimes");
        MPP_SERVER_CHECK(SpawnTimesRecord.type() == VarType::FloatList);
        MPP_SERVER_CHECK(SpawnTimesRecord.values().class_() == VarBase::ArrayBase);
        MPP_SERVER_CHECK(SpawnTimesRecord.values().alreadysetval());
        MPP_SERVER_CHECK(SpawnTimesRecord.values().itemtype().classbase() == VarBase::ItemType::Server);
        MPP_SERVER_CHECK(SpawnTimesRecord.values().itemtype().type_server().type() == VarType::FloatList);
        MPP_SERVER_CHECK(SpawnTimesRecord.values().barray().entries_size() == 0);

        const ::GraphVariable& EnemyPrefabsRecord = ServerGraph.graphvalues(3);
        MPP_SERVER_CHECK(EnemyPrefabsRecord.name() == "EnemyPrefabs");
        MPP_SERVER_CHECK(EnemyPrefabsRecord.type() == VarType::PrefabList);
        MPP_SERVER_CHECK(EnemyPrefabsRecord.values().class_() == VarBase::ArrayBase);
        MPP_SERVER_CHECK(EnemyPrefabsRecord.values().alreadysetval());
        MPP_SERVER_CHECK(EnemyPrefabsRecord.values().itemtype().classbase() == VarBase::ItemType::Server);
        MPP_SERVER_CHECK(EnemyPrefabsRecord.values().itemtype().type_server().type() == VarType::PrefabList);
        MPP_SERVER_CHECK(EnemyPrefabsRecord.values().barray().entries_size() == 0);

        const ::GraphVariable& SpawnPointGuidsRecord = ServerGraph.graphvalues(4);
        MPP_SERVER_CHECK(SpawnPointGuidsRecord.name() == "SpawnPointGuids");
        MPP_SERVER_CHECK(SpawnPointGuidsRecord.type() == VarType::GUIDList);
        MPP_SERVER_CHECK(SpawnPointGuidsRecord.values().class_() == VarBase::ArrayBase);
        MPP_SERVER_CHECK(SpawnPointGuidsRecord.values().alreadysetval());
        MPP_SERVER_CHECK(SpawnPointGuidsRecord.values().itemtype().classbase() == VarBase::ItemType::Server);
        MPP_SERVER_CHECK(SpawnPointGuidsRecord.values().itemtype().type_server().type() == VarType::GUIDList);
        MPP_SERVER_CHECK(SpawnPointGuidsRecord.values().barray().entries_size() == 0);

        const GraphNode* EventNode = FindNode(ServerGraph, 71);
        const GraphNode* PrintNode = FindNode(ServerGraph, 1);
        const GraphNode* GetCounterNode = FindNode(ServerGraph, 337);
        const GraphNode* AdditionNode = FindNode(ServerGraph, 200);
        const GraphNode* SetCounterNode = FindNode(ServerGraph, 323);
        MPP_SERVER_CHECK(EventNode != nullptr && PrintNode != nullptr && GetCounterNode != nullptr &&
            AdditionNode != nullptr && SetCounterNode != nullptr);
        // node_data/node_id.ts assigns 71/71 and 1/1; the pinned IR transform
        // uses the selected node ID as concrete ID and derives the generic ID.
        MPP_SERVER_CHECK(EventNode->genericid().nodeid() == 71);
        MPP_SERVER_CHECK(EventNode->concreteid().nodeid() == 71);
        MPP_SERVER_CHECK(PrintNode->genericid().nodeid() == 1);
        MPP_SERVER_CHECK(PrintNode->concreteid().nodeid() == 1);
        MPP_SERVER_CHECK(GetCounterNode->genericid().nodeid() == 337);
        MPP_SERVER_CHECK(GetCounterNode->concreteid().nodeid() == 339);
        MPP_SERVER_CHECK(AdditionNode->genericid().nodeid() == 200);
        MPP_SERVER_CHECK(AdditionNode->concreteid().nodeid() == 200);
        MPP_SERVER_CHECK(SetCounterNode->genericid().nodeid() == 323);
        MPP_SERVER_CHECK(SetCounterNode->concreteid().nodeid() == 323);
        MPP_SERVER_CHECK(EventNode->concreteid().type() == NodeProperty::Server);
        MPP_SERVER_CHECK(EventNode->genericid().type() == NodeProperty::Server);
        MPP_SERVER_CHECK(PrintNode->concreteid().type() == NodeProperty::Server);
        MPP_SERVER_CHECK(PrintNode->genericid().type() == NodeProperty::Server);
        MPP_SERVER_CHECK(GetCounterNode->concreteid().type() == NodeProperty::Server);
        MPP_SERVER_CHECK(GetCounterNode->genericid().type() == NodeProperty::Server);
        MPP_SERVER_CHECK(SetCounterNode->concreteid().type() == NodeProperty::Server);
        MPP_SERVER_CHECK(SetCounterNode->genericid().type() == NodeProperty::Server);
        MPP_SERVER_CHECK(EventNode->pins_size() == 3);
        MPP_SERVER_CHECK(PrintNode->pins_size() == 3);
        MPP_SERVER_CHECK(GetCounterNode->pins_size() == 2);
        MPP_SERVER_CHECK(AdditionNode->pins_size() == 3);
        MPP_SERVER_CHECK(SetCounterNode->pins_size() == 5);

        MPP_SERVER_CHECK(EventNode->pins(0).i1().kind() == NodePin::Index::OutFlow);
        MPP_SERVER_CHECK(EventNode->pins(0).i1().index() == 0);
        MPP_SERVER_CHECK(EventNode->pins(1).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(EventNode->pins(1).i1().index() == 0);
        MPP_SERVER_CHECK(EventNode->pins(1).type() == 1);
        MPP_SERVER_CHECK(EventNode->pins(2).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(EventNode->pins(2).i1().index() == 1);
        MPP_SERVER_CHECK(EventNode->pins(2).type() == 2);

        const NodePin& PrintFlowInput = PrintNode->pins(0);
        MPP_SERVER_CHECK(PrintFlowInput.i1().kind() == NodePin::Index::InFlow);
        MPP_SERVER_CHECK(PrintFlowInput.i1().index() == 0);

        const NodePin& EventFlowOutput = EventNode->pins(0);
        MPP_SERVER_CHECK(EventFlowOutput.connects_size() == 1);
        MPP_SERVER_CHECK(EventFlowOutput.connects(0).id() == SetCounterNode->nodeindex());
        MPP_SERVER_CHECK(EventFlowOutput.connects(0).connect().kind() == NodePin::Index::InFlow);
        MPP_SERVER_CHECK(EventFlowOutput.connects(0).connect().index() == 0);
        MPP_SERVER_CHECK(EventFlowOutput.connects(0).connect2().kind() == NodePin::Index::InFlow);
        MPP_SERVER_CHECK(EventFlowOutput.connects(0).connect2().index() == 0);

        MPP_SERVER_CHECK(GetCounterNode->pins(0).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(GetCounterNode->pins(0).i1().index() == 0);
        MPP_SERVER_CHECK(GetCounterNode->pins(0).type() == 6);
        MPP_SERVER_CHECK(GetCounterNode->pins(0).value().bstring().val() == "Counter");
        MPP_SERVER_CHECK(GetCounterNode->pins(1).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(GetCounterNode->pins(1).i1().index() == 0);
        MPP_SERVER_CHECK(GetCounterNode->pins(1).type() == 3);
        MPP_SERVER_CHECK(GetCounterNode->pins(1).connects_size() == 0);

        MPP_SERVER_CHECK(AdditionNode->pins(0).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(AdditionNode->pins(0).i1().index() == 0);
        MPP_SERVER_CHECK(AdditionNode->pins(0).type() == VarType::Integer);
        MPP_SERVER_CHECK(AdditionNode->pins(0).connects_size() == 1);
        MPP_SERVER_CHECK(AdditionNode->pins(0).connects(0).id() == GetCounterNode->nodeindex());
        MPP_SERVER_CHECK(AdditionNode->pins(0).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(AdditionNode->pins(0).connects(0).connect().index() == 0);
        MPP_SERVER_CHECK(AdditionNode->pins(1).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(AdditionNode->pins(1).i1().index() == 1);
        MPP_SERVER_CHECK(AdditionNode->pins(1).type() == VarType::Integer);
        MPP_SERVER_CHECK(AdditionNode->pins(1).value().class_() == VarBase::ConcreteBase);
        MPP_SERVER_CHECK(AdditionNode->pins(1).value().alreadysetval());
        MPP_SERVER_CHECK(AdditionNode->pins(1).value().bconcretevalue().indexofconcrete() == 0);
        MPP_SERVER_CHECK(AdditionNode->pins(1).value().bconcretevalue().value().bint().val() == 1);
        MPP_SERVER_CHECK(AdditionNode->pins(2).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(AdditionNode->pins(2).i1().index() == 0);
        MPP_SERVER_CHECK(AdditionNode->pins(2).value().class_() == VarBase::ConcreteBase);
        MPP_SERVER_CHECK(AdditionNode->pins(2).value().bconcretevalue().indexofconcrete() == 0);
        MPP_SERVER_CHECK(AdditionNode->pins(2).connects_size() == 0);

        MPP_SERVER_CHECK(SetCounterNode->pins(0).i1().kind() == NodePin::Index::InFlow);
        MPP_SERVER_CHECK(SetCounterNode->pins(0).i1().index() == 0);
        MPP_SERVER_CHECK(SetCounterNode->pins(1).i1().kind() == NodePin::Index::OutFlow);
        MPP_SERVER_CHECK(SetCounterNode->pins(1).i1().index() == 0);
        MPP_SERVER_CHECK(SetCounterNode->pins(1).connects_size() == 1);
        MPP_SERVER_CHECK(SetCounterNode->pins(1).connects(0).id() == PrintNode->nodeindex());
        MPP_SERVER_CHECK(SetCounterNode->pins(1).connects(0).connect().kind() == NodePin::Index::InFlow);
        MPP_SERVER_CHECK(SetCounterNode->pins(1).connects(0).connect().index() == 0);
        MPP_SERVER_CHECK(SetCounterNode->pins(2).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(SetCounterNode->pins(2).i1().index() == 0);
        MPP_SERVER_CHECK(SetCounterNode->pins(2).type() == 6);
        MPP_SERVER_CHECK(SetCounterNode->pins(2).value().bstring().val() == "Counter");
        MPP_SERVER_CHECK(SetCounterNode->pins(3).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(SetCounterNode->pins(3).i1().index() == 1);
        MPP_SERVER_CHECK(SetCounterNode->pins(3).type() == 3);
        MPP_SERVER_CHECK(SetCounterNode->pins(3).connects_size() == 1);
        MPP_SERVER_CHECK(SetCounterNode->pins(3).connects(0).id() == AdditionNode->nodeindex());
        MPP_SERVER_CHECK(SetCounterNode->pins(3).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(SetCounterNode->pins(3).connects(0).connect().index() == 0);
        MPP_SERVER_CHECK(SetCounterNode->pins(3).connects(0).connect2().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(SetCounterNode->pins(3).connects(0).connect2().index() == 0);
        MPP_SERVER_CHECK(SetCounterNode->pins(4).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(SetCounterNode->pins(4).i1().index() == 2);
        MPP_SERVER_CHECK(SetCounterNode->pins(4).type() == 4);
        MPP_SERVER_CHECK(SetCounterNode->pins(4).value().class_() == VarBase::EnumBase);
        MPP_SERVER_CHECK(SetCounterNode->pins(4).value().itemtype().type_server().type() == VarType::Boolean);
        MPP_SERVER_CHECK(SetCounterNode->pins(4).value().benum().val() == 1);

        const NodePin& PrintFlowOutput = PrintNode->pins(1);
        MPP_SERVER_CHECK(PrintFlowOutput.i1().kind() == NodePin::Index::OutFlow);
        MPP_SERVER_CHECK(PrintFlowOutput.i1().index() == 0);

        const NodePin& PrintStringInput = PrintNode->pins(2);
        MPP_SERVER_CHECK(PrintStringInput.i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(PrintStringInput.i1().index() == 0);
        MPP_SERVER_CHECK(PrintStringInput.type() == 6);
        MPP_SERVER_CHECK(PrintStringInput.value().class_() == VarBase::StringBase);
        MPP_SERVER_CHECK(PrintStringInput.value().itemtype().classbase() == VarBase::ItemType::Server);
        MPP_SERVER_CHECK(PrintStringInput.value().itemtype().type_server().type() == VarType::String);
        MPP_SERVER_CHECK(PrintStringInput.value().bstring().val() == HandlerMessage);
    }

    void TestWaveIndexAndPresetPointQueries()
    {
        const auto Context = GiaServerEntityBeyondPackage::CreateContext(
            GiaGraphIdentifier(GraphIdentifier + 1),
            "Phase 11 Server Wave Index Queries",
            GiaUniqueIdentifier(UniqueIdentifier + 1));
        MPP_SERVER_CHECK(Context.has_value());

        const DescriptorCatalogue& Catalogue = Context->GetRegistryContext().GetCatalogue();
        const auto* RandomEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("257"));
        const auto* PresetEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("271"));
        const auto* TransformEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("270"));
        const auto* GetGuidListEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("343"));
        const auto* GuidListGetEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("131"));
        const auto* GuidListLengthEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("145"));
        MPP_SERVER_CHECK(RandomEntry != nullptr && PresetEntry != nullptr && TransformEntry != nullptr &&
            GetGuidListEntry != nullptr && GuidListGetEntry != nullptr && GuidListLengthEntry != nullptr);

        const GiaBackendNodeMapping* PrefabListGet = Context->GetMappingPackage().FindByExternalIdentity(ExternalNodeIdentity("559"));
        const GiaBackendNodeMapping* PrefabListLength = Context->GetMappingPackage().FindByExternalIdentity(ExternalNodeIdentity("563"));
        const GiaBackendNodeMapping* GetPrefabListVariable =
            Context->GetMappingPackage().FindByExternalIdentity(ExternalNodeIdentity("541"));
        const GiaBackendNodeMapping* Subtraction =
            Context->GetMappingPackage().FindByExternalIdentity(ExternalNodeIdentity("202"));
        MPP_SERVER_CHECK(PrefabListGet != nullptr && PrefabListLength != nullptr &&
            GetPrefabListVariable != nullptr && Subtraction != nullptr);
        MPP_SERVER_CHECK(PrefabListGet->GetPinMappings().size() == 3U);
        MPP_SERVER_CHECK(PrefabListGet->GetPinMappings()[0].GetBackendTypeCode().GetValue() == VarType::PrefabList);
        MPP_SERVER_CHECK(PrefabListGet->GetPinMappings()[2].GetBackendTypeCode().GetValue() == VarType::Prefab);
        MPP_SERVER_CHECK(PrefabListLength->GetPinMappings()[0].GetBackendTypeCode().GetValue() == VarType::PrefabList);
        MPP_SERVER_CHECK(GetPrefabListVariable->GetGenericNodeIdentifier().GetValue() == 337);
        MPP_SERVER_CHECK(GetPrefabListVariable->GetConcreteNodeIdentifier()->GetValue() == 541);
        MPP_SERVER_CHECK(GetPrefabListVariable->GetPinMappings()[1].GetBackendTypeCode().GetValue() == VarType::PrefabList);
        MPP_SERVER_CHECK(Subtraction->GetPinMappings().size() == 3U);
        MPP_SERVER_CHECK(Subtraction->GetPinMappings()[2].GetPinKind() == GiaPinKind::OutputParameter);
        MPP_SERVER_CHECK(Subtraction->GetPinMappings()[0].GetConcreteValueIndex() == 0);
        MPP_SERVER_CHECK(PrefabListGet->GetPinMappings()[0].GetConcreteValueIndex() == 8);
        MPP_SERVER_CHECK(PrefabListGet->GetPinMappings()[2].GetConcreteValueIndex() == 8);
        MPP_SERVER_CHECK(GetPrefabListVariable->GetPinMappings()[1].GetConcreteValueIndex() == 17);

        const GiaBackendNodeMapping* GuidListGetMapping =
            Context->GetMappingPackage().FindByExternalIdentity(ExternalNodeIdentity("131"));
        const GiaBackendNodeMapping* GuidListLengthMapping =
            Context->GetMappingPackage().FindByExternalIdentity(ExternalNodeIdentity("145"));
        const GiaBackendNodeMapping* GetGuidListMapping =
            Context->GetMappingPackage().FindByExternalIdentity(ExternalNodeIdentity("343"));
        MPP_SERVER_CHECK(GuidListGetMapping != nullptr && GuidListLengthMapping != nullptr && GetGuidListMapping != nullptr);
        MPP_SERVER_CHECK(GuidListGetMapping->GetGenericNodeIdentifier().GetValue() == 128);
        MPP_SERVER_CHECK(GuidListGetMapping->GetPinMappings()[0].GetBackendTypeCode().GetValue() == VarType::GUIDList);
        MPP_SERVER_CHECK(GuidListGetMapping->GetPinMappings()[2].GetBackendTypeCode().GetValue() == VarType::GUID);
        MPP_SERVER_CHECK(GuidListLengthMapping->GetGenericNodeIdentifier().GetValue() == 142);
        MPP_SERVER_CHECK(GuidListLengthMapping->GetPinMappings()[0].GetBackendTypeCode().GetValue() == VarType::GUIDList);
        MPP_SERVER_CHECK(GetGuidListMapping->GetGenericNodeIdentifier().GetValue() == 337);
        MPP_SERVER_CHECK(GetGuidListMapping->GetConcreteNodeIdentifier().has_value() &&
            GetGuidListMapping->GetConcreteNodeIdentifier()->GetValue() == 343);
        MPP_SERVER_CHECK(GetGuidListMapping->GetPinMappings()[1].GetBackendTypeCode().GetValue() == VarType::GUIDList);

        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        MPP_SERVER_CHECK(Builder.DeclareVariable<std::vector<GuidValue>>("SpawnPoints").has_value());
        const auto Random = Builder.AddNode(RandomEntry->GetDescriptorIdentifier());
        const auto PresetPoints = Builder.AddNode(PresetEntry->GetDescriptorIdentifier());
        const auto Transform = Builder.AddNode(TransformEntry->GetDescriptorIdentifier());
        const auto GetGuidList = Builder.AddNode(GetGuidListEntry->GetDescriptorIdentifier());
        const auto GuidListGet = Builder.AddNode(GuidListGetEntry->GetDescriptorIdentifier());
        const auto GuidListLength = Builder.AddNode(GuidListLengthEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(Random.has_value() && PresetPoints.has_value() && Transform.has_value() &&
            GetGuidList.has_value() && GuidListGet.has_value() && GuidListLength.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *Random, PinIndex(0U), ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{0}}))).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *Random, PinIndex(1U), ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{4}}))).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *PresetPoints, PinIndex(0U), ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{7}}))).has_value());

        MPP_SERVER_CHECK(Builder.BindInput<std::string>(
            *GetGuidList, PinIndex(0U), ValueOrExpr<std::string>(
                LiteralValue(LiteralValue::Data{std::string("SpawnPoints")}))).has_value());
        const auto SpawnPointList = Builder.GetOutput<std::vector<GuidValue>>(*GetGuidList, PinIndex(1U));
        MPP_SERVER_CHECK(SpawnPointList.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::vector<GuidValue>>(
            *GuidListGet, PinIndex(0U), ValueOrExpr<std::vector<GuidValue>>(*SpawnPointList)).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *GuidListGet, PinIndex(1U), ValueOrExpr<std::int64_t>(
                LiteralValue(LiteralValue::Data{std::int64_t{0}}))).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::vector<GuidValue>>(
            *GuidListLength, PinIndex(0U), ValueOrExpr<std::vector<GuidValue>>(*SpawnPointList)).has_value());

        const auto RandomIndex = Builder.GetOutput<std::int64_t>(*Random, PinIndex(2U));
        MPP_SERVER_CHECK(RandomIndex.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *Transform, PinIndex(0U), ValueOrExpr<std::int64_t>(*RandomIndex)).has_value());
        MPP_SERVER_CHECK(Builder.GetOutput<std::vector<std::int64_t>>(*PresetPoints, PinIndex(1U)).has_value());

        auto SemanticGraph = std::move(Builder).Finalize();
        MPP_SERVER_CHECK(SemanticGraph.has_value());
        auto Encoded = GiaExporter::Export(*SemanticGraph, *Context);
        if (!Encoded.has_value())
        {
            for (const Diagnostic& Value : Encoded.error())
            {
                std::fprintf(stderr, "%s\n", Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(Encoded.has_value());
        const std::span<const std::byte> Artifact = Encoded->GetBytes();
        constexpr std::size_t HeaderBytes = 20U;
        constexpr std::size_t TailBytes = 4U;
        MPP_SERVER_CHECK(Artifact.size() > HeaderBytes + TailBytes);
        Root Decoded;
        MPP_SERVER_CHECK(Decoded.ParseFromArray(
            Artifact.data() + HeaderBytes,
            static_cast<int>(Artifact.size() - HeaderBytes - TailBytes)));
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        const GraphNode* RandomNode = FindNode(Graph, 257);
        const GraphNode* PresetNode = FindNode(Graph, 271);
        const GraphNode* TransformNode = FindNode(Graph, 270);
        MPP_SERVER_CHECK(Graph.nodes_size() == 6);
        MPP_SERVER_CHECK(RandomNode != nullptr && PresetNode != nullptr && TransformNode != nullptr);
        const GraphNode* GetGuidListNode = FindNode(Graph, 337);
        const GraphNode* GuidListGetNode = FindNode(Graph, 128);
        const GraphNode* GuidListLengthNode = FindNode(Graph, 142);
        MPP_SERVER_CHECK(GetGuidListNode != nullptr && GuidListGetNode != nullptr && GuidListLengthNode != nullptr);
        MPP_SERVER_CHECK(GetGuidListNode->concreteid().nodeid() == 343);
        MPP_SERVER_CHECK(GuidListGetNode->concreteid().nodeid() == 131);
        MPP_SERVER_CHECK(GuidListLengthNode->concreteid().nodeid() == 145);
        const NodePin* GuidListOutput = nullptr;
        for (const NodePin& Pin : GetGuidListNode->pins())
        {
            if (Pin.i1().kind() == NodePin::Index::OutParam && Pin.type() == VarType::GUIDList)
            {
                GuidListOutput = &Pin;
                break;
            }
        }
        MPP_SERVER_CHECK(GuidListOutput != nullptr && GuidListOutput->connects_size() == 0);
        MPP_SERVER_CHECK(GuidListGetNode->pins_size() == 3);
        MPP_SERVER_CHECK(GuidListGetNode->pins(0).type() == VarType::GUIDList);
        MPP_SERVER_CHECK(GuidListGetNode->pins(0).connects_size() == 1);
        MPP_SERVER_CHECK(GuidListGetNode->pins(0).connects(0).id() == GetGuidListNode->nodeindex());
        MPP_SERVER_CHECK(GuidListGetNode->pins(0).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(GuidListGetNode->pins(0).connects(0).connect().index() == 0);
        MPP_SERVER_CHECK(GuidListGetNode->pins(0).connects(0).connect2().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(GuidListGetNode->pins(0).connects(0).connect2().index() == 0);
        MPP_SERVER_CHECK(GuidListGetNode->pins(1).type() == VarType::Integer);
        MPP_SERVER_CHECK(GuidListGetNode->pins(1).value().bint().val() == 0);
        MPP_SERVER_CHECK(GuidListGetNode->pins(2).type() == VarType::GUID);
        MPP_SERVER_CHECK(GuidListLengthNode->pins(0).type() == VarType::GUIDList);
        MPP_SERVER_CHECK(GuidListLengthNode->pins(0).connects_size() == 1);
        MPP_SERVER_CHECK(GuidListLengthNode->pins(0).connects(0).id() == GetGuidListNode->nodeindex());
        MPP_SERVER_CHECK(GuidListLengthNode->pins(0).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(GuidListLengthNode->pins(0).connects(0).connect().index() == 0);
        MPP_SERVER_CHECK(GuidListLengthNode->pins(0).connects(0).connect2().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(GuidListLengthNode->pins(0).connects(0).connect2().index() == 0);
        MPP_SERVER_CHECK(RandomNode->concreteid().nodeid() == 257);
        MPP_SERVER_CHECK(RandomNode->pins_size() == 3);
        MPP_SERVER_CHECK(RandomNode->pins(0).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(RandomNode->pins(0).i1().index() == 0);
        MPP_SERVER_CHECK(RandomNode->pins(0).value().bint().val() == 0);
        MPP_SERVER_CHECK(RandomNode->pins(1).i1().index() == 1);
        MPP_SERVER_CHECK(RandomNode->pins(1).value().bint().val() == 4);
        MPP_SERVER_CHECK(PresetNode->pins_size() == 2);
        MPP_SERVER_CHECK(PresetNode->pins(0).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(PresetNode->pins(0).i1().index() == 0);
        MPP_SERVER_CHECK(PresetNode->pins(0).value().bint().val() == 7);
        MPP_SERVER_CHECK(TransformNode->pins_size() == 3);
        MPP_SERVER_CHECK(TransformNode->pins(0).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(TransformNode->pins(0).i1().index() == 0);
        MPP_SERVER_CHECK(TransformNode->pins(0).connects_size() == 1);
        MPP_SERVER_CHECK(TransformNode->pins(0).connects(0).id() == RandomNode->nodeindex());
        MPP_SERVER_CHECK(TransformNode->pins(0).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(TransformNode->pins(0).connects(0).connect().index() == 0);
        MPP_SERVER_CHECK(TransformNode->pins(0).connects(0).connect2().index() == 0);
        MPP_SERVER_CHECK(TransformNode->pins(1).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(TransformNode->pins(1).type() == 12);
        MPP_SERVER_CHECK(TransformNode->pins(2).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(TransformNode->pins(2).i1().index() == 1);
        MPP_SERVER_CHECK(TransformNode->pins(2).type() == 12);
    }

    void TestGuidLookupAndEntityTransform()
    {
        const auto Context = GiaServerEntityBeyondPackage::CreateContext(
            GiaGraphIdentifier(GraphIdentifier + 3),
            "Phase 11 Server Entity Transform Query",
            GiaUniqueIdentifier(UniqueIdentifier + 3));
        MPP_SERVER_CHECK(Context.has_value());

        const DescriptorCatalogue& Catalogue = Context->GetRegistryContext().GetCatalogue();
        const DescriptorCatalogueEntry* GetGuidListEntry =
            Catalogue.FindByExternalIdentity(ExternalNodeIdentity("343"));
        const DescriptorCatalogueEntry* GuidListGetEntry =
            Catalogue.FindByExternalIdentity(ExternalNodeIdentity("131"));
        const DescriptorCatalogueEntry* QueryEntityEntry =
            Catalogue.FindByExternalIdentity(ExternalNodeIdentity("75"));
        const DescriptorCatalogueEntry* TransformEntry =
            Catalogue.FindByExternalIdentity(ExternalNodeIdentity("99"));
        MPP_SERVER_CHECK(GetGuidListEntry != nullptr && GuidListGetEntry != nullptr &&
            QueryEntityEntry != nullptr && TransformEntry != nullptr);

        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        MPP_SERVER_CHECK(Builder.DeclareVariable<std::vector<GuidValue>>("SpawnPointGuids").has_value());
        const auto GetGuidList = Builder.AddNode(GetGuidListEntry->GetDescriptorIdentifier());
        const auto GuidListGet = Builder.AddNode(GuidListGetEntry->GetDescriptorIdentifier());
        const auto QueryEntity = Builder.AddNode(QueryEntityEntry->GetDescriptorIdentifier());
        const auto Transform = Builder.AddNode(TransformEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(GetGuidList.has_value() && GuidListGet.has_value() &&
            QueryEntity.has_value() && Transform.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::string>(
            *GetGuidList,
            PinIndex(0U),
            ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{std::string("SpawnPointGuids")}))).has_value());
        const auto GuidList = Builder.GetOutput<std::vector<GuidValue>>(*GetGuidList, PinIndex(1U));
        MPP_SERVER_CHECK(GuidList.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::vector<GuidValue>>(
            *GuidListGet, PinIndex(0U), ValueOrExpr<std::vector<GuidValue>>(*GuidList)).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *GuidListGet,
            PinIndex(1U),
            ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{0}}))).has_value());
        const auto SpawnPointGuid = Builder.GetOutput<GuidValue>(*GuidListGet, PinIndex(2U));
        MPP_SERVER_CHECK(SpawnPointGuid.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<GuidValue>(
            *QueryEntity, PinIndex(0U), ValueOrExpr<GuidValue>(*SpawnPointGuid)).has_value());
        const auto SpawnPointEntity = Builder.GetOutput<EntityTypeTag>(*QueryEntity, PinIndex(1U));
        MPP_SERVER_CHECK(SpawnPointEntity.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<EntityTypeTag>(
            *Transform, PinIndex(0U), ValueOrExpr<EntityTypeTag>(*SpawnPointEntity)).has_value());
        MPP_SERVER_CHECK(Builder.GetOutput<Vector3Value>(*Transform, PinIndex(1U)).has_value());
        MPP_SERVER_CHECK(Builder.GetOutput<Vector3Value>(*Transform, PinIndex(2U)).has_value());

        auto SemanticGraph = std::move(Builder).Finalize();
        MPP_SERVER_CHECK(SemanticGraph.has_value());
        auto Encoded = GiaExporter::Export(*SemanticGraph, *Context);
        if (!Encoded.has_value())
        {
            for (const Diagnostic& Value : Encoded.error())
            {
                std::fprintf(stderr, "%s\n", Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(Encoded.has_value());
        const std::span<const std::byte> Artifact = Encoded->GetBytes();
        constexpr std::size_t HeaderBytes = 20U;
        constexpr std::size_t TailBytes = 4U;
        MPP_SERVER_CHECK(Artifact.size() > HeaderBytes + TailBytes);
        Root Decoded;
        MPP_SERVER_CHECK(Decoded.ParseFromArray(
            Artifact.data() + HeaderBytes,
            static_cast<int>(Artifact.size() - HeaderBytes - TailBytes)));
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        MPP_SERVER_CHECK(Graph.nodes_size() == 4);
        const GraphNode* GuidListGetNode = FindNode(Graph, 128);
        const GraphNode* QueryEntityNode = FindNode(Graph, 75);
        const GraphNode* TransformNode = FindNode(Graph, 99);
        MPP_SERVER_CHECK(FindNode(Graph, 337) != nullptr && GuidListGetNode != nullptr &&
            QueryEntityNode != nullptr && TransformNode != nullptr);
        MPP_SERVER_CHECK(QueryEntityNode->concreteid().nodeid() == 75);
        MPP_SERVER_CHECK(TransformNode->concreteid().nodeid() == 99);

        const NodePin& GuidInput = QueryEntityNode->pins(0);
        MPP_SERVER_CHECK(GuidInput.type() == VarType::GUID && GuidInput.connects_size() == 1);
        MPP_SERVER_CHECK(GuidInput.connects(0).id() == GuidListGetNode->nodeindex());
        MPP_SERVER_CHECK(GuidInput.connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(GuidInput.connects(0).connect().index() == 0);

        const NodePin& EntityInput = TransformNode->pins(0);
        MPP_SERVER_CHECK(EntityInput.type() == VarType::Entity && EntityInput.connects_size() == 1);
        MPP_SERVER_CHECK(EntityInput.connects(0).id() == QueryEntityNode->nodeindex());
        MPP_SERVER_CHECK(EntityInput.connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(EntityInput.connects(0).connect().index() == 0);
        MPP_SERVER_CHECK(TransformNode->pins(1).type() == VarType::Vector);
        MPP_SERVER_CHECK(TransformNode->pins(1).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(TransformNode->pins(1).i1().index() == 0);
        MPP_SERVER_CHECK(TransformNode->pins(2).type() == VarType::Vector);
        MPP_SERVER_CHECK(TransformNode->pins(2).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(TransformNode->pins(2).i1().index() == 1);
    }

    void TestPrefabListVariableRandomIndexContract()
    {
        const auto Context = GiaServerEntityBeyondPackage::CreateContext(
            GiaGraphIdentifier(GraphIdentifier + 4),
            "Phase 11 Server Prefab List Selection",
            GiaUniqueIdentifier(UniqueIdentifier + 4));
        MPP_SERVER_CHECK(Context.has_value());
        const DescriptorCatalogue& Catalogue = Context->GetRegistryContext().GetCatalogue();
        const auto* GetPrefabListEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("541"));
        const auto* PrefabListLengthEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("563"));
        const auto* SubtractionEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("202"));
        const auto* RandomEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("257"));
        const auto* PrefabListGetEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("559"));
        MPP_SERVER_CHECK(GetPrefabListEntry != nullptr && PrefabListLengthEntry != nullptr &&
            SubtractionEntry != nullptr && RandomEntry != nullptr && PrefabListGetEntry != nullptr);

        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        MPP_SERVER_CHECK(Builder.DeclareVariable<std::vector<PrefabIdValue>>("EnemyPrefabs").has_value());
        const auto GetPrefabList = Builder.AddNode(GetPrefabListEntry->GetDescriptorIdentifier());
        const auto PrefabListLength = Builder.AddNode(PrefabListLengthEntry->GetDescriptorIdentifier());
        const auto Subtraction = Builder.AddNode(SubtractionEntry->GetDescriptorIdentifier());
        const auto Random = Builder.AddNode(RandomEntry->GetDescriptorIdentifier());
        const auto PrefabListGet = Builder.AddNode(PrefabListGetEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(GetPrefabList.has_value() && PrefabListLength.has_value() && Subtraction.has_value() &&
            Random.has_value() && PrefabListGet.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::string>(
            *GetPrefabList,
            PinIndex(0U),
            ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{std::string("EnemyPrefabs")}))).has_value());
        const auto Prefabs = Builder.GetOutput<std::vector<PrefabIdValue>>(*GetPrefabList, PinIndex(1U));
        MPP_SERVER_CHECK(Prefabs.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::vector<PrefabIdValue>>(
            *PrefabListLength, PinIndex(0U), ValueOrExpr<std::vector<PrefabIdValue>>(*Prefabs)).has_value());
        const auto Length = Builder.GetOutput<std::int64_t>(*PrefabListLength, PinIndex(1U));
        MPP_SERVER_CHECK(Length.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *Subtraction, PinIndex(0U), ValueOrExpr<std::int64_t>(*Length)).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *Subtraction,
            PinIndex(1U),
            ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{1}}))).has_value());
        const auto LastIndex = Builder.GetOutput<std::int64_t>(*Subtraction, PinIndex(2U));
        MPP_SERVER_CHECK(LastIndex.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *Random,
            PinIndex(0U),
            ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{0}}))).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *Random, PinIndex(1U), ValueOrExpr<std::int64_t>(*LastIndex)).has_value());
        const auto Index = Builder.GetOutput<std::int64_t>(*Random, PinIndex(2U));
        MPP_SERVER_CHECK(Index.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::vector<PrefabIdValue>>(
            *PrefabListGet, PinIndex(0U), ValueOrExpr<std::vector<PrefabIdValue>>(*Prefabs)).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            *PrefabListGet, PinIndex(1U), ValueOrExpr<std::int64_t>(*Index)).has_value());
        MPP_SERVER_CHECK(Builder.GetOutput<PrefabIdValue>(*PrefabListGet, PinIndex(2U)).has_value());

        auto SemanticGraph = std::move(Builder).Finalize();
        MPP_SERVER_CHECK(SemanticGraph.has_value());
        auto Encoded = GiaExporter::Export(*SemanticGraph, *Context);
        if (!Encoded.has_value())
        {
            for (const Diagnostic& Value : Encoded.error())
            {
                std::fprintf(stderr, "%s\n", Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(Encoded.has_value());
        const std::span<const std::byte> Artifact = Encoded->GetBytes();
        constexpr std::size_t HeaderBytes = 20U;
        constexpr std::size_t TailBytes = 4U;
        Root Decoded;
        MPP_SERVER_CHECK(Artifact.size() > HeaderBytes + TailBytes);
        MPP_SERVER_CHECK(Decoded.ParseFromArray(
            Artifact.data() + HeaderBytes,
            static_cast<int>(Artifact.size() - HeaderBytes - TailBytes)));
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        MPP_SERVER_CHECK(Graph.nodes_size() == 5);
        const GraphNode* GetPrefabListNode = FindNode(Graph, 337);
        const GraphNode* PrefabListLengthNode = FindNode(Graph, 142);
        const GraphNode* SubtractionNode = FindNode(Graph, 202);
        const GraphNode* RandomNode = FindNode(Graph, 257);
        const GraphNode* PrefabListGetNode = FindNode(Graph, 128);
        MPP_SERVER_CHECK(GetPrefabListNode != nullptr && PrefabListLengthNode != nullptr &&
            SubtractionNode != nullptr && RandomNode != nullptr && PrefabListGetNode != nullptr);
        MPP_SERVER_CHECK(GetPrefabListNode->concreteid().nodeid() == 541);
        MPP_SERVER_CHECK(GetPrefabListNode->pins(1).type() == VarType::PrefabList);
        MPP_SERVER_CHECK(PrefabListLengthNode->concreteid().nodeid() == 563);
        MPP_SERVER_CHECK(PrefabListLengthNode->pins(0).type() == VarType::PrefabList);
        MPP_SERVER_CHECK(PrefabListLengthNode->pins(0).connects(0).id() == GetPrefabListNode->nodeindex());
        MPP_SERVER_CHECK(SubtractionNode->concreteid().nodeid() == 202);
        MPP_SERVER_CHECK(SubtractionNode->pins(0).type() == VarType::Integer);
        MPP_SERVER_CHECK(SubtractionNode->pins(0).connects(0).id() == PrefabListLengthNode->nodeindex());
        MPP_SERVER_CHECK(SubtractionNode->pins(1).value().class_() == VarBase::ConcreteBase);
        MPP_SERVER_CHECK(SubtractionNode->pins(1).value().bconcretevalue().indexofconcrete() == 0);
        MPP_SERVER_CHECK(SubtractionNode->pins(1).value().bconcretevalue().value().bint().val() == 1);
        MPP_SERVER_CHECK(RandomNode->pins(0).value().bint().val() == 0);
        MPP_SERVER_CHECK(RandomNode->pins(1).connects(0).id() == SubtractionNode->nodeindex());
        MPP_SERVER_CHECK(PrefabListGetNode->concreteid().nodeid() == 559);
        MPP_SERVER_CHECK(PrefabListGetNode->pins(0).type() == VarType::PrefabList);
        MPP_SERVER_CHECK(PrefabListGetNode->pins(1).connects(0).id() == RandomNode->nodeindex());
        MPP_SERVER_CHECK(PrefabListGetNode->pins(2).type() == VarType::Prefab);
    }

    void TestIntListGraphVariableRead()
    {
        const auto Context = GiaServerEntityBeyondPackage::CreateContext(
            GiaGraphIdentifier(GraphIdentifier + 5),
            "Phase 11 Server Unit Tag List",
            GiaUniqueIdentifier(UniqueIdentifier + 5));
        MPP_SERVER_CHECK(Context.has_value());
        const DescriptorCatalogue& Catalogue = Context->GetRegistryContext().GetCatalogue();
        const DescriptorCatalogueEntry* GetIntListEntry =
            Catalogue.FindByExternalIdentity(ExternalNodeIdentity("344"));
        MPP_SERVER_CHECK(GetIntListEntry != nullptr);

        const GiaBackendNodeMapping* GetIntListMapping =
            Context->GetMappingPackage().FindByExternalIdentity(ExternalNodeIdentity("344"));
        MPP_SERVER_CHECK(GetIntListMapping != nullptr);
        MPP_SERVER_CHECK(GetIntListMapping->GetGenericNodeIdentifier().GetValue() == 337);
        MPP_SERVER_CHECK(GetIntListMapping->GetConcreteNodeIdentifier()->GetValue() == 344);
        MPP_SERVER_CHECK(GetIntListMapping->GetPinMappings().size() == 2U);
        MPP_SERVER_CHECK(GetIntListMapping->GetPinMappings()[0].GetBackendTypeCode().GetValue() == VarType::String);
        MPP_SERVER_CHECK(GetIntListMapping->GetPinMappings()[1].GetBackendTypeCode().GetValue() == VarType::IntegerList);

        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        MPP_SERVER_CHECK(Builder.DeclareVariable<std::vector<std::int64_t>>("UnitTags").has_value());
        const auto GetIntList = Builder.AddNode(GetIntListEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(GetIntList.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::string>(
            *GetIntList,
            PinIndex(0U),
            ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{std::string("UnitTags")}))).has_value());
        MPP_SERVER_CHECK(Builder.GetOutput<std::vector<std::int64_t>>(*GetIntList, PinIndex(1U)).has_value());

        auto SemanticGraph = std::move(Builder).Finalize();
        MPP_SERVER_CHECK(SemanticGraph.has_value());
        auto Encoded = GiaExporter::Export(*SemanticGraph, *Context);
        if (!Encoded.has_value())
        {
            for (const Diagnostic& Value : Encoded.error())
            {
                std::fprintf(stderr, "%s\n", Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(Encoded.has_value());
        const std::span<const std::byte> Artifact = Encoded->GetBytes();
        constexpr std::size_t HeaderBytes = 20U;
        constexpr std::size_t TailBytes = 4U;
        Root Decoded;
        MPP_SERVER_CHECK(Artifact.size() > HeaderBytes + TailBytes);
        MPP_SERVER_CHECK(Decoded.ParseFromArray(
            Artifact.data() + HeaderBytes,
            static_cast<int>(Artifact.size() - HeaderBytes - TailBytes)));
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        MPP_SERVER_CHECK(Graph.nodes_size() == 1);
        MPP_SERVER_CHECK(Graph.graphvalues_size() == 1);
        MPP_SERVER_CHECK(Graph.graphvalues(0).name() == "UnitTags");
        MPP_SERVER_CHECK(Graph.graphvalues(0).type() == VarType::IntegerList);
        MPP_SERVER_CHECK(Graph.graphvalues(0).values().barray().entries_size() == 0);
        const GraphNode* GetIntListNode = FindNode(Graph, 337);
        MPP_SERVER_CHECK(GetIntListNode != nullptr);
        MPP_SERVER_CHECK(GetIntListNode->concreteid().nodeid() == 344);
        MPP_SERVER_CHECK(GetIntListNode->pins_size() == 2);
        MPP_SERVER_CHECK(GetIntListNode->pins(0).type() == VarType::String);
        MPP_SERVER_CHECK(GetIntListNode->pins(0).value().bstring().val() == "UnitTags");
        MPP_SERVER_CHECK(GetIntListNode->pins(1).type() == VarType::IntegerList);
        MPP_SERVER_CHECK(GetIntListNode->pins(1).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(GetIntListNode->pins(1).i1().index() == 0);
    }

    void TestFiniteLoopWireContract()
    {
        const auto Context = GiaServerEntityBeyondPackage::CreateContext(
            GiaGraphIdentifier(GraphIdentifier + 2),
            "Phase 10 Server Finite Loop",
            GiaUniqueIdentifier(UniqueIdentifier + 2));
        MPP_SERVER_CHECK(Context.has_value());

        const DescriptorCatalogue& Catalogue = Context->GetRegistryContext().GetCatalogue();
        const auto* EventEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("71"));
        const auto* LoopEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("5"));
        const auto* BreakEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("6"));
        const auto* BranchEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("2"));
        const auto* GreaterThanEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("232"));
        const auto* PrintEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("1"));
        MPP_SERVER_CHECK(EventEntry != nullptr && LoopEntry != nullptr && BreakEntry != nullptr &&
            BranchEntry != nullptr && GreaterThanEntry != nullptr && PrintEntry != nullptr);

        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        auto Event = Builder.BeginEntry(EventEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(Event.has_value());
        auto Loop = Builder.BeginLoop(Event->Scope, Event->RootOutput, LoopEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(Loop.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            Loop->Node,
            PinIndex(4U),
            ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{2}}))).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(
            Loop->Node,
            PinIndex(5U),
            ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{4}}))).has_value());
        auto BodyPrint = Builder.AppendExecutionNode(Loop->Scope, Loop->BodyOutput, PrintEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(BodyPrint.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::string>(
            BodyPrint->Node,
            PinIndex(2U),
            ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{std::string("tick")}))).has_value());
        auto GreaterThan = Builder.AddNode(GreaterThanEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(GreaterThan.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(*GreaterThan, PinIndex(0U),
            ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{1}}))).has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::int64_t>(*GreaterThan, PinIndex(1U),
            ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{0}}))).has_value());
        auto Condition = Builder.GetOutput<bool>(*GreaterThan, PinIndex(2U));
        MPP_SERVER_CHECK(Condition.has_value());
        auto Branch = Builder.BeginBranch(Loop->Scope, BodyPrint->Output,
            BranchEntry->GetDescriptorIdentifier(), ValueOrExpr<bool>(*Condition));
        MPP_SERVER_CHECK(Branch.has_value());
        std::vector<BranchArmOutcome> BranchOutcomes;
        for (const BranchArm ArmKind : {BranchArm::True, BranchArm::False})
        {
            auto Arm = Builder.BeginArm(Branch->Scope, ArmKind);
            MPP_SERVER_CHECK(Arm.has_value());
            auto BreakNode = Builder.AppendExecutionNode(Arm->Scope, Arm->ArmOutput, BreakEntry->GetDescriptorIdentifier());
            MPP_SERVER_CHECK(BreakNode.has_value());
            MPP_SERVER_CHECK(Builder.Break(Loop->Scope, BreakNode->Output).has_value());
            auto Outcome = Builder.EndArm(std::move(Arm->Scope), NoContinuation{});
            MPP_SERVER_CHECK(Outcome.has_value());
            BranchOutcomes.push_back(std::move(*Outcome));
        }
        auto BranchOutcome = Builder.EndBranch(
            std::move(Branch->Scope), std::move(BranchOutcomes[0]), std::move(BranchOutcomes[1]));
        MPP_SERVER_CHECK(BranchOutcome.has_value() && BranchOutcome->GetLiveArmCount() == 0U);
        auto LoopResult = Builder.EndLoop(std::move(Loop->Scope));
        MPP_SERVER_CHECK(LoopResult.has_value() && LoopResult->ExitOutput.has_value());
        auto AfterLoop = Builder.AppendExecutionNode(Event->Scope, *LoopResult->ExitOutput, PrintEntry->GetDescriptorIdentifier());
        MPP_SERVER_CHECK(AfterLoop.has_value());
        MPP_SERVER_CHECK(Builder.BindInput<std::string>(
            AfterLoop->Node,
            PinIndex(2U),
            ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{std::string("done")}))).has_value());
        MPP_SERVER_CHECK(Builder.EndEntry(std::move(Event->Scope)).has_value());

        auto SemanticGraph = std::move(Builder).Finalize();
        if (!SemanticGraph.has_value())
        {
            for (const Diagnostic& Value : SemanticGraph.error())
            {
                std::fprintf(stderr, "%s\n", Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(SemanticGraph.has_value());
        auto Encoded = GiaExporter::Export(*SemanticGraph, *Context);
        if (!Encoded.has_value())
        {
            for (const Diagnostic& Value : Encoded.error())
            {
                std::fprintf(stderr, "%s\n", Value.Message.c_str());
            }
        }
        MPP_SERVER_CHECK(Encoded.has_value());

        const std::span<const std::byte> Artifact = Encoded->GetBytes();
        constexpr std::size_t HeaderBytes = 20U;
        constexpr std::size_t TailBytes = 4U;
        MPP_SERVER_CHECK(Artifact.size() > HeaderBytes + TailBytes);
        Root Decoded;
        MPP_SERVER_CHECK(Decoded.ParseFromArray(
            Artifact.data() + HeaderBytes,
            static_cast<int>(Artifact.size() - HeaderBytes - TailBytes)));
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        const GraphNode* LoopNode = FindNode(Graph, 5);
        const GraphNode* BranchNode = FindNode(Graph, 2);
        const GraphNode* GreaterThanNode = FindNode(Graph, 232);
        std::vector<const GraphNode*> BreakGraphNodes;
        for (const GraphNode& Node : Graph.nodes())
        {
            if (Node.genericid().nodeid() == 6) BreakGraphNodes.push_back(&Node);
        }
        const GraphNode* BodyPrintNode = nullptr;
        const GraphNode* ExitPrintNode = nullptr;
        for (const GraphNode& Node : Graph.nodes())
        {
            if (Node.concreteid().nodeid() == 1 && Node.pins_size() >= 3)
            {
                const std::string& Text = Node.pins(2).value().bstring().val();
                if (Text == "tick") BodyPrintNode = &Node;
                if (Text == "done") ExitPrintNode = &Node;
            }
        }
        MPP_SERVER_CHECK(Graph.nodes_size() == 8);
        MPP_SERVER_CHECK(LoopNode != nullptr && BranchNode != nullptr && GreaterThanNode != nullptr &&
            BreakGraphNodes.size() == 2U && BodyPrintNode != nullptr && ExitPrintNode != nullptr);
        MPP_SERVER_CHECK(LoopNode->genericid().nodeid() == 5 && LoopNode->concreteid().nodeid() == 5);
        MPP_SERVER_CHECK(LoopNode->pins_size() == 7);
        MPP_SERVER_CHECK(LoopNode->pins(0).i1().kind() == NodePin::Index::InFlow);
        MPP_SERVER_CHECK(LoopNode->pins(0).i1().index() == 0);
        MPP_SERVER_CHECK(LoopNode->pins(1).i1().kind() == NodePin::Index::InFlow);
        MPP_SERVER_CHECK(LoopNode->pins(1).i1().index() == 1);
        MPP_SERVER_CHECK(LoopNode->pins(2).i1().kind() == NodePin::Index::OutFlow);
        MPP_SERVER_CHECK(LoopNode->pins(2).i1().index() == 0);
        MPP_SERVER_CHECK(LoopNode->pins(3).i1().kind() == NodePin::Index::OutFlow);
        MPP_SERVER_CHECK(LoopNode->pins(3).i1().index() == 1);
        MPP_SERVER_CHECK(LoopNode->pins(4).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(LoopNode->pins(4).i1().index() == 0);
        MPP_SERVER_CHECK(LoopNode->pins(4).value().bint().val() == 2);
        MPP_SERVER_CHECK(LoopNode->pins(5).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(LoopNode->pins(5).i1().index() == 1);
        MPP_SERVER_CHECK(LoopNode->pins(5).value().bint().val() == 4);
        MPP_SERVER_CHECK(LoopNode->pins(6).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(LoopNode->pins(6).i1().index() == 0);
        MPP_SERVER_CHECK(LoopNode->pins(3).connects_size() == 1);
        MPP_SERVER_CHECK(LoopNode->pins(3).connects(0).id() == ExitPrintNode->nodeindex());
        MPP_SERVER_CHECK(BodyPrintNode->pins(1).connects_size() == 1);
        MPP_SERVER_CHECK(BodyPrintNode->pins(1).connects(0).id() == BranchNode->nodeindex());
        MPP_SERVER_CHECK(BranchNode->pins_size() == 4);
        MPP_SERVER_CHECK(BranchNode->pins(0).i1().kind() == NodePin::Index::InFlow);
        MPP_SERVER_CHECK(BranchNode->pins(0).i1().index() == 0);
        MPP_SERVER_CHECK(BranchNode->pins(1).i1().kind() == NodePin::Index::OutFlow);
        MPP_SERVER_CHECK(BranchNode->pins(1).i1().index() == 0);
        MPP_SERVER_CHECK(BranchNode->pins(1).connects_size() == 1);
        MPP_SERVER_CHECK(BranchNode->pins(2).i1().kind() == NodePin::Index::OutFlow);
        MPP_SERVER_CHECK(BranchNode->pins(2).i1().index() == 1);
        MPP_SERVER_CHECK(BranchNode->pins(2).connects_size() == 1);
        MPP_SERVER_CHECK(BranchNode->pins(3).i1().kind() == NodePin::Index::InParam);
        MPP_SERVER_CHECK(BranchNode->pins(3).i1().index() == 0);
        MPP_SERVER_CHECK(BranchNode->pins(3).connects_size() == 1);
        MPP_SERVER_CHECK(BranchNode->pins(3).connects(0).id() == GreaterThanNode->nodeindex());
        MPP_SERVER_CHECK(BranchNode->pins(3).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(BranchNode->pins(3).connects(0).connect().index() == 0);
        MPP_SERVER_CHECK(GreaterThanNode->pins(0).value().class_() == VarBase::ConcreteBase);
        MPP_SERVER_CHECK(GreaterThanNode->pins(0).value().bconcretevalue().value().bint().val() == 1);
        MPP_SERVER_CHECK(GreaterThanNode->pins(1).value().class_() == VarBase::ConcreteBase);
        MPP_SERVER_CHECK(GreaterThanNode->pins(1).value().bconcretevalue().value().bint().val() == 0);
        MPP_SERVER_CHECK(GreaterThanNode->pins(2).i1().kind() == NodePin::Index::OutParam);
        MPP_SERVER_CHECK(GreaterThanNode->pins(2).type() == 4);
        for (const GraphNode* BreakGraphNode : BreakGraphNodes)
        {
            MPP_SERVER_CHECK(BreakGraphNode->pins(1).connects_size() == 1);
            MPP_SERVER_CHECK(BreakGraphNode->pins(1).connects(0).id() == LoopNode->nodeindex());
            MPP_SERVER_CHECK(BreakGraphNode->pins(1).connects(0).connect().kind() == NodePin::Index::InFlow);
            MPP_SERVER_CHECK(BreakGraphNode->pins(1).connects(0).connect().index() == 1);
            MPP_SERVER_CHECK(BreakGraphNode->pins(1).connects(0).connect2().index() == 1);
        }
    }

}

int main()
{
    TestWhenEntityCreatedPrintStringHandler();
    TestWaveIndexAndPresetPointQueries();
    TestGuidLookupAndEntityTransform();
    TestPrefabListVariableRandomIndexContract();
    TestIntListGraphVariableRead();
    TestFiniteLoopWireContract();
    return 0;
}
