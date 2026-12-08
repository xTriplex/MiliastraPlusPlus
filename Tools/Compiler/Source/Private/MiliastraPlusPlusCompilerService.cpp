#include "MiliastraPlusPlusCompilerService.h"

#include <MiliastraPlusPlusGiaClientBooleanFilterBeyondPackage.h>
#include <MiliastraPlusPlusGiaServerEntityBeyondPackage.h>
#include <MiliastraPlusPlusGraphBuilder.h>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace MiliastraPlusPlus::SourceCompilation
{
    namespace
    {
        constexpr std::string_view ResultNodeExternalIdentity = "200000";
        constexpr std::string_view CursorActiveNodeExternalIdentity = "200284";
        constexpr std::string_view LogicalNotNodeExternalIdentity = "200003";

        [[nodiscard]] DiagnosticCollection MakeLoweringDiagnostic(std::string Message)
        {
            return DiagnosticCollection{Diagnostic{
                .Severity = DiagnosticSeverity::Error,
                .Code = DiagnosticCode::InvalidExecutionReachability,
                .Message = std::move(Message)
            }};
        }
    }

    std::expected<ClientFilterCompilation, DiagnosticCollection> CompilerService::CompileClientFilter(
        ClientFilterRequest Request)
    {
        const auto Context = GiaClientBooleanFilterBeyondPackage::CreateContext(
            Request.GraphIdentifier,
            std::move(Request.GraphName),
            Request.UniqueIdentifier,
            Request.LevelIdentifier,
            Request.TimestampSeconds,
            std::move(Request.AssetFileName));
        if (!Context.has_value())
        {
            return std::unexpected(Context.error());
        }

        const DescriptorCatalogueEntry* ResultEntry = Context->GetRegistryContext().GetCatalogue().FindByExternalIdentity(
            ExternalNodeIdentity(std::string(ResultNodeExternalIdentity)));
        if (ResultEntry == nullptr)
        {
            return std::unexpected(DiagnosticCollection{});
        }

        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        std::optional<Output<bool>> FilterValueOutput;
        if (Request.ReturnValue.Kind == BooleanValueKind::CursorActive ||
            Request.ReturnValue.Kind == BooleanValueKind::NotCursorActive)
        {
            const DescriptorCatalogueEntry* CursorEntry = Context->GetRegistryContext().GetCatalogue().FindByExternalIdentity(
                ExternalNodeIdentity(std::string(CursorActiveNodeExternalIdentity)));
            if (CursorEntry == nullptr)
            {
                return std::unexpected(DiagnosticCollection{});
            }

            const auto CursorNode = Builder.AddNode(CursorEntry->GetDescriptorIdentifier());
            if (!CursorNode.has_value())
            {
                return std::unexpected(CursorNode.error());
            }
            const auto OutputValue = Builder.GetOutput<bool>(*CursorNode, PinIndex(0U));
            if (!OutputValue.has_value())
            {
                return std::unexpected(OutputValue.error());
            }
            FilterValueOutput = *OutputValue;
            if (Request.ReturnValue.Kind == BooleanValueKind::NotCursorActive)
            {
                const DescriptorCatalogueEntry* NotEntry = Context->GetRegistryContext().GetCatalogue().FindByExternalIdentity(
                    ExternalNodeIdentity(std::string(LogicalNotNodeExternalIdentity)));
                if (NotEntry == nullptr)
                {
                    return std::unexpected(DiagnosticCollection{});
                }

                const auto NotNode = Builder.AddNode(NotEntry->GetDescriptorIdentifier());
                if (!NotNode.has_value())
                {
                    return std::unexpected(NotNode.error());
                }
                const auto NotBinding = Builder.BindInput<bool>(
                    *NotNode,
                    PinIndex(0U),
                    ValueOrExpr<bool>(*FilterValueOutput));
                if (!NotBinding.has_value())
                {
                    return std::unexpected(NotBinding.error());
                }
                const auto NotOutput = Builder.GetOutput<bool>(*NotNode, PinIndex(1U));
                if (!NotOutput.has_value())
                {
                    return std::unexpected(NotOutput.error());
                }
                FilterValueOutput = *NotOutput;
            }
        }
        else if (Request.ReturnValue.Kind != BooleanValueKind::Literal)
        {
            return std::unexpected(DiagnosticCollection{});
        }

        const auto ResultNode = Builder.AddNode(ResultEntry->GetDescriptorIdentifier());
        if (!ResultNode.has_value())
        {
            return std::unexpected(ResultNode.error());
        }

        std::expected<void, DiagnosticCollection> Binding = std::unexpected(DiagnosticCollection{});
        if (FilterValueOutput.has_value())
        {
            Binding = Builder.BindInput<bool>(*ResultNode, PinIndex(0U), ValueOrExpr<bool>(*FilterValueOutput));
        }
        else
        {
            Binding = Builder.BindInput<bool>(
                *ResultNode,
                PinIndex(0U),
                ValueOrExpr<bool>(LiteralValue(LiteralValue::Data{Request.ReturnValue.Literal})));
        }
        if (!Binding.has_value())
        {
            return std::unexpected(Binding.error());
        }

        auto Graph = std::move(Builder).Finalize();
        if (!Graph.has_value())
        {
            return std::unexpected(Graph.error());
        }

        auto Artifact = GiaExporter::Export(*Graph, *Context);
        if (!Artifact.has_value())
        {
            return std::unexpected(Artifact.error());
        }

        return ClientFilterCompilation{std::move(*Graph), std::move(*Artifact)};
    }

    std::expected<ServerEntityEventCompilation, DiagnosticCollection> CompilerService::CompileServerEntityEvent(
        ServerEntityEventRequest Request)
    {
        const auto Context = GiaServerEntityBeyondPackage::CreateContext(
            Request.GraphIdentifier,
            std::move(Request.GraphName),
            Request.UniqueIdentifier,
            Request.LevelIdentifier,
            Request.TimestampSeconds,
            std::move(Request.AssetFileName));
        if (!Context.has_value())
        {
            return std::unexpected(Context.error());
        }

        const DescriptorCatalogue& Catalogue = Context->GetRegistryContext().GetCatalogue();
        const bool IsMonitorSignal = Request.EventName == "MonitorSignal";
        const bool IsTimerTriggered = Request.EventName == "TimerTriggered";
        const bool HasLoopBreak = std::any_of(
            Request.Operations.begin(), Request.Operations.end(), [](const ServerEntityOperation& Operation)
            {
                const auto* End = std::get_if<ServerCountedLoopEnd>(&Operation);
                return End != nullptr && End->Transfer == ServerCountedLoopTransferKind::Break;
            });
        if (Request.EventName != "EntityCreated" && !IsMonitorSignal && !IsTimerTriggered)
        {
            return std::unexpected(DiagnosticCollection{});
        }
        if (IsMonitorSignal && Request.SignalName.empty())
        {
            return std::unexpected(DiagnosticCollection{});
        }
        const DescriptorCatalogueEntry* EventEntry = Catalogue.FindByExternalIdentity(
            ExternalNodeIdentity(IsMonitorSignal ? "300001" : IsTimerTriggered ? "83" : "71"));
        const DescriptorCatalogueEntry* PrintEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("1"));
        const DescriptorCatalogueEntry* StartTimerEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("79"));
        const DescriptorCatalogueEntry* FiniteLoopEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("5"));
        const DescriptorCatalogueEntry* LoopBreakEntry = HasLoopBreak
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("6")) : nullptr;
        const DescriptorCatalogueEntry* BranchEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("2"));
        const DescriptorCatalogueEntry* GetIntegerEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("339"));
        const DescriptorCatalogueEntry* GreaterThanEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("232"));
        const DescriptorCatalogueEntry* AddIntegerEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("200"));
        const DescriptorCatalogueEntry* SetIntegerEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("323"));
        const DescriptorCatalogueEntry* GetFloatListEntry = Catalogue.FindByExternalIdentity(ExternalNodeIdentity("346"));
        const bool HasSpawnOperation = std::any_of(
            Request.Operations.begin(), Request.Operations.end(), [](const ServerEntityOperation& Operation)
            {
                return std::holds_alternative<ServerSpawnRandomPrefabFromLists>(Operation);
            });
        const DescriptorCatalogueEntry* GetPrefabListVariableEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("541")) : nullptr;
        const DescriptorCatalogueEntry* GetGuidListVariableEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("343")) : nullptr;
        const DescriptorCatalogueEntry* GetIntListVariableEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("344")) : nullptr;
        const DescriptorCatalogueEntry* GetPrefabListLengthEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("563")) : nullptr;
        const DescriptorCatalogueEntry* GetPrefabListItemEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("559")) : nullptr;
        const DescriptorCatalogueEntry* GetGuidListLengthEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("145")) : nullptr;
        const DescriptorCatalogueEntry* GetGuidListItemEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("131")) : nullptr;
        const DescriptorCatalogueEntry* SubtractIntegerEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("202")) : nullptr;
        const DescriptorCatalogueEntry* RandomIntegerEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("257")) : nullptr;
        const DescriptorCatalogueEntry* QueryEntityByGuidEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("75")) : nullptr;
        const DescriptorCatalogueEntry* EntityTransformEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("99")) : nullptr;
        const DescriptorCatalogueEntry* CreatePrefabEntry = HasSpawnOperation
            ? Catalogue.FindByExternalIdentity(ExternalNodeIdentity("252")) : nullptr;
        if (EventEntry == nullptr || PrintEntry == nullptr || StartTimerEntry == nullptr || FiniteLoopEntry == nullptr ||
            (HasLoopBreak && LoopBreakEntry == nullptr) || BranchEntry == nullptr || GetIntegerEntry == nullptr ||
            GetFloatListEntry == nullptr || GreaterThanEntry == nullptr ||
            AddIntegerEntry == nullptr || SetIntegerEntry == nullptr || Request.Operations.empty() ||
            (HasSpawnOperation && (GetPrefabListVariableEntry == nullptr || GetGuidListVariableEntry == nullptr ||
                GetIntListVariableEntry == nullptr || GetPrefabListLengthEntry == nullptr || GetPrefabListItemEntry == nullptr ||
                GetGuidListLengthEntry == nullptr || GetGuidListItemEntry == nullptr || SubtractIntegerEntry == nullptr ||
                RandomIntegerEntry == nullptr || QueryEntityByGuidEntry == nullptr || EntityTransformEntry == nullptr ||
                CreatePrefabEntry == nullptr)))
        {
            return std::unexpected(DiagnosticCollection{});
        }

        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        auto Handler = Builder.BeginEntry(EventEntry->GetDescriptorIdentifier());
        if (!Handler.has_value())
        {
            return std::unexpected(Handler.error());
        }

        if (IsMonitorSignal)
        {
            auto SignalBinding = Builder.BindInput<std::string>(
                Handler->Root,
                PinIndex(4U),
                ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Request.SignalName})));
            if (!SignalBinding.has_value())
            {
                return std::unexpected(SignalBinding.error());
            }
        }

        ExecutionHandle PreviousOutput = Handler->RootOutput;
        std::unordered_map<std::string, std::int32_t> DeclaredIntegers;
        std::unordered_map<std::int32_t, ValueOrExpr<std::int64_t>> LocalIntegers;
        for (std::size_t OperationIndex = 0U; OperationIndex < Request.Operations.size(); ++OperationIndex)
        {
            const ServerEntityOperation& Operation = Request.Operations[OperationIndex];
            if (std::holds_alternative<ServerHandlerReturn>(Operation))
            {
                break;
            }
            if (const ServerLocalIntegerDeclaration* Local = std::get_if<ServerLocalIntegerDeclaration>(&Operation))
            {
                if (Local->Identifier <= 0 || LocalIntegers.contains(Local->Identifier))
                {
                    return std::unexpected(MakeLoweringDiagnostic("A Server local integer declaration has an invalid or duplicate identity."));
                }
                if (Local->PersistentName.empty())
                {
                    LocalIntegers.emplace(Local->Identifier, ValueOrExpr<std::int64_t>(
                        LiteralValue(LiteralValue::Data{static_cast<std::int64_t>(Local->InitialValue)})));
                    continue;
                }

                const auto Existing = DeclaredIntegers.find(Local->PersistentName);
                if (Existing == DeclaredIntegers.end())
                {
                    auto Variable = Builder.DeclareVariable<std::int64_t>(
                        Local->PersistentName,
                        LiteralValue(LiteralValue::Data{static_cast<std::int64_t>(Local->InitialValue)}));
                    if (!Variable.has_value())
                    {
                        return std::unexpected(Variable.error());
                    }
                    DeclaredIntegers.emplace(Local->PersistentName, Local->InitialValue);
                }
                else if (Existing->second != Local->InitialValue)
                {
                    return std::unexpected(MakeLoweringDiagnostic(
                        "Persistent integer '" + Local->PersistentName + "' uses inconsistent initial values."));
                }

                auto GetValue = Builder.AddNode(GetIntegerEntry->GetDescriptorIdentifier());
                if (!GetValue.has_value())
                {
                    return std::unexpected(GetValue.error());
                }
                auto NameBinding = Builder.BindInput<std::string>(
                    *GetValue,
                    PinIndex(0U),
                    ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Local->PersistentName})));
                if (!NameBinding.has_value())
                {
                    return std::unexpected(NameBinding.error());
                }
                auto Value = Builder.GetOutput<std::int64_t>(*GetValue, PinIndex(1U));
                if (!Value.has_value())
                {
                    return std::unexpected(Value.error());
                }
                LocalIntegers.emplace(Local->Identifier, ValueOrExpr<std::int64_t>(*Value));
                continue;
            }
            if (const ServerLocalIntegerAlias* Alias = std::get_if<ServerLocalIntegerAlias>(&Operation))
            {
                const auto Source = LocalIntegers.find(Alias->SourceIdentifier);
                if (Alias->DestinationIdentifier <= 0 || Source == LocalIntegers.end())
                {
                    return std::unexpected(MakeLoweringDiagnostic("A Server local integer copy refers to an unknown local."));
                }
                if (!LocalIntegers.contains(Alias->DestinationIdentifier))
                {
                    LocalIntegers.emplace(Alias->DestinationIdentifier, Source->second);
                }
                else
                {
                    LocalIntegers.insert_or_assign(Alias->DestinationIdentifier, Source->second);
                }
                continue;
            }
            if (const ServerLocalIntegerAddition* Addition = std::get_if<ServerLocalIntegerAddition>(&Operation))
            {
                const auto ExistingLocal = LocalIntegers.find(Addition->Identifier);
                if (ExistingLocal == LocalIntegers.end())
                {
                    return std::unexpected(MakeLoweringDiagnostic("A Server local integer update refers to an unknown local."));
                }
                auto Add = Builder.AddNode(AddIntegerEntry->GetDescriptorIdentifier());
                if (!Add.has_value())
                {
                    return std::unexpected(Add.error());
                }
                auto Left = Builder.BindInput<std::int64_t>(*Add, PinIndex(0U), ExistingLocal->second);
                auto Right = Builder.BindInput<std::int64_t>(
                    *Add,
                    PinIndex(1U),
                    ValueOrExpr<std::int64_t>(LiteralValue(
                        LiteralValue::Data{static_cast<std::int64_t>(Addition->Amount)})));
                if (!Left.has_value() || !Right.has_value())
                {
                    return std::unexpected(!Left.has_value() ? Left.error() : Right.error());
                }
                auto Result = Builder.GetOutput<std::int64_t>(*Add, PinIndex(2U));
                if (!Result.has_value())
                {
                    return std::unexpected(Result.error());
                }
                ExistingLocal->second = ValueOrExpr<std::int64_t>(*Result);
                continue;
            }
            if (const ServerPersistentIntegerWrite* Write = std::get_if<ServerPersistentIntegerWrite>(&Operation))
            {
                const auto Declared = DeclaredIntegers.find(Write->Name);
                const auto Value = LocalIntegers.find(Write->ValueIdentifier);
                if (Declared == DeclaredIntegers.end() || Value == LocalIntegers.end())
                {
                    return std::unexpected(MakeLoweringDiagnostic(
                        "WritePersistentInteger requires a local value and a persistent integer declared by ReadPersistentInteger."));
                }
                auto Set = Builder.AppendExecutionNode(
                    Handler->Scope,
                    PreviousOutput,
                    SetIntegerEntry->GetDescriptorIdentifier());
                if (!Set.has_value())
                {
                    return std::unexpected(Set.error());
                }
                auto NameBinding = Builder.BindInput<std::string>(
                    Set->Node,
                    PinIndex(2U),
                    ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Write->Name})));
                auto ValueBinding = Builder.BindInput<std::int64_t>(Set->Node, PinIndex(3U), Value->second);
                if (!NameBinding.has_value() || !ValueBinding.has_value())
                {
                    return std::unexpected(!NameBinding.has_value() ? NameBinding.error() : ValueBinding.error());
                }
                PreviousOutput = Set->Output;
                continue;
            }
            if (const ServerIntegerGreaterBranchBegin* BranchBegin = std::get_if<ServerIntegerGreaterBranchBegin>(&Operation))
            {
                if (OperationIndex + 4U >= Request.Operations.size())
                {
                    return std::unexpected(MakeLoweringDiagnostic("The persistent integer branch is missing its closing operations."));
                }
                const auto* TrueAction = std::get_if<ServerPrintAction>(&Request.Operations[OperationIndex + 1U]);
                const auto* TrueReturn = std::get_if<ServerBranchReturn>(&Request.Operations[OperationIndex + 1U]);
                const auto* ElseMarker = std::get_if<ServerBranchElse>(&Request.Operations[OperationIndex + 2U]);
                const auto* FalseAction = std::get_if<ServerPrintAction>(&Request.Operations[OperationIndex + 3U]);
                const auto* FalseReturn = std::get_if<ServerBranchReturn>(&Request.Operations[OperationIndex + 3U]);
                const auto* EndMarker = std::get_if<ServerBranchEnd>(&Request.Operations[OperationIndex + 4U]);
                const auto* ContinuationAction = OperationIndex + 5U < Request.Operations.size()
                    ? std::get_if<ServerPrintAction>(&Request.Operations[OperationIndex + 5U])
                    : nullptr;
                const auto* HandlerReturn = OperationIndex + 5U < Request.Operations.size()
                    ? std::get_if<ServerHandlerReturn>(&Request.Operations[OperationIndex + 5U])
                    : nullptr;
                if ((TrueAction == nullptr) == (TrueReturn == nullptr) || ElseMarker == nullptr ||
                    (FalseAction == nullptr) == (FalseReturn == nullptr) || EndMarker == nullptr ||
                    (EndMarker->LiveArmMask & ~3U) != 0U)
                {
                    return std::unexpected(MakeLoweringDiagnostic("The persistent integer branch operations are malformed."));
                }
                if (OperationIndex + 5U < Request.Operations.size() &&
                    ContinuationAction == nullptr && HandlerReturn == nullptr)
                {
                    return std::unexpected(MakeLoweringDiagnostic("Only PrintString is supported as the first operation after a persistent integer branch."));
                }

                std::optional<ValueOrExpr<std::int64_t>> BranchValue;
                if (BranchBegin->LocalIdentifier.has_value())
                {
                    const auto LocalValue = LocalIntegers.find(*BranchBegin->LocalIdentifier);
                    if (LocalValue == LocalIntegers.end())
                    {
                        return std::unexpected(MakeLoweringDiagnostic("A Server branch refers to an unknown local integer."));
                    }
                    BranchValue = LocalValue->second;
                }
                const auto Existing = DeclaredIntegers.find(BranchBegin->Name);
                if (!BranchBegin->LocalIdentifier.has_value() && Existing == DeclaredIntegers.end())
                {
                    auto Variable = Builder.DeclareVariable<std::int64_t>(
                        BranchBegin->Name,
                        LiteralValue(LiteralValue::Data{static_cast<std::int64_t>(BranchBegin->InitialValue)}));
                    if (!Variable.has_value())
                    {
                        return std::unexpected(Variable.error());
                    }
                    DeclaredIntegers.emplace(BranchBegin->Name, BranchBegin->InitialValue);
                }
                else if (!BranchBegin->LocalIdentifier.has_value() && Existing->second != BranchBegin->InitialValue)
                {
                    return std::unexpected(MakeLoweringDiagnostic(
                        "Persistent integer '" + BranchBegin->Name + "' uses inconsistent initial values."));
                }

                if (!BranchValue.has_value())
                {
                    auto CurrentValueNode = Builder.AddNode(GetIntegerEntry->GetDescriptorIdentifier());
                    if (!CurrentValueNode.has_value())
                    {
                        return std::unexpected(CurrentValueNode.error());
                    }
                    auto NameBinding = Builder.BindInput<std::string>(
                        *CurrentValueNode,
                        PinIndex(0U),
                        ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{BranchBegin->Name})));
                    if (!NameBinding.has_value())
                    {
                        return std::unexpected(NameBinding.error());
                    }
                    auto CurrentValue = Builder.GetOutput<std::int64_t>(*CurrentValueNode, PinIndex(1U));
                    if (!CurrentValue.has_value())
                    {
                        return std::unexpected(CurrentValue.error());
                    }
                    BranchValue = ValueOrExpr<std::int64_t>(*CurrentValue);
                }

                auto ComparisonNode = Builder.AddNode(GreaterThanEntry->GetDescriptorIdentifier());
                if (!ComparisonNode.has_value())
                {
                    return std::unexpected(ComparisonNode.error());
                }
                auto LeftBinding = Builder.BindInput<std::int64_t>(
                    *ComparisonNode,
                    PinIndex(0U),
                    *BranchValue);
                auto RightBinding = Builder.BindInput<std::int64_t>(
                    *ComparisonNode,
                    PinIndex(1U),
                    ValueOrExpr<std::int64_t>(LiteralValue(
                        LiteralValue::Data{static_cast<std::int64_t>(BranchBegin->Threshold)})));
                if (!LeftBinding.has_value() || !RightBinding.has_value())
                {
                    return std::unexpected(!LeftBinding.has_value()
                        ? LeftBinding.error()
                        : RightBinding.error());
                }
                auto Condition = Builder.GetOutput<bool>(*ComparisonNode, PinIndex(2U));
                if (!Condition.has_value())
                {
                    return std::unexpected(Condition.error());
                }
                auto Branch = Builder.BeginBranch(
                    Handler->Scope,
                    PreviousOutput,
                    BranchEntry->GetDescriptorIdentifier(),
                    ValueOrExpr<bool>(*Condition));
                if (!Branch.has_value())
                {
                    return std::unexpected(Branch.error());
                }

                auto TrueArm = Builder.BeginArm(Branch->Scope, BranchArm::True);
                if (!TrueArm.has_value())
                {
                    return std::unexpected(TrueArm.error());
                }
                auto TrueOutcome = [&]() -> std::expected<BranchArmOutcome, DiagnosticCollection>
                {
                    if (TrueAction == nullptr)
                    {
                        return Builder.EndArm(std::move(TrueArm->Scope), NoContinuation{});
                    }
                    auto TruePrint = Builder.AppendExecutionNode(
                        TrueArm->Scope,
                        TrueArm->ArmOutput,
                        PrintEntry->GetDescriptorIdentifier());
                    if (!TruePrint.has_value())
                    {
                        return std::unexpected(TruePrint.error());
                    }
                    auto TrueMessageBinding = Builder.BindInput<std::string>(
                        TruePrint->Node,
                        PinIndex(2U),
                        ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{TrueAction->Message})));
                    if (!TrueMessageBinding.has_value())
                    {
                        return std::unexpected(TrueMessageBinding.error());
                    }
                    return (EndMarker->LiveArmMask & 1U) != 0U
                        ? Builder.EndArm(std::move(TrueArm->Scope), TruePrint->Output)
                        : Builder.EndArm(std::move(TrueArm->Scope), NoContinuation{});
                }();
                if (!TrueOutcome.has_value())
                {
                    return std::unexpected(TrueOutcome.error());
                }

                auto FalseArm = Builder.BeginArm(Branch->Scope, BranchArm::False);
                if (!FalseArm.has_value())
                {
                    return std::unexpected(FalseArm.error());
                }
                auto FalseOutcome = [&]() -> std::expected<BranchArmOutcome, DiagnosticCollection>
                {
                    if (FalseAction == nullptr)
                    {
                        return Builder.EndArm(std::move(FalseArm->Scope), NoContinuation{});
                    }
                    auto FalsePrint = Builder.AppendExecutionNode(
                        FalseArm->Scope,
                        FalseArm->ArmOutput,
                        PrintEntry->GetDescriptorIdentifier());
                    if (!FalsePrint.has_value())
                    {
                        return std::unexpected(FalsePrint.error());
                    }
                    auto FalseMessageBinding = Builder.BindInput<std::string>(
                        FalsePrint->Node,
                        PinIndex(2U),
                        ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{FalseAction->Message})));
                    if (!FalseMessageBinding.has_value())
                    {
                        return std::unexpected(FalseMessageBinding.error());
                    }
                    return (EndMarker->LiveArmMask & 2U) != 0U
                        ? Builder.EndArm(std::move(FalseArm->Scope), FalsePrint->Output)
                        : Builder.EndArm(std::move(FalseArm->Scope), NoContinuation{});
                }();
                if (!FalseOutcome.has_value())
                {
                    return std::unexpected(FalseOutcome.error());
                }
                auto BranchOutcome = Builder.EndBranch(
                    std::move(Branch->Scope), std::move(*TrueOutcome), std::move(*FalseOutcome));
                const std::uint32_t ExpectedLiveArmCount = ((EndMarker->LiveArmMask & 1U) != 0U ? 1U : 0U) +
                    ((EndMarker->LiveArmMask & 2U) != 0U ? 1U : 0U);
                if (!BranchOutcome.has_value() || BranchOutcome->GetLiveArmCount() != ExpectedLiveArmCount ||
                    (ContinuationAction != nullptr && ExpectedLiveArmCount == 0U))
                {
                    return std::unexpected(BranchOutcome.has_value()
                        ? MakeLoweringDiagnostic("The persistent integer branch did not produce the expected live execution paths.")
                        : BranchOutcome.error());
                }
                if (ContinuationAction != nullptr)
                {
                    auto Continuation = Builder.ContinueAt(
                        Handler->Scope,
                        std::move(*BranchOutcome),
                        PrintEntry->GetDescriptorIdentifier());
                    if (!Continuation.has_value())
                    {
                        return std::unexpected(Continuation.error());
                    }
                    auto MessageBinding = Builder.BindInput<std::string>(
                        Continuation->Node,
                        PinIndex(2U),
                        ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{ContinuationAction->Message})));
                    if (!MessageBinding.has_value())
                    {
                        return std::unexpected(MessageBinding.error());
                    }
                    PreviousOutput = Continuation->Output;
                    OperationIndex += 5U;
                }
                else
                {
                    break;
                }
                continue;
            }

            if (const ServerCountedLoopBegin* LoopBegin = std::get_if<ServerCountedLoopBegin>(&Operation))
            {
                if (OperationIndex + 1U >= Request.Operations.size())
                {
                    return std::unexpected(DiagnosticCollection{});
                }
                const auto* Action = std::get_if<ServerPrintAction>(&Request.Operations[OperationIndex + 1U]);
                const auto* IndexWrite = std::get_if<ServerPersistentIntegerWrite>(&Request.Operations[OperationIndex + 1U]);
                const std::size_t EndOperationIndex = OperationIndex + (Action == nullptr && IndexWrite == nullptr ? 1U : 2U);
                if (EndOperationIndex >= Request.Operations.size())
                {
                    return std::unexpected(DiagnosticCollection{});
                }
                const auto* EndMarker = std::get_if<ServerCountedLoopEnd>(&Request.Operations[EndOperationIndex]);
                if (EndMarker == nullptr || (Action == nullptr && IndexWrite == nullptr &&
                    EndMarker->Transfer == ServerCountedLoopTransferKind::None) ||
                    (IndexWrite != nullptr && !LoopBegin->LocalIdentifier.has_value()))
                {
                    return std::unexpected(DiagnosticCollection{});
                }

                auto Loop = Builder.BeginLoop(
                    Handler->Scope,
                    PreviousOutput,
                    FiniteLoopEntry->GetDescriptorIdentifier());
                if (!Loop.has_value())
                {
                    return std::unexpected(Loop.error());
                }
                auto StartBinding = Builder.BindInput<std::int64_t>(
                    Loop->Node,
                    PinIndex(4U),
                    ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{static_cast<std::int64_t>(LoopBegin->Start)})));
                auto EndBinding = Builder.BindInput<std::int64_t>(
                    Loop->Node,
                    PinIndex(5U),
                    ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{static_cast<std::int64_t>(LoopBegin->End)})));
                if (!StartBinding.has_value() || !EndBinding.has_value())
                {
                    return std::unexpected(!StartBinding.has_value() ? StartBinding.error() : EndBinding.error());
                }
                ExecutionHandle BodyTail = Loop->BodyOutput;
                if (LoopBegin->LocalIdentifier.has_value())
                {
                    auto LoopValue = Builder.GetOutput<std::int64_t>(Loop->Node, PinIndex(6U));
                    if (!LoopValue.has_value())
                    {
                        return std::unexpected(LoopValue.error());
                    }
                    LocalIntegers.insert_or_assign(
                        *LoopBegin->LocalIdentifier,
                        ValueOrExpr<std::int64_t>(*LoopValue));
                }
                if (Action != nullptr)
                {
                    auto Print = Builder.AppendExecutionNode(
                        Loop->Scope,
                        BodyTail,
                        PrintEntry->GetDescriptorIdentifier());
                    if (!Print.has_value())
                    {
                        return std::unexpected(Print.error());
                    }
                    auto MessageBinding = Builder.BindInput<std::string>(
                        Print->Node,
                        PinIndex(2U),
                        ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Action->Message})));
                    if (!MessageBinding.has_value())
                    {
                        return std::unexpected(MessageBinding.error());
                    }
                    BodyTail = Print->Output;
                }
                if (IndexWrite != nullptr)
                {
                    const auto Declared = DeclaredIntegers.find(IndexWrite->Name);
                    if (Declared == DeclaredIntegers.end())
                    {
                        return std::unexpected(MakeLoweringDiagnostic(
                            "A loop index can only be written to a persistent integer declared by ReadPersistentInteger."));
                    }
                    auto Set = Builder.AppendExecutionNode(
                        Loop->Scope,
                        BodyTail,
                        SetIntegerEntry->GetDescriptorIdentifier());
                    if (!Set.has_value())
                    {
                        return std::unexpected(Set.error());
                    }
                    auto NameBinding = Builder.BindInput<std::string>(
                        Set->Node,
                        PinIndex(2U),
                        ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{IndexWrite->Name})));
                    auto ValueBinding = Builder.BindInput<std::int64_t>(
                        Set->Node,
                        PinIndex(3U),
                        LocalIntegers.at(*LoopBegin->LocalIdentifier));
                    if (!NameBinding.has_value() || !ValueBinding.has_value())
                    {
                        return std::unexpected(!NameBinding.has_value() ? NameBinding.error() : ValueBinding.error());
                    }
                    BodyTail = Set->Output;
                }

                if (EndMarker->Transfer == ServerCountedLoopTransferKind::Break)
                {
                    auto Break = Builder.AppendExecutionNode(
                        Loop->Scope,
                        BodyTail,
                        LoopBreakEntry->GetDescriptorIdentifier());
                    if (!Break.has_value())
                    {
                        return std::unexpected(Break.error());
                    }
                    auto BreakTransfer = Builder.Break(Loop->Scope, Break->Output);
                    if (!BreakTransfer.has_value())
                    {
                        return std::unexpected(BreakTransfer.error());
                    }
                }
                else if (EndMarker->Transfer == ServerCountedLoopTransferKind::Continue)
                {
                    auto ContinueTransfer = Builder.Continue(Loop->Scope, BodyTail);
                    if (!ContinueTransfer.has_value())
                    {
                        return std::unexpected(ContinueTransfer.error());
                    }
                }
                if (LoopBegin->LocalIdentifier.has_value())
                {
                    LocalIntegers.erase(*LoopBegin->LocalIdentifier);
                }
                auto LoopResult = Builder.EndLoop(std::move(Loop->Scope));
                if (!LoopResult.has_value() || !LoopResult->ExitOutput.has_value())
                {
                    return std::unexpected(LoopResult.has_value() ? DiagnosticCollection{} : LoopResult.error());
                }
                PreviousOutput = *LoopResult->ExitOutput;
                OperationIndex = EndOperationIndex;
                continue;
            }

            if (const ServerPrintAction* Action = std::get_if<ServerPrintAction>(&Operation))
            {
                auto Print = Builder.AppendExecutionNode(
                    Handler->Scope,
                    PreviousOutput,
                    PrintEntry->GetDescriptorIdentifier());
                if (!Print.has_value())
                {
                    return std::unexpected(Print.error());
                }
                auto Binding = Builder.BindInput<std::string>(
                    Print->Node,
                    PinIndex(2U),
                    ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Action->Message})));
                if (!Binding.has_value())
                {
                    return std::unexpected(Binding.error());
                }
                PreviousOutput = Print->Output;
                continue;
            }

            if (const ServerStartRepeatingTimer* Timer = std::get_if<ServerStartRepeatingTimer>(&Operation))
            {
                const std::string SequenceName = Timer->TimerName + "Sequence";
                auto Sequence = Builder.DeclareVariable<std::vector<double>>(SequenceName);
                if (!Sequence.has_value())
                {
                    return std::unexpected(Sequence.error());
                }

                auto GetSequence = Builder.AddNode(GetFloatListEntry->GetDescriptorIdentifier());
                if (!GetSequence.has_value())
                {
                    return std::unexpected(GetSequence.error());
                }
                const auto SequenceNameBinding = Builder.BindInput<std::string>(
                    *GetSequence,
                    PinIndex(0U),
                    ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{SequenceName})));
                if (!SequenceNameBinding.has_value())
                {
                    return std::unexpected(SequenceNameBinding.error());
                }
                auto SequenceOutput = Builder.GetOutput<std::vector<double>>(*GetSequence, PinIndex(1U));
                if (!SequenceOutput.has_value())
                {
                    return std::unexpected(SequenceOutput.error());
                }

                auto Start = Builder.AppendExecutionNode(
                    Handler->Scope,
                    PreviousOutput,
                    StartTimerEntry->GetDescriptorIdentifier());
                if (!Start.has_value())
                {
                    return std::unexpected(Start.error());
                }
                auto TargetEntity = Builder.GetOutput<EntityTypeTag>(Handler->Root, PinIndex(1U));
                if (!TargetEntity.has_value())
                {
                    return std::unexpected(TargetEntity.error());
                }
                const auto TargetBinding = Builder.BindInput<EntityTypeTag>(
                    Start->Node,
                    PinIndex(2U),
                    ValueOrExpr<EntityTypeTag>(*TargetEntity));
                const auto NameBinding = Builder.BindInput<std::string>(
                    Start->Node,
                    PinIndex(3U),
                    ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Timer->TimerName})));
                const auto LoopBinding = Builder.BindInput<bool>(
                    Start->Node,
                    PinIndex(4U),
                    ValueOrExpr<bool>(LiteralValue(LiteralValue::Data{true})));
                const auto SequenceBinding = Builder.BindInput<std::vector<double>>(
                    Start->Node,
                    PinIndex(5U),
                    ValueOrExpr<std::vector<double>>(*SequenceOutput));
                if (!TargetBinding.has_value() || !NameBinding.has_value() || !LoopBinding.has_value() ||
                    !SequenceBinding.has_value())
                {
                    return std::unexpected(!TargetBinding.has_value() ? TargetBinding.error() :
                        !NameBinding.has_value() ? NameBinding.error() :
                        !LoopBinding.has_value() ? LoopBinding.error() : SequenceBinding.error());
                }
                PreviousOutput = Start->Output;
                continue;
            }

            if (const ServerSpawnRandomPrefabFromLists* Spawn =
                    std::get_if<ServerSpawnRandomPrefabFromLists>(&Operation))
            {
                if (OperationIndex + 1U != Request.Operations.size() ||
                    Spawn->PrefabListName == Spawn->SpawnPointGuidListName ||
                    Spawn->PrefabListName == "WaveUnitTagIndexes" ||
                    Spawn->SpawnPointGuidListName == "WaveUnitTagIndexes")
                {
                    return std::unexpected(DiagnosticCollection{
                        Diagnostic{
                            .Severity = DiagnosticSeverity::Error,
                            .Code = DiagnosticCode::InvalidGraphVariable,
                            .Message = "SpawnRandomPrefabFromLists must be the last handler operation and use distinct variable names."
                        }
                    });
                }

                auto PrefabListVariable = Builder.DeclareVariable<std::vector<PrefabIdValue>>(
                    Spawn->PrefabListName);
                auto SpawnPointListVariable = Builder.DeclareVariable<std::vector<GuidValue>>(
                    Spawn->SpawnPointGuidListName);
                auto UnitTagListVariable = Builder.DeclareVariable<std::vector<std::int64_t>>("WaveUnitTagIndexes");
                if (!PrefabListVariable.has_value() || !SpawnPointListVariable.has_value() || !UnitTagListVariable.has_value())
                {
                    return std::unexpected(!PrefabListVariable.has_value() ? PrefabListVariable.error() :
                        !SpawnPointListVariable.has_value() ? SpawnPointListVariable.error() : UnitTagListVariable.error());
                }

                auto PrefabListReader = Builder.AddNode(GetPrefabListVariableEntry->GetDescriptorIdentifier());
                auto SpawnPointListReader = Builder.AddNode(GetGuidListVariableEntry->GetDescriptorIdentifier());
                auto UnitTagListReader = Builder.AddNode(GetIntListVariableEntry->GetDescriptorIdentifier());
                if (!PrefabListReader.has_value() || !SpawnPointListReader.has_value() || !UnitTagListReader.has_value())
                {
                    return std::unexpected(!PrefabListReader.has_value() ? PrefabListReader.error() :
                        !SpawnPointListReader.has_value() ? SpawnPointListReader.error() : UnitTagListReader.error());
                }
                auto PrefabListNameBinding = Builder.BindInput<std::string>(
                    *PrefabListReader, PinIndex(0U),
                    ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Spawn->PrefabListName})));
                auto SpawnPointListNameBinding = Builder.BindInput<std::string>(
                    *SpawnPointListReader, PinIndex(0U),
                    ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Spawn->SpawnPointGuidListName})));
                auto UnitTagListNameBinding = Builder.BindInput<std::string>(
                    *UnitTagListReader, PinIndex(0U),
                    ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{"WaveUnitTagIndexes"})));
                if (!PrefabListNameBinding.has_value() || !SpawnPointListNameBinding.has_value() || !UnitTagListNameBinding.has_value())
                {
                    return std::unexpected(!PrefabListNameBinding.has_value() ? PrefabListNameBinding.error() :
                        !SpawnPointListNameBinding.has_value() ? SpawnPointListNameBinding.error() : UnitTagListNameBinding.error());
                }

                auto PrefabList = Builder.GetOutput<std::vector<PrefabIdValue>>(*PrefabListReader, PinIndex(1U));
                auto SpawnPointList = Builder.GetOutput<std::vector<GuidValue>>(*SpawnPointListReader, PinIndex(1U));
                auto UnitTagList = Builder.GetOutput<std::vector<std::int64_t>>(*UnitTagListReader, PinIndex(1U));
                if (!PrefabList.has_value() || !SpawnPointList.has_value() || !UnitTagList.has_value())
                {
                    return std::unexpected(!PrefabList.has_value() ? PrefabList.error() :
                        !SpawnPointList.has_value() ? SpawnPointList.error() : UnitTagList.error());
                }

                auto PrefabLengthNode = Builder.AddNode(GetPrefabListLengthEntry->GetDescriptorIdentifier());
                auto SpawnPointLengthNode = Builder.AddNode(GetGuidListLengthEntry->GetDescriptorIdentifier());
                if (!PrefabLengthNode.has_value() || !SpawnPointLengthNode.has_value())
                {
                    return std::unexpected(!PrefabLengthNode.has_value() ? PrefabLengthNode.error() : SpawnPointLengthNode.error());
                }
                auto PrefabLengthBinding = Builder.BindInput<std::vector<PrefabIdValue>>(
                    *PrefabLengthNode, PinIndex(0U), ValueOrExpr<std::vector<PrefabIdValue>>(*PrefabList));
                auto SpawnPointLengthBinding = Builder.BindInput<std::vector<GuidValue>>(
                    *SpawnPointLengthNode, PinIndex(0U), ValueOrExpr<std::vector<GuidValue>>(*SpawnPointList));
                if (!PrefabLengthBinding.has_value() || !SpawnPointLengthBinding.has_value())
                {
                    return std::unexpected(!PrefabLengthBinding.has_value() ? PrefabLengthBinding.error() : SpawnPointLengthBinding.error());
                }
                auto PrefabLength = Builder.GetOutput<std::int64_t>(*PrefabLengthNode, PinIndex(1U));
                auto SpawnPointLength = Builder.GetOutput<std::int64_t>(*SpawnPointLengthNode, PinIndex(1U));
                if (!PrefabLength.has_value() || !SpawnPointLength.has_value())
                {
                    return std::unexpected(!PrefabLength.has_value() ? PrefabLength.error() : SpawnPointLength.error());
                }

                const auto MakeNonEmptyCondition = [&](const Output<std::int64_t>& Length)
                    -> std::expected<Output<bool>, DiagnosticCollection>
                {
                    auto Comparison = Builder.AddNode(GreaterThanEntry->GetDescriptorIdentifier());
                    if (!Comparison.has_value())
                    {
                        return std::unexpected(Comparison.error());
                    }
                    auto LengthBinding = Builder.BindInput<std::int64_t>(
                        *Comparison, PinIndex(0U), ValueOrExpr<std::int64_t>(Length));
                    auto ZeroBinding = Builder.BindInput<std::int64_t>(
                        *Comparison, PinIndex(1U),
                        ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{0}})));
                    if (!LengthBinding.has_value() || !ZeroBinding.has_value())
                    {
                        return std::unexpected(!LengthBinding.has_value() ? LengthBinding.error() : ZeroBinding.error());
                    }
                    return Builder.GetOutput<bool>(*Comparison, PinIndex(2U));
                };
                auto PrefabsAvailable = MakeNonEmptyCondition(*PrefabLength);
                auto SpawnPointsAvailable = MakeNonEmptyCondition(*SpawnPointLength);
                if (!PrefabsAvailable.has_value() || !SpawnPointsAvailable.has_value())
                {
                    return std::unexpected(!PrefabsAvailable.has_value() ? PrefabsAvailable.error() : SpawnPointsAvailable.error());
                }

                const auto MakeRandomIndex = [&](const Output<std::int64_t>& Length)
                    -> std::expected<Output<std::int64_t>, DiagnosticCollection>
                {
                    auto UpperBoundNode = Builder.AddNode(SubtractIntegerEntry->GetDescriptorIdentifier());
                    if (!UpperBoundNode.has_value())
                    {
                        return std::unexpected(UpperBoundNode.error());
                    }
                    auto LengthBinding = Builder.BindInput<std::int64_t>(
                        *UpperBoundNode, PinIndex(0U), ValueOrExpr<std::int64_t>(Length));
                    auto OneBinding = Builder.BindInput<std::int64_t>(
                        *UpperBoundNode, PinIndex(1U),
                        ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{1}})));
                    if (!LengthBinding.has_value() || !OneBinding.has_value())
                    {
                        return std::unexpected(!LengthBinding.has_value() ? LengthBinding.error() : OneBinding.error());
                    }
                    auto UpperBound = Builder.GetOutput<std::int64_t>(*UpperBoundNode, PinIndex(2U));
                    if (!UpperBound.has_value())
                    {
                        return std::unexpected(UpperBound.error());
                    }

                    auto RandomNode = Builder.AddNode(RandomIntegerEntry->GetDescriptorIdentifier());
                    if (!RandomNode.has_value())
                    {
                        return std::unexpected(RandomNode.error());
                    }
                    auto LowerBinding = Builder.BindInput<std::int64_t>(
                        *RandomNode, PinIndex(0U),
                        ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{0}})));
                    auto UpperBinding = Builder.BindInput<std::int64_t>(
                        *RandomNode, PinIndex(1U), ValueOrExpr<std::int64_t>(*UpperBound));
                    if (!LowerBinding.has_value() || !UpperBinding.has_value())
                    {
                        return std::unexpected(!LowerBinding.has_value() ? LowerBinding.error() : UpperBinding.error());
                    }
                    return Builder.GetOutput<std::int64_t>(*RandomNode, PinIndex(2U));
                };
                auto PrefabIndex = MakeRandomIndex(*PrefabLength);
                auto SpawnPointIndex = MakeRandomIndex(*SpawnPointLength);
                if (!PrefabIndex.has_value() || !SpawnPointIndex.has_value())
                {
                    return std::unexpected(!PrefabIndex.has_value() ? PrefabIndex.error() : SpawnPointIndex.error());
                }

                auto PrefabAtIndexNode = Builder.AddNode(GetPrefabListItemEntry->GetDescriptorIdentifier());
                auto SpawnPointAtIndexNode = Builder.AddNode(GetGuidListItemEntry->GetDescriptorIdentifier());
                if (!PrefabAtIndexNode.has_value() || !SpawnPointAtIndexNode.has_value())
                {
                    return std::unexpected(!PrefabAtIndexNode.has_value() ? PrefabAtIndexNode.error() : SpawnPointAtIndexNode.error());
                }
                auto PrefabListBinding = Builder.BindInput<std::vector<PrefabIdValue>>(
                    *PrefabAtIndexNode, PinIndex(0U), ValueOrExpr<std::vector<PrefabIdValue>>(*PrefabList));
                auto PrefabIndexBinding = Builder.BindInput<std::int64_t>(
                    *PrefabAtIndexNode, PinIndex(1U), ValueOrExpr<std::int64_t>(*PrefabIndex));
                auto SpawnPointListBinding = Builder.BindInput<std::vector<GuidValue>>(
                    *SpawnPointAtIndexNode, PinIndex(0U), ValueOrExpr<std::vector<GuidValue>>(*SpawnPointList));
                auto SpawnPointIndexBinding = Builder.BindInput<std::int64_t>(
                    *SpawnPointAtIndexNode, PinIndex(1U), ValueOrExpr<std::int64_t>(*SpawnPointIndex));
                if (!PrefabListBinding.has_value() || !PrefabIndexBinding.has_value() ||
                    !SpawnPointListBinding.has_value() || !SpawnPointIndexBinding.has_value())
                {
                    return std::unexpected(!PrefabListBinding.has_value() ? PrefabListBinding.error() :
                        !PrefabIndexBinding.has_value() ? PrefabIndexBinding.error() :
                        !SpawnPointListBinding.has_value() ? SpawnPointListBinding.error() : SpawnPointIndexBinding.error());
                }
                auto PrefabIdentifier = Builder.GetOutput<PrefabIdValue>(*PrefabAtIndexNode, PinIndex(2U));
                auto SpawnPointGuid = Builder.GetOutput<GuidValue>(*SpawnPointAtIndexNode, PinIndex(2U));
                if (!PrefabIdentifier.has_value() || !SpawnPointGuid.has_value())
                {
                    return std::unexpected(!PrefabIdentifier.has_value() ? PrefabIdentifier.error() : SpawnPointGuid.error());
                }
                auto SpawnPointEntityNode = Builder.AddNode(QueryEntityByGuidEntry->GetDescriptorIdentifier());
                if (!SpawnPointEntityNode.has_value())
                {
                    return std::unexpected(SpawnPointEntityNode.error());
                }
                auto SpawnPointGuidBinding = Builder.BindInput<GuidValue>(
                    *SpawnPointEntityNode, PinIndex(0U), ValueOrExpr<GuidValue>(*SpawnPointGuid));
                if (!SpawnPointGuidBinding.has_value())
                {
                    return std::unexpected(SpawnPointGuidBinding.error());
                }
                auto SpawnPointEntity = Builder.GetOutput<EntityTypeTag>(*SpawnPointEntityNode, PinIndex(1U));
                if (!SpawnPointEntity.has_value())
                {
                    return std::unexpected(SpawnPointEntity.error());
                }
                auto SpawnPointTransformNode = Builder.AddNode(EntityTransformEntry->GetDescriptorIdentifier());
                if (!SpawnPointTransformNode.has_value())
                {
                    return std::unexpected(SpawnPointTransformNode.error());
                }
                auto SpawnPointEntityBinding = Builder.BindInput<EntityTypeTag>(
                    *SpawnPointTransformNode, PinIndex(0U), ValueOrExpr<EntityTypeTag>(*SpawnPointEntity));
                if (!SpawnPointEntityBinding.has_value())
                {
                    return std::unexpected(SpawnPointEntityBinding.error());
                }
                auto SpawnPointPosition = Builder.GetOutput<Vector3Value>(*SpawnPointTransformNode, PinIndex(1U));
                auto SpawnPointRotation = Builder.GetOutput<Vector3Value>(*SpawnPointTransformNode, PinIndex(2U));
                auto EventSourceEntity = Builder.GetOutput<EntityTypeTag>(Handler->Root, PinIndex(1U));
                if (!SpawnPointPosition.has_value() || !SpawnPointRotation.has_value() || !EventSourceEntity.has_value())
                {
                    return std::unexpected(!SpawnPointPosition.has_value() ? SpawnPointPosition.error() :
                        !SpawnPointRotation.has_value() ? SpawnPointRotation.error() : EventSourceEntity.error());
                }

                auto PrefabBranch = Builder.BeginBranch(
                    Handler->Scope, PreviousOutput, BranchEntry->GetDescriptorIdentifier(),
                    ValueOrExpr<bool>(*PrefabsAvailable));
                if (!PrefabBranch.has_value())
                {
                    return std::unexpected(PrefabBranch.error());
                }
                auto PrefabTrue = Builder.BeginArm(PrefabBranch->Scope, BranchArm::True);
                if (!PrefabTrue.has_value())
                {
                    return std::unexpected(PrefabTrue.error());
                }
                auto SpawnPointBranch = Builder.BeginBranch(
                    PrefabTrue->Scope, PrefabTrue->ArmOutput, BranchEntry->GetDescriptorIdentifier(),
                    ValueOrExpr<bool>(*SpawnPointsAvailable));
                if (!SpawnPointBranch.has_value())
                {
                    return std::unexpected(SpawnPointBranch.error());
                }
                auto SpawnPointTrue = Builder.BeginArm(SpawnPointBranch->Scope, BranchArm::True);
                if (!SpawnPointTrue.has_value())
                {
                    return std::unexpected(SpawnPointTrue.error());
                }
                auto Create = Builder.AppendExecutionNode(
                    SpawnPointTrue->Scope, SpawnPointTrue->ArmOutput, CreatePrefabEntry->GetDescriptorIdentifier());
                if (!Create.has_value())
                {
                    return std::unexpected(Create.error());
                }
                const auto PrefabBinding = Builder.BindInput<PrefabIdValue>(
                    Create->Node, PinIndex(2U), ValueOrExpr<PrefabIdValue>(*PrefabIdentifier));
                const auto PositionBinding = Builder.BindInput<Vector3Value>(
                    Create->Node, PinIndex(3U), ValueOrExpr<Vector3Value>(*SpawnPointPosition));
                const auto RotationBinding = Builder.BindInput<Vector3Value>(
                    Create->Node, PinIndex(4U), ValueOrExpr<Vector3Value>(*SpawnPointRotation));
                const auto OwnerBinding = Builder.BindInput<EntityTypeTag>(
                    Create->Node, PinIndex(5U), ValueOrExpr<EntityTypeTag>(*EventSourceEntity));
                const auto OverwriteBinding = Builder.BindInput<bool>(
                    Create->Node, PinIndex(6U), ValueOrExpr<bool>(LiteralValue(LiteralValue::Data{false})));
                const auto LevelBinding = Builder.BindInput<std::int64_t>(
                    Create->Node, PinIndex(7U), ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{std::int64_t{1}})));
                const auto UnitTagsBinding = Builder.BindInput<std::vector<std::int64_t>>(
                    Create->Node, PinIndex(8U), ValueOrExpr<std::vector<std::int64_t>>(*UnitTagList));
                if (!PrefabBinding.has_value() || !PositionBinding.has_value() || !RotationBinding.has_value() ||
                    !OwnerBinding.has_value() || !OverwriteBinding.has_value() || !LevelBinding.has_value() || !UnitTagsBinding.has_value())
                {
                    return std::unexpected(!PrefabBinding.has_value() ? PrefabBinding.error() :
                        !PositionBinding.has_value() ? PositionBinding.error() :
                        !RotationBinding.has_value() ? RotationBinding.error() :
                        !OwnerBinding.has_value() ? OwnerBinding.error() :
                        !OverwriteBinding.has_value() ? OverwriteBinding.error() :
                        !LevelBinding.has_value() ? LevelBinding.error() : UnitTagsBinding.error());
                }
                auto SpawnPointTrueOutcome = Builder.EndArm(std::move(SpawnPointTrue->Scope), NoContinuation{});
                if (!SpawnPointTrueOutcome.has_value())
                {
                    return std::unexpected(SpawnPointTrueOutcome.error());
                }
                auto SpawnPointFalse = Builder.BeginArm(SpawnPointBranch->Scope, BranchArm::False);
                if (!SpawnPointFalse.has_value())
                {
                    return std::unexpected(SpawnPointFalse.error());
                }
                auto SpawnPointFalseOutcome = Builder.EndArm(std::move(SpawnPointFalse->Scope), NoContinuation{});
                if (!SpawnPointFalseOutcome.has_value())
                {
                    return std::unexpected(SpawnPointFalseOutcome.error());
                }
                auto SpawnPointBranchOutcome = Builder.EndBranch(
                    std::move(SpawnPointBranch->Scope), std::move(*SpawnPointTrueOutcome), std::move(*SpawnPointFalseOutcome));
                if (!SpawnPointBranchOutcome.has_value() || SpawnPointBranchOutcome->GetLiveArmCount() != 0U)
                {
                    return std::unexpected(SpawnPointBranchOutcome.has_value()
                        ? DiagnosticCollection{} : SpawnPointBranchOutcome.error());
                }
                auto PrefabTrueOutcome = Builder.EndArm(std::move(PrefabTrue->Scope), NoContinuation{});
                if (!PrefabTrueOutcome.has_value())
                {
                    return std::unexpected(PrefabTrueOutcome.error());
                }
                auto PrefabFalse = Builder.BeginArm(PrefabBranch->Scope, BranchArm::False);
                if (!PrefabFalse.has_value())
                {
                    return std::unexpected(PrefabFalse.error());
                }
                auto PrefabFalseOutcome = Builder.EndArm(std::move(PrefabFalse->Scope), NoContinuation{});
                if (!PrefabFalseOutcome.has_value())
                {
                    return std::unexpected(PrefabFalseOutcome.error());
                }
                auto PrefabBranchOutcome = Builder.EndBranch(
                    std::move(PrefabBranch->Scope), std::move(*PrefabTrueOutcome), std::move(*PrefabFalseOutcome));
                if (!PrefabBranchOutcome.has_value() || PrefabBranchOutcome->GetLiveArmCount() != 0U)
                {
                    return std::unexpected(PrefabBranchOutcome.has_value()
                        ? DiagnosticCollection{} : PrefabBranchOutcome.error());
                }
                continue;
            }

            const ServerIntegerIncrement* IncrementOperation = std::get_if<ServerIntegerIncrement>(&Operation);
            if (IncrementOperation == nullptr)
            {
                return std::unexpected(DiagnosticCollection{});
            }
            const ServerIntegerIncrement& Increment = *IncrementOperation;
            const auto Existing = DeclaredIntegers.find(Increment.Name);
            if (Existing == DeclaredIntegers.end())
            {
                auto Variable = Builder.DeclareVariable<std::int64_t>(
                    Increment.Name,
                    LiteralValue(LiteralValue::Data{static_cast<std::int64_t>(Increment.InitialValue)}));
                if (!Variable.has_value())
                {
                    return std::unexpected(Variable.error());
                }
                DeclaredIntegers.emplace(Increment.Name, Increment.InitialValue);
            }
            else if (Existing->second != Increment.InitialValue)
            {
                return std::unexpected(DiagnosticCollection{});
            }

            auto GetValue = Builder.AddNode(GetIntegerEntry->GetDescriptorIdentifier());
            if (!GetValue.has_value())
            {
                return std::unexpected(GetValue.error());
            }
            auto GetNameBinding = Builder.BindInput<std::string>(
                *GetValue,
                PinIndex(0U),
                ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Increment.Name})));
            if (!GetNameBinding.has_value())
            {
                return std::unexpected(GetNameBinding.error());
            }
            auto CurrentValue = Builder.GetOutput<std::int64_t>(*GetValue, PinIndex(1U));
            if (!CurrentValue.has_value())
            {
                return std::unexpected(CurrentValue.error());
            }

            auto AddValue = Builder.AddNode(AddIntegerEntry->GetDescriptorIdentifier());
            if (!AddValue.has_value())
            {
                return std::unexpected(AddValue.error());
            }
            auto LeftBinding = Builder.BindInput<std::int64_t>(
                *AddValue,
                PinIndex(0U),
                ValueOrExpr<std::int64_t>(*CurrentValue));
            if (!LeftBinding.has_value())
            {
                return std::unexpected(LeftBinding.error());
            }
            auto RightBinding = Builder.BindInput<std::int64_t>(
                *AddValue,
                PinIndex(1U),
                ValueOrExpr<std::int64_t>(LiteralValue(LiteralValue::Data{static_cast<std::int64_t>(Increment.Amount)})));
            if (!RightBinding.has_value())
            {
                return std::unexpected(RightBinding.error());
            }
            auto IncrementedValue = Builder.GetOutput<std::int64_t>(*AddValue, PinIndex(2U));
            if (!IncrementedValue.has_value())
            {
                return std::unexpected(IncrementedValue.error());
            }

            auto SetValue = Builder.AppendExecutionNode(
                Handler->Scope,
                PreviousOutput,
                SetIntegerEntry->GetDescriptorIdentifier());
            if (!SetValue.has_value())
            {
                return std::unexpected(SetValue.error());
            }
            auto SetNameBinding = Builder.BindInput<std::string>(
                SetValue->Node,
                PinIndex(2U),
                ValueOrExpr<std::string>(LiteralValue(LiteralValue::Data{Increment.Name})));
            if (!SetNameBinding.has_value())
            {
                return std::unexpected(SetNameBinding.error());
            }
            auto SetIntegerBinding = Builder.BindInput<std::int64_t>(
                SetValue->Node,
                PinIndex(3U),
                ValueOrExpr<std::int64_t>(*IncrementedValue));
            if (!SetIntegerBinding.has_value())
            {
                return std::unexpected(SetIntegerBinding.error());
            }
            PreviousOutput = SetValue->Output;
        }

        auto Ended = Builder.EndEntry(std::move(Handler->Scope));
        if (!Ended.has_value())
        {
            return std::unexpected(Ended.error());
        }
        auto Graph = std::move(Builder).Finalize();
        if (!Graph.has_value())
        {
            return std::unexpected(Graph.error());
        }
        auto Artifact = GiaExporter::Export(*Graph, *Context);
        if (!Artifact.has_value())
        {
            return std::unexpected(Artifact.error());
        }
        return ServerEntityEventCompilation{std::move(*Graph), std::move(*Artifact)};
    }
}
