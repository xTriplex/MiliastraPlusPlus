#include "mpppch.h"

#include "MiliastraPlusPlusGiaProtobufEncoder.h"

#include <algorithm>
#include <array>
#if defined(MILIASTRA_PHASE6_TEST_ACCESS)
#include <atomic>
#endif
#include <cstdint>
#include <cstring>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <google/protobuf/io/coded_stream.h>
#include <google/protobuf/io/zero_copy_stream_impl_lite.h>

#include "gia.pb.h"

namespace MiliastraPlusPlus
{
    namespace
    {
        enum class EncodingStage
        {
            InputModelValidation,
            ProtobufConstruction,
            Serialization,
            DecodeValidation,
            ModelComparison
        };

        struct PendingDiagnostic
        {
            EncodingStage Stage;
            DiagnosticCode Code;
            std::string Message;
            std::optional<std::uint64_t> Node;
            std::optional<std::uint32_t> Pin;
            std::string ExternalIdentity;
            std::optional<SourceProvenance> Provenance;
        };

#if defined(MILIASTRA_PHASE6_TEST_ACCESS)
        std::atomic<GiaProtobufEncoderTestFailure> g_TestFailure = GiaProtobufEncoderTestFailure::None;
#endif

        [[nodiscard]] bool OptionalNumberLess(const std::optional<std::uint64_t>& Left, const std::optional<std::uint64_t>& Right) noexcept
        {
            if (!Left.has_value() && Right.has_value())
            {
                return true;
            }
            if (Left.has_value() && !Right.has_value())
            {
                return false;
            }
            return !Left.has_value() || *Left < *Right;
        }

        [[nodiscard]] bool OptionalPinLess(const std::optional<std::uint32_t>& Left, const std::optional<std::uint32_t>& Right) noexcept
        {
            if (!Left.has_value() && Right.has_value())
            {
                return true;
            }
            if (Left.has_value() && !Right.has_value())
            {
                return false;
            }
            return !Left.has_value() || *Left < *Right;
        }

        [[nodiscard]] std::optional<VarType> ToServerGraphVariableType(const TypeDesc& Type)
        {
            if (Type.GetKind() == TypeDesc::Kind::Integer)
            {
                return VarType::Integer;
            }
            if (Type.GetKind() != TypeDesc::Kind::List || Type.GetElementType() == nullptr)
            {
                return std::nullopt;
            }
            switch (Type.GetElementType()->GetKind())
            {
            case TypeDesc::Kind::Integer: return VarType::IntegerList;
            case TypeDesc::Kind::Float: return VarType::FloatList;
            case TypeDesc::Kind::GUID: return VarType::GUIDList;
            case TypeDesc::Kind::PrefabId: return VarType::PrefabList;
            default: return std::nullopt;
            }
        }

        [[nodiscard]] bool IsValidServerGraphVariable(const ::GraphVariable& Variable)
        {
            const auto Type = ToServerGraphVariableType(
                Variable.type() == VarType::Integer ? TypeDesc::Integer() :
                    Variable.type() == VarType::IntegerList ? TypeDesc::List(TypeDesc::Integer()) :
                    Variable.type() == VarType::FloatList ? TypeDesc::List(TypeDesc::Float()) :
                    Variable.type() == VarType::GUIDList ? TypeDesc::List(TypeDesc::GUID()) :
                    Variable.type() == VarType::PrefabList ? TypeDesc::List(TypeDesc::PrefabId()) : TypeDesc{});
            if (Variable.name().empty() || !Type.has_value() || Variable.exposed() || Variable.structid() != 0 ||
                static_cast<std::int32_t>(Variable.keytype()) != 6 || static_cast<std::int32_t>(Variable.valuetype()) != 6 ||
                Variable.values().itemtype().classbase() != VarBase::ItemType::Server ||
                Variable.values().itemtype().type_server().type() != *Type ||
                Variable.values().itemtype().type_server().kind() != VarBase::ItemType::ServerType::Normal)
            {
                return false;
            }

            if (*Type == VarType::Integer)
            {
                return Variable.values().class_() == VarBase::IntBase && Variable.values().has_bint();
            }
            return Variable.values().class_() == VarBase::ArrayBase && Variable.values().alreadysetval() &&
                Variable.values().has_barray() && Variable.values().barray().entries_size() == 0;
        }

        void EncodeServerGraphVariable(const GiaResolvedGraphVariable& Variable, ::GraphVariable& ProtoVariable)
        {
            const VarType Type = *ToServerGraphVariableType(Variable.Type);
            ProtoVariable.set_name(Variable.Name);
            ProtoVariable.set_type(Type);
            ProtoVariable.set_exposed(Variable.Exposed);
            ProtoVariable.set_structid(0);
            ProtoVariable.set_keytype(static_cast<VarType>(6));
            ProtoVariable.set_valuetype(static_cast<VarType>(6));

            VarBase* Values = ProtoVariable.mutable_values();
            VarBase::ItemType* ItemType = Values->mutable_itemtype();
            ItemType->set_classbase(VarBase::ItemType::Server);
            ItemType->mutable_type_server()->set_type(Type);
            ItemType->mutable_type_server()->set_kind(VarBase::ItemType::ServerType::Normal);
            if (Type == VarType::Integer)
            {
                Values->set_class_(VarBase::IntBase);
                Values->set_alreadysetval(Variable.IntegerValue.has_value());
                if (Variable.IntegerValue.has_value())
                {
                    Values->mutable_bint()->set_val(*Variable.IntegerValue);
                }
                else
                {
                    Values->mutable_bint();
                }
                return;
            }

            Values->set_class_(VarBase::ArrayBase);
            Values->set_alreadysetval(true);
            Values->mutable_barray();
        }

        [[nodiscard]] DiagnosticCollection Materialize(std::vector<PendingDiagnostic> Diagnostics)
        {
            std::stable_sort(Diagnostics.begin(), Diagnostics.end(),
                [](const PendingDiagnostic& Left, const PendingDiagnostic& Right)
                {
                    if (Left.Stage != Right.Stage)
                    {
                        return static_cast<int>(Left.Stage) < static_cast<int>(Right.Stage);
                    }
                    if (Left.Code != Right.Code)
                    {
                        return static_cast<int>(Left.Code) < static_cast<int>(Right.Code);
                    }
                    if (Left.Node != Right.Node)
                    {
                        return OptionalNumberLess(Left.Node, Right.Node);
                    }
                    if (Left.Pin != Right.Pin)
                    {
                        return OptionalPinLess(Left.Pin, Right.Pin);
                    }
                    if (Left.ExternalIdentity != Right.ExternalIdentity)
                    {
                        return Left.ExternalIdentity < Right.ExternalIdentity;
                    }
                    if (Left.Message != Right.Message)
                    {
                        return Left.Message < Right.Message;
                    }
                    if (Left.Provenance.has_value() != Right.Provenance.has_value())
                    {
                        return !Left.Provenance.has_value();
                    }
                    if (Left.Provenance.has_value() && Left.Provenance != Right.Provenance)
                    {
                        return *Left.Provenance < *Right.Provenance;
                    }
                    return false;
                }
            );

            DiagnosticCollection Result;
            Result.reserve(Diagnostics.size());
            for (const PendingDiagnostic& Pending : Diagnostics)
            {
                Diagnostic DiagnosticValue{
                    .Severity = DiagnosticSeverity::Error,
                    .Code = Pending.Code,
                    .Message = Pending.Message
                };
                if (Pending.Node.has_value() && *Pending.Node <= std::numeric_limits<std::uint32_t>::max())
                {
                    DiagnosticValue.SourceNodeIdentifier = NodeIdentifier(static_cast<std::uint32_t>(*Pending.Node));
                }
                if (Pending.Pin.has_value() && DiagnosticValue.SourceNodeIdentifier.has_value())
                {
                    DiagnosticValue.SourcePinReference = PinReference{*DiagnosticValue.SourceNodeIdentifier, PinIdentifier(*Pending.Pin)};
                }
                if (!Pending.ExternalIdentity.empty())
                {
                    DiagnosticValue.ExternalIdentityKey = Pending.ExternalIdentity;
                }
                DiagnosticValue.PrimarySourceProvenance = Pending.Provenance;
                Result.push_back(std::move(DiagnosticValue));
            }
            return Result;
        }

        [[nodiscard]] DiagnosticCollection Failure(
            EncodingStage Stage,
            DiagnosticCode Code,
            std::string Message,
            const GiaResolvedNode* Node = nullptr,
            const GiaResolvedPin* Pin = nullptr)
        {
            return Materialize({
                PendingDiagnostic{
                    Stage,
                    Code,
                    std::move(Message),
                    Node == nullptr ? std::nullopt : std::optional<std::uint64_t>(Node->GraphNode.GetValue()),
                    Pin == nullptr ? std::nullopt : std::optional<std::uint32_t>(Pin->SemanticPin.GetValue()),
                    Node == nullptr ? std::string{} : Node->ExternalIdentity.GetKey(),
                    Node == nullptr ? std::nullopt : Node->MappingProvenance
                }
            });
        }

        [[nodiscard]] bool FitsInt32(std::int64_t Value) noexcept
        {
            return Value >= std::numeric_limits<std::int32_t>::min() && Value <= std::numeric_limits<std::int32_t>::max();
        }

        [[nodiscard]] std::optional<NodePin_Index_Kind> ToProtoPinKind(GiaPinKind Kind) noexcept
        {
            switch (Kind)
            {
            case GiaPinKind::InputFlow:
                return NodePin::Index::InFlow;
            case GiaPinKind::OutputFlow:
                return NodePin::Index::OutFlow;
            case GiaPinKind::InputParameter:
                return NodePin::Index::InParam;
            case GiaPinKind::OutputParameter:
                return NodePin::Index::OutParam;
            case GiaPinKind::Unknown:
            case GiaPinKind::ClientExecution:
            case GiaPinKind::ClientSignal:
                return std::nullopt;
            }
            return std::nullopt;
        }

        [[nodiscard]] GraphNode* FindProtoNode(NodeGraph& Graph, GiaResolvedNodeIndex NodeIndex) noexcept
        {
            for (int Index = 0; Index < Graph.nodes_size(); ++Index)
            {
                if (Graph.nodes(Index).nodeindex() == NodeIndex.GetValue())
                {
                    return Graph.mutable_nodes(Index);
                }
            }
            return nullptr;
        }

        [[nodiscard]] const NodePin* FindProtoPin(const GraphNode& Node, const GiaResolvedPinEndpoint& Endpoint) noexcept
        {
            const auto ProtoKind = ToProtoPinKind(Endpoint.Kind);
            if (!ProtoKind.has_value())
            {
                return nullptr;
            }
            for (int Index = 0; Index < Node.pins_size(); ++Index)
            {
                const NodePin& Pin = Node.pins(Index);
                if (Pin.has_i1() &&
                    Pin.has_i2() &&
                    Pin.i1().kind() == *ProtoKind &&
                    Pin.i1().index() == Endpoint.PrimaryIndex.GetValue() &&
                    Pin.i2().kind() == *ProtoKind &&
                    Pin.i2().index() == Endpoint.SecondaryIndex.GetValue())
                {
                    return &Pin;
                }
            }
            return nullptr;
        }

        void SetNodeProperty(NodeProperty& Property, NodeGraph_Id_Class Class, NodeProperty_Type Type, NodeGraph_Id_Kind Kind, std::int32_t NodeId)
        {
            Property.set_class_(Class);
            Property.set_type(Type);
            Property.set_kind(Kind);
            Property.set_nodeid(NodeId);
        }

        [[nodiscard]] bool SetPinIndex(NodePin_Index& Index, GiaPinKind Kind, GiaPinIndex PinIndexValue)
        {
            const auto ProtoKind = ToProtoPinKind(Kind);
            if (!ProtoKind.has_value())
            {
                return false;
            }
            Index.set_kind(*ProtoKind);
            Index.set_index(PinIndexValue.GetValue());
            return true;
        }

        [[nodiscard]] bool SetTypedValue(
            VarBase& Value,
            const GiaResolvedPin& Pin,
            GiaExportTargetProfile TargetProfile,
            const std::optional<LiteralValue>& Literal)
        {
            if (TargetProfile == GiaExportTargetProfile::ServerEntity)
            {
                const std::int32_t TypeCode = Pin.BackendTypeCode.GetValue();
                if (TypeCode == 6)
                {
                    if (Literal.has_value() && !Literal->Is<std::string>())
                    {
                        return false;
                    }
                    Value.set_class_(VarBase::StringBase);
                    Value.set_alreadysetval(Literal.has_value());
                    VarBase::ItemType* ItemType = Value.mutable_itemtype();
                    ItemType->set_classbase(VarBase::ItemType::Server);
                    ItemType->mutable_type_server()->set_type(VarType::String);
                    if (Literal.has_value())
                    {
                        Value.mutable_bstring()->set_val(*Literal->TryGet<std::string>());
                    }
                    return true;
                }
                if (TypeCode == 3)
                {
                    if (Literal.has_value() &&
                        (!Literal->Is<std::int64_t>() || !FitsInt32(*Literal->TryGet<std::int64_t>())))
                    {
                        return false;
                    }
                    Value.set_class_(VarBase::IntBase);
                    Value.set_alreadysetval(Literal.has_value());
                    VarBase::ItemType* ItemType = Value.mutable_itemtype();
                    ItemType->set_classbase(VarBase::ItemType::Server);
                    ItemType->mutable_type_server()->set_type(VarType::Integer);
                    if (Literal.has_value())
                    {
                        Value.mutable_bint()->set_val(static_cast<std::int32_t>(*Literal->TryGet<std::int64_t>()));
                    }
                    return true;
                }
                if (TypeCode == 4)
                {
                    if (Literal.has_value() && !Literal->Is<bool>())
                    {
                        return false;
                    }
                    Value.set_class_(VarBase::EnumBase);
                    Value.set_alreadysetval(Literal.has_value());
                    VarBase::ItemType* ItemType = Value.mutable_itemtype();
                    ItemType->set_classbase(VarBase::ItemType::Server);
                    ItemType->mutable_type_server()->set_type(VarType::Boolean);
                    if (Literal.has_value())
                    {
                        Value.mutable_benum()->set_val(*Literal->TryGet<bool>() ? 1 : 0);
                    }
                    return true;
                }
                if (TypeCode == 14)
                {
                    if (Literal.has_value() && !Literal->Is<EnumLiteralValue>())
                    {
                        return false;
                    }
                    Value.set_class_(VarBase::EnumBase);
                    Value.set_alreadysetval(Literal.has_value());
                    VarBase::ItemType* ItemType = Value.mutable_itemtype();
                    ItemType->set_classbase(VarBase::ItemType::Server);
                    ItemType->mutable_type_server()->set_type(VarType::EnumItem);
                    if (Literal.has_value())
                    {
                        const std::int64_t EnumValue = Literal->TryGet<EnumLiteralValue>()->GetValue();
                        if (!FitsInt32(EnumValue))
                        {
                            return false;
                        }
                        Value.mutable_benum()->set_val(static_cast<std::int32_t>(EnumValue));
                    }
                    return true;
                }
                if ((TypeCode != 1 && TypeCode != 2 && TypeCode != 7 && TypeCode != 8 && TypeCode != 10 && TypeCode != 12 &&
                     TypeCode != 21 && TypeCode != 23) || Literal.has_value())
                {
                    return false;
                }
                Value.set_class_(VarBase::IdBase);
                Value.set_alreadysetval(false);
                VarBase::ItemType* ItemType = Value.mutable_itemtype();
                ItemType->set_classbase(VarBase::ItemType::Server);
                ItemType->mutable_type_server()->set_type(static_cast<VarType>(TypeCode));
                return true;
            }

            if (Pin.BackendTypeCode.GetValue() != 5 && Pin.BackendTypeCode.GetValue() != 13)
            {
                return false;
            }

            Value.set_class_(VarBase::EnumBase);
            Value.set_alreadysetval(false);
            VarBase::ItemType* ItemType = Value.mutable_itemtype();
            ItemType->set_classbase(VarBase::ItemType::Client);
            ItemType->mutable_type_client()->set_type(static_cast<ClientVarType>(Pin.BackendTypeCode.GetValue()));

            // Sandbox writes the enum payload even when a client pin has no literal value.
            EnumBaseValue* EnumPayload = Value.mutable_benum();
            if (!Literal.has_value())
            {
                return true;
            }
            if (Literal->Is<bool>())
            {
                if (Pin.BackendTypeCode.GetValue() != 5)
                {
                    return false;
                }
                EnumPayload->set_val(*Literal->TryGet<bool>() ? 1 : 0);
                return true;
            }
            if (Literal->Is<EnumLiteralValue>())
            {
                const EnumLiteralValue& EnumValue = *Literal->TryGet<EnumLiteralValue>();
                if (Pin.BackendTypeCode.GetValue() != 13 || !FitsInt32(EnumValue.GetValue()))
                {
                    return false;
                }
                EnumPayload->set_val(static_cast<std::int32_t>(EnumValue.GetValue()));
                return true;
            }
            return false;
        }

        [[nodiscard]] bool SetPin(NodePin& ProtoPin, const GiaResolvedPin& Pin, GiaExportTargetProfile TargetProfile)
        {
            if (Pin.EmissionPolicy != GiaPinEmissionPolicy::Emit ||
                !SetPinIndex(*ProtoPin.mutable_i1(), Pin.Kind, Pin.PrimaryIndex) ||
                !SetPinIndex(*ProtoPin.mutable_i2(), Pin.Kind, Pin.SecondaryIndex))
            {
                return false;
            }

            if (Pin.Kind == GiaPinKind::InputParameter || Pin.Kind == GiaPinKind::OutputParameter)
            {
                ProtoPin.set_type(Pin.BackendTypeCode.GetValue());
                std::optional<LiteralValue> Literal;
                if (Pin.InputValue.has_value())
                {
                    Literal = Pin.InputValue->Literal;
                }
                if (!Pin.ConcreteValueIndex.has_value())
                {
                    return SetTypedValue(*ProtoPin.mutable_value(), Pin, TargetProfile, Literal);
                }

                VarBase ConcreteValue;
                if (!SetTypedValue(ConcreteValue, Pin, TargetProfile, Literal))
                {
                    return false;
                }
                VarBase* Wrapper = ProtoPin.mutable_value();
                Wrapper->set_class_(VarBase::ConcreteBase);
                Wrapper->set_alreadysetval(true);
                ConcreteBaseValue* WrappedValue = Wrapper->mutable_bconcretevalue();
                WrappedValue->set_indexofconcrete(*Pin.ConcreteValueIndex);
                *WrappedValue->mutable_value() = std::move(ConcreteValue);
                return true;
            }

            return Pin.LiteralEncoding == GiaLiteralEncodingKind::None;
        }

        // These templates are the system-defined composite graph units emitted by Sandbox for Monitor Signal.
        constexpr std::array<std::string_view, 4> MonitorSignalAccessoryTemplates{
            "CggQFyCCgICABhIIEBcggYCAgAYSCBAXIIOAgIAGEggQFyCEgICABhoOTW9uaXRvciBTaWduYWwoDHLhAgreAgrb"
            "AiIqChEIkU4QoJwBGPGrASiCgICABhIRCJFOEKCcARjxqwEogoCAgAYiACgBqgYKEAEaAggCIgBABLoGIwoTRXZl"
            "bnQgU291cmNlIEVudGl0eRABGgIIBCIEGAEgAUAGugYlChFFdmVudCBTb3VyY2UgR1VJRBABGgQIBBABIgYIARgC"
            "IAJAB7oGJgoUU2lnbmFsIFNvdXJjZSBFbnRpdHkQARoECAQQAiIEGAEgAUAI0gY/CgtTaWduYWwgTmFtZSIoCAUS"
            "HggFEAEiBQgBogYAygYQCg5DaGFvc1dhdmVTdGFydDABOgIIBCoECAYQAUAF2gZPCOoHsgZJCg5DaGFvc1dhdmVT"
            "dGFydBIRCJFOEKCcARjxqwEogoCAgAYaEQiRThCinAEY8asBKIOAgIAGIhEIkU4QoJwBGPGrASiEgICABsIMDk1v"
            "bml0b3IgU2lnbmFs2AwC4AwI",
            "CggQFyCBgICABhIIEBcggoCAgAYSCBAXIIOAgIAGEggQFyCEgICABhoLU2VuZCBTaWduYWwoDnL0AQrxAQruASIq"
            "ChEIkU4QoJwBGPGrASiBgICABhIRCJFOEKCcARjxqwEogYCAgAYiACgBogYKEAEaAggBIgBAAaoGChABGgIIAiIA"
            "QALSBj8KC1NpZ25hbCBOYW1lIigIBRIeCAUQASIFCAGiBgDKBhAKDkNoYW9zV2F2ZVN0YXJ0MAE6AggEKgQIBhAB"
            "QAPaBk8I6QeqBkkKDkNoYW9zV2F2ZVN0YXJ0EhEIkU4QoJwBGPGrASiCgICABhoRCJFOEKKcARjxqwEog4CAgAYi"
            "EQiRThCgnAEY8asBKISAgIAGwgwLU2VuZCBTaWduYWzYDAHgDAg=",
            "CggQFyCDgICABhIIEBcggoCAgAYSCBAXIIGAgIAGEggQFyCEgICABhogU2VuZCBTaWduYWwgdG8gU2VydmVyIE5v"
            "ZGUgR3JhcGgoDnKwAgqtAgqqAiInChEIkU4QopwBGPGrASiDgICABhIOCJFOEKKcARjwqwEo0A8iACgBogYKEAEa"
            "AggBIgBACaoGChABGgIIAiIAQArSBhsQARoCCAUiBAgCIAMqCwgFEAGiBgQIvJsMQAvSBksKC1NpZ25hbCBOYW1l"
            "EAEaBAgFEAEiLAgFEiAIBRABIgcIAqoGAhAJygYQCg5DaGFvc1dhdmVTdGFydCAJMAE6AggEKgQIBhABQAzaBk8I"
            "6QeqBkkKDkNoYW9zV2F2ZVN0YXJ0EhEIkU4QoJwBGPGrASiCgICABhoRCJFOEKCcARjxqwEogYCAgAYiEQiRThCg"
            "nAEY8asBKISAgIAGwgwgU2VuZCBTaWduYWwgdG8gU2VydmVyIE5vZGUgR3JhcGjYDAHgDAg=",
            "CggQFyCEgICABhIIEBcggYCAgAYSCBAXIIOAgIAGEggQFyCCgICABhohU2VuZCBDbGllbnQgU2NyaXB0ZWQgU2Vy"
            "dmVyU2lnbmFsKAxysAIKrQIKqgIiKgoRCJFOEKCcARjxqwEohICAgAYSEQiRThCgnAEY8asBKISAgIAGIgAoAaIG"
            "ChABGgIIASIAQA2qBgoQARoCCAIiAEAOsgYdCg1UYXJnZXQgUGxheWVyEAEaAggDIgQYASABQBDSBkUKEVNlcnZl"
            "clNpZ25hbCBOYW1lIigIBRIeCAUQASIFCAGiBgDKBhAKDkNoYW9zV2F2ZVN0YXJ0MAE6AggEKgQIBhABQA/aBk8I"
            "7gfiBkkKDkNoYW9zV2F2ZVN0YXJ0EhEIkU4QoJwBGPGrASiBgICABhoRCJFOEKKcARjxqwEog4CAgAYiEQiRThCg"
            "nAEY8asBKIKAgIAGwgwhU2VuZCBDbGllbnQgU2NyaXB0ZWQgU2VydmVyU2lnbmFs2AwB4AwI"
        };

        [[nodiscard]] bool DecodeBase64(std::string_view Encoded, std::string& Decoded)
        {
            constexpr std::string_view Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            std::uint32_t Accumulator = 0U;
            int BitCount = 0;
            bool SawPadding = false;
            Decoded.clear();

            for (const char Character : Encoded)
            {
                if (Character == '=')
                {
                    SawPadding = true;
                    continue;
                }
                if (SawPadding)
                {
                    return false;
                }

                const std::size_t Value = Alphabet.find(Character);
                if (Value == std::string_view::npos)
                {
                    return false;
                }

                Accumulator = (Accumulator << 6U) | static_cast<std::uint32_t>(Value);
                BitCount += 6;
                if (BitCount >= 8)
                {
                    BitCount -= 8;
                    Decoded.push_back(static_cast<char>((Accumulator >> static_cast<unsigned int>(BitCount)) & 0xFFU));
                }
            }
            return BitCount < 6;
        }

        [[nodiscard]] bool ReadVarint(std::string_view Bytes, std::size_t& Position, std::uint64_t& Value) noexcept
        {
            Value = 0U;
            for (unsigned int Shift = 0U; Shift < 70U; Shift += 7U)
            {
                if (Position >= Bytes.size())
                {
                    return false;
                }
                const std::uint8_t Current = static_cast<std::uint8_t>(Bytes[Position++]);
                if (Shift == 63U && Current > 1U)
                {
                    return false;
                }
                Value |= static_cast<std::uint64_t>(Current & 0x7FU) << Shift;
                if ((Current & 0x80U) == 0U)
                {
                    return true;
                }
            }
            return false;
        }

        void AppendVarint(std::string& Bytes, std::uint64_t Value)
        {
            while (Value >= 0x80U)
            {
                Bytes.push_back(static_cast<char>((Value & 0x7FU) | 0x80U));
                Value >>= 7U;
            }
            Bytes.push_back(static_cast<char>(Value));
        }

        [[nodiscard]] bool RewriteSignalNameFields(
            std::string_view Bytes,
            std::string_view OldName,
            std::string_view NewName,
            std::string& Rewritten,
            bool& Changed,
            std::size_t Depth = 0U)
        {
            if (Depth > 24U)
            {
                return false;
            }

            Rewritten.clear();
            Changed = false;
            std::size_t Position = 0U;
            while (Position < Bytes.size())
            {
                const std::size_t FieldStart = Position;
                std::uint64_t Tag = 0U;
                if (!ReadVarint(Bytes, Position, Tag) || (Tag >> 3U) == 0U)
                {
                    return false;
                }

                const std::uint32_t WireType = static_cast<std::uint32_t>(Tag & 7U);
                if (WireType == 0U)
                {
                    std::uint64_t Ignored = 0U;
                    if (!ReadVarint(Bytes, Position, Ignored))
                    {
                        return false;
                    }
                }
                else if (WireType == 1U)
                {
                    if (Bytes.size() - Position < 8U)
                    {
                        return false;
                    }
                    Position += 8U;
                }
                else if (WireType == 2U)
                {
                    const std::size_t TagEnd = Position;
                    std::uint64_t EncodedLength = 0U;
                    if (!ReadVarint(Bytes, Position, EncodedLength) || EncodedLength > Bytes.size() - Position)
                    {
                        return false;
                    }

                    const std::string_view Payload = Bytes.substr(Position, static_cast<std::size_t>(EncodedLength));
                    Position += static_cast<std::size_t>(EncodedLength);
                    if (Payload == OldName)
                    {
                        Rewritten.append(Bytes.substr(FieldStart, TagEnd - FieldStart));
                        AppendVarint(Rewritten, NewName.size());
                        Rewritten.append(NewName);
                        Changed = true;
                        continue;
                    }

                    std::string RewrittenPayload;
                    bool PayloadChanged = false;
                    if (RewriteSignalNameFields(Payload, OldName, NewName, RewrittenPayload, PayloadChanged, Depth + 1U) &&
                        PayloadChanged)
                    {
                        Rewritten.append(Bytes.substr(FieldStart, TagEnd - FieldStart));
                        AppendVarint(Rewritten, RewrittenPayload.size());
                        Rewritten.append(RewrittenPayload);
                        Changed = true;
                        continue;
                    }
                }
                else if (WireType == 5U)
                {
                    if (Bytes.size() - Position < 4U)
                    {
                        return false;
                    }
                    Position += 4U;
                }
                else
                {
                    return false;
                }

                Rewritten.append(Bytes.substr(FieldStart, Position - FieldStart));
            }
            return true;
        }

        [[nodiscard]] bool BuildMonitorSignalAccessories(std::string_view SignalName, std::vector<GraphUnit>& Accessories)
        {
            constexpr std::string_view TemplateSignalName = "ChaosWaveStart";
            Accessories.clear();
            Accessories.reserve(MonitorSignalAccessoryTemplates.size());

            for (const std::string_view Encoded : MonitorSignalAccessoryTemplates)
            {
                std::string TemplateBytes;
                if (!DecodeBase64(Encoded, TemplateBytes))
                {
                    return false;
                }

                std::string AccessoryBytes;
                bool Changed = false;
                if (!RewriteSignalNameFields(
                        TemplateBytes, TemplateSignalName, SignalName, AccessoryBytes, Changed) ||
                    !Changed)
                {
                    return false;
                }

                GraphUnit Accessory;
                if (!Accessory.ParseFromArray(AccessoryBytes.data(), static_cast<int>(AccessoryBytes.size())))
                {
                    return false;
                }
                Accessories.push_back(std::move(Accessory));
            }
            return true;
        }

        [[nodiscard]] bool IsMonitorSignalNode(const GiaResolvedNode& Node) noexcept
        {
            return Node.ExternalIdentity.GetKey() == "300001";
        }

        [[nodiscard]] std::optional<std::string> GetMonitorSignalName(const GiaResolvedNode& Node)
        {
            for (const GiaResolvedPin& Pin : Node.Pins)
            {
                if (Pin.SemanticPin.GetValue() != 4U || !Pin.InputValue.has_value() || !Pin.InputValue->Literal.has_value())
                {
                    continue;
                }
                const std::string* Name = Pin.InputValue->Literal->TryGet<std::string>();
                if (Name != nullptr && !Name->empty())
                {
                    return *Name;
                }
                return std::nullopt;
            }
            return std::nullopt;
        }

        [[nodiscard]] bool IsMonitorSignalDataOutput(const GiaResolvedPin& Pin) noexcept
        {
            return Pin.Kind == GiaPinKind::OutputParameter &&
                Pin.SemanticPin.GetValue() >= 1U &&
                Pin.SemanticPin.GetValue() <= 3U;
        }

        [[nodiscard]] bool IsMonitorSignalDataOutputConnected(
            const GiaResolvedBackendGraph& Graph,
            const GiaResolvedNode& Node,
            const GiaResolvedPin& Pin) noexcept
        {
            return std::any_of(
                Graph.GetDataConnections().begin(),
                Graph.GetDataConnections().end(),
                [&Node, &Pin](const GiaResolvedDataConnection& Connection)
                {
                    return Connection.Source.Node == Node.NodeIndex &&
                        Connection.Source.Kind == Pin.Kind &&
                        Connection.Source.PrimaryIndex == Pin.PrimaryIndex &&
                        Connection.Source.SecondaryIndex == Pin.SecondaryIndex;
                });
        }

        [[nodiscard]] bool SetMonitorSignalPin(NodePin& ProtoPin, const GiaResolvedPin& Pin)
        {
            if (Pin.SemanticPin.GetValue() == 0U)
            {
                ProtoPin.mutable_i1()->set_kind(NodePin::Index::OutFlow);
                ProtoPin.mutable_i2()->set_kind(NodePin::Index::OutFlow);
                ProtoPin.set_compositepinindex(4);
                return true;
            }

            if (Pin.SemanticPin.GetValue() == 4U)
            {
                if (!Pin.InputValue.has_value() || !Pin.InputValue->Literal.has_value())
                {
                    return false;
                }
                const std::string* SignalName = Pin.InputValue->Literal->TryGet<std::string>();
                if (SignalName == nullptr || SignalName->empty())
                {
                    return false;
                }

                ProtoPin.mutable_i1()->set_kind(NodePin::Index::ClientExecNode);
                VarBase* Value = ProtoPin.mutable_value();
                Value->set_class_(VarBase::StringBase);
                Value->set_alreadysetval(true);
                Value->mutable_itemtype()->set_classbase(VarBase::ItemType::Server);
                Value->mutable_itemtype()->mutable_type_server();
                Value->mutable_bstring()->set_val(*SignalName);
                ProtoPin.mutable_clientexecnode()->set_kind(NodePin::Index::ClientSignal);
                ProtoPin.mutable_clientexecnode()->set_index(1);
                ProtoPin.set_compositepinindex(5);
                return true;
            }

            if (!SetPin(ProtoPin, Pin, GiaExportTargetProfile::ServerEntity))
            {
                return false;
            }
            ProtoPin.set_compositepinindex(static_cast<std::int32_t>(Pin.SemanticPin.GetValue() + 5U));
            return true;
        }


        [[nodiscard]] bool SetGraphRoot(Root& RootValue, const GiaResolvedBackendGraph& Graph)
        {
            const GiaResolvedGraphHeader& Header = Graph.GetHeader();
            if (!FitsInt32(Header.GraphIdentifier.GetValue()))
            {
                return false;
            }

            const bool IsServerEntity = Header.TargetProfile == GiaExportTargetProfile::ServerEntity;
            RootValue.set_filepath(std::to_string(Header.UniqueIdentifier.GetValue()) + "-" +
                std::to_string(Header.TimestampSeconds) + "-" + std::to_string(Header.LevelIdentifier.GetValue()) +
                "-\\" + Header.AssetFileName);
            RootValue.set_gameversion("7.2.0");
            std::optional<std::string> MonitorSignalName;
            for (const GiaResolvedNode& Node : Graph.GetNodes())
            {
                if (!IsMonitorSignalNode(Node))
                {
                    continue;
                }
                if (!IsServerEntity)
                {
                    return false;
                }
                const std::optional<std::string> NodeSignalName = GetMonitorSignalName(Node);
                if (!NodeSignalName.has_value() ||
                    (MonitorSignalName.has_value() && *MonitorSignalName != *NodeSignalName))
                {
                    return false;
                }
                MonitorSignalName = *NodeSignalName;
            }

            GraphUnit* GraphUnitValue = RootValue.mutable_graph();
            GraphUnit_Id* GraphUnitId = GraphUnitValue->mutable_id();
            GraphUnitId->set_class_(IsServerEntity ? GraphUnit::Id::Basic : GraphUnit::Id::Node);
            GraphUnitId->set_type(IsServerEntity ? GraphUnit::Id::ServerGraph : GraphUnit::Id::ClientGraph);
            GraphUnitId->set_id(static_cast<std::int32_t>(Header.GraphIdentifier.GetValue()));
            GraphUnitValue->set_name(Header.GraphName);
            GraphUnitValue->set_which(IsServerEntity ? GraphUnit::EntityNode : GraphUnit::BooleanFilter);

            NodeGraph* NodeGraphValue = GraphUnitValue->mutable_graph()->mutable_inner()->mutable_graph();
            NodeGraph_Id* NodeGraphId = NodeGraphValue->mutable_id();
            NodeGraphId->set_class_(NodeGraph::Id::UserDefined);
            NodeGraphId->set_type(static_cast<NodeGraph::Id::Type>(Header.GraphType));
            NodeGraphId->set_kind(NodeGraph::Id::NodeGraph);
            NodeGraphId->set_id(Header.GraphIdentifier.GetValue());
            NodeGraphValue->set_name(Header.GraphName);
            if (!IsServerEntity)
            {
                NodeGraphValue->set_entryslotindex(Header.EntrySlotIndex);
                NodeGraphValue->set_evaluationinterval(Header.EvaluationInterval);
            }

            if (MonitorSignalName.has_value())
            {
                GraphUnit_Id* RelatedId = GraphUnitValue->add_relatedids();
                RelatedId->set_class_(GraphUnit::Id::AffiliatedNode);
                RelatedId->set_id(1610612738);
                std::vector<GraphUnit> Accessories;
                if (!BuildMonitorSignalAccessories(*MonitorSignalName, Accessories))
                {
                    return false;
                }
                for (GraphUnit& Accessory : Accessories)
                {
                    *RootValue.add_accessories() = std::move(Accessory);
                }
            }

            for (const GiaResolvedGraphVariable& Variable : Graph.GetVariables())
            {
                ::GraphVariable* ProtoVariable = NodeGraphValue->add_graphvalues();
                EncodeServerGraphVariable(Variable, *ProtoVariable);
            }

            for (const GiaResolvedNode& ResolvedNode : Graph.GetNodes())
            {
                GraphNode* ProtoNode = NodeGraphValue->add_nodes();
                ProtoNode->set_nodeindex(ResolvedNode.NodeIndex.GetValue());
                const NodeProperty::Type NodeType = IsServerEntity ? NodeProperty::Server : NodeProperty::Filter;
                const bool IsMonitorSignal = IsServerEntity && IsMonitorSignalNode(ResolvedNode);
                const NodeGraph::Id::Kind NodeKind = IsMonitorSignal ? NodeGraph::Id::SysGraph : NodeGraph::Id::SysCall;
                SetNodeProperty(*ProtoNode->mutable_genericid(), NodeGraph::Id::SystemDefined, NodeType, NodeKind, ResolvedNode.GenericNodeIdentifier.GetValue());
                if (!ResolvedNode.ConcreteNodeIdentifier.has_value())
                {
                    return false;
                }
                SetNodeProperty(*ProtoNode->mutable_concreteid(), NodeGraph::Id::SystemDefined, NodeType, NodeKind, ResolvedNode.ConcreteNodeIdentifier->GetValue());
                ProtoNode->set_x(ResolvedNode.Position.X);
                ProtoNode->set_y(ResolvedNode.Position.Y);
                if (IsMonitorSignal)
                {
                    ProtoNode->set_signalversion(1);
                }
                for (const GiaResolvedPin& Pin : ResolvedNode.Pins)
                {
                    if (Pin.EmissionPolicy != GiaPinEmissionPolicy::Emit ||
                        (IsMonitorSignal && IsMonitorSignalDataOutput(Pin) &&
                            !IsMonitorSignalDataOutputConnected(Graph, ResolvedNode, Pin)))
                    {
                        continue;
                    }
                    NodePin* ProtoPin = ProtoNode->add_pins();
                    if (!(IsMonitorSignal ? SetMonitorSignalPin(*ProtoPin, Pin) : SetPin(*ProtoPin, Pin, Header.TargetProfile)))
                    {
                        return false;
                    }
                }
            }

            for (const GiaResolvedDataConnection& Connection : Graph.GetDataConnections())
            {
                GraphNode* DestinationNode = FindProtoNode(*NodeGraphValue, Connection.Destination.Node);
                if (DestinationNode == nullptr)
                {
                    return false;
                }
                const GiaResolvedPinEndpoint& Destination = Connection.Destination;
                NodePin* DestinationPin = nullptr;
                for (int Index = 0; Index < DestinationNode->pins_size(); ++Index)
                {
                    NodePin* Candidate = DestinationNode->mutable_pins(Index);
                    if (Candidate->i1().kind() == NodePin::Index::InParam &&
                        Candidate->i1().index() == Destination.PrimaryIndex.GetValue() &&
                        Candidate->i2().index() == Destination.SecondaryIndex.GetValue())
                    {
                        DestinationPin = Candidate;
                        break;
                    }
                }
                if (DestinationPin == nullptr)
                {
                    return false;
                }
                NodeConnection* ProtoConnection = DestinationPin->add_connects();
                ProtoConnection->set_id(Connection.Source.Node.GetValue());
                if (!SetPinIndex(*ProtoConnection->mutable_connect(), Connection.Source.Kind, Connection.Source.PrimaryIndex) ||
                    !SetPinIndex(*ProtoConnection->mutable_connect2(), Connection.Source.Kind, Connection.Source.SecondaryIndex))
                {
                    return false;
                }
            }

            for (const GiaResolvedControlConnection& Connection : Graph.GetControlConnections())
            {
                GraphNode* SourceNode = FindProtoNode(*NodeGraphValue, Connection.Source.Node);
                if (SourceNode == nullptr)
                {
                    return false;
                }
                NodePin* SourcePin = nullptr;
                for (int Index = 0; Index < SourceNode->pins_size(); ++Index)
                {
                    NodePin* Candidate = SourceNode->mutable_pins(Index);
                    if (Candidate->i1().kind() == NodePin::Index::OutFlow &&
                        Candidate->i1().index() == Connection.Source.PrimaryIndex.GetValue() &&
                        Candidate->i2().index() == Connection.Source.SecondaryIndex.GetValue())
                    {
                        SourcePin = Candidate;
                        break;
                    }
                }
                if (SourcePin == nullptr)
                {
                    return false;
                }
                NodeConnection* ProtoConnection = SourcePin->add_connects();
                ProtoConnection->set_id(Connection.Destination.Node.GetValue());
                if (!SetPinIndex(*ProtoConnection->mutable_connect(), Connection.Destination.Kind, Connection.Destination.PrimaryIndex) ||
                    !SetPinIndex(*ProtoConnection->mutable_connect2(), Connection.Destination.Kind, Connection.Destination.SecondaryIndex))
                {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool SamePinIndex(const NodePin_Index& Actual, GiaPinKind ExpectedKind, GiaPinIndex ExpectedIndex) noexcept
        {
            const auto ProtoKind = ToProtoPinKind(ExpectedKind);
            return ProtoKind.has_value() &&
                Actual.kind() == *ProtoKind &&
                Actual.index() == ExpectedIndex.GetValue() &&
                !Actual.has_nodeid();
        }

        [[nodiscard]] bool ValidateVarBase(
            const VarBase& Value,
            const GiaResolvedPin& Pin,
            GiaExportTargetProfile TargetProfile)
        {
            const VarBase* TypedValue = &Value;
            if (Pin.ConcreteValueIndex.has_value())
            {
                if (Value.class_() != VarBase::ConcreteBase || !Value.alreadysetval() ||
                    Value.baseValues_case() != VarBase::kBConcreteValue ||
                    Value.bconcretevalue().indexofconcrete() != *Pin.ConcreteValueIndex ||
                    !Value.bconcretevalue().has_value())
                {
                    return false;
                }
                TypedValue = &Value.bconcretevalue().value();
            }

            if (TargetProfile == GiaExportTargetProfile::ServerEntity)
            {
                const std::int32_t TypeCode = Pin.BackendTypeCode.GetValue();
                const VarBase::Class ExpectedClass = TypeCode == 6
                    ? VarBase::StringBase
                    : TypeCode == 3
                        ? VarBase::IntBase
                        : TypeCode == 4 || TypeCode == 14
                            ? VarBase::EnumBase
                            : VarBase::IdBase;
                const std::int32_t ExpectedItemType = TypeCode == 4
                    ? static_cast<std::int32_t>(VarType::Boolean)
                    : TypeCode == 14
                        ? static_cast<std::int32_t>(VarType::EnumItem)
                        : TypeCode;
                if ((TypeCode != 1 && TypeCode != 2 && TypeCode != 3 && TypeCode != 4 && TypeCode != 6 && TypeCode != 7 &&
                     TypeCode != 8 && TypeCode != 10 && TypeCode != 12 && TypeCode != 14 && TypeCode != 21 && TypeCode != 23) ||
                    TypedValue->class_() != ExpectedClass ||
                    !TypedValue->has_itemtype() ||
                    TypedValue->itemtype().classbase() != VarBase::ItemType::Server ||
                    !TypedValue->itemtype().has_type_server() ||
                    static_cast<std::int32_t>(TypedValue->itemtype().type_server().type()) != ExpectedItemType)
                {
                    return false;
                }

                if (Pin.InputValue.has_value() && Pin.InputValue->Literal.has_value())
                {
                    if (TypeCode == 6)
                    {
                        return TypedValue->alreadysetval() && TypedValue->baseValues_case() == VarBase::kBString &&
                            TypedValue->bstring().val() == *Pin.InputValue->Literal->TryGet<std::string>();
                    }
                    if (TypeCode == 3)
                    {
                        return Pin.InputValue->Literal->Is<std::int64_t>() &&
                            FitsInt32(*Pin.InputValue->Literal->TryGet<std::int64_t>()) &&
                            TypedValue->alreadysetval() && TypedValue->baseValues_case() == VarBase::kBInt &&
                            TypedValue->bint().val() == *Pin.InputValue->Literal->TryGet<std::int64_t>();
                    }
                }
                if (TypeCode == 4 || TypeCode == 14)
                {
                    if (!Pin.InputValue.has_value() || !Pin.InputValue->Literal.has_value())
                    {
                        return !TypedValue->alreadysetval() && TypedValue->baseValues_case() == VarBase::BASEVALUES_NOT_SET;
                    }
                    if (!TypedValue->alreadysetval() || TypedValue->baseValues_case() != VarBase::kBEnum)
                    {
                        return false;
                    }
                    const LiteralValue& Literal = *Pin.InputValue->Literal;
                    const std::int32_t ExpectedValue = TypeCode == 4
                        ? (Literal.Is<bool>() ? (*Literal.TryGet<bool>() ? 1 : 0) : -1)
                        : (Literal.Is<EnumLiteralValue>() && FitsInt32(Literal.TryGet<EnumLiteralValue>()->GetValue())
                            ? static_cast<std::int32_t>(Literal.TryGet<EnumLiteralValue>()->GetValue())
                            : -1);
                    return ExpectedValue >= 0 && TypedValue->benum().val() == ExpectedValue;
                }
                return !TypedValue->alreadysetval() && TypedValue->baseValues_case() == VarBase::BASEVALUES_NOT_SET;
            }

            if (TypedValue->class_() != VarBase::EnumBase ||
                !TypedValue->has_itemtype() ||
                TypedValue->itemtype().classbase() != VarBase::ItemType::Client ||
                !TypedValue->itemtype().has_type_client() ||
                TypedValue->itemtype().type_client().type() != static_cast<ClientVarType>(Pin.BackendTypeCode.GetValue()))
            {
                return false;
            }

            if (Pin.InputValue.has_value() && Pin.InputValue->Literal.has_value())
            {
                if (TypedValue->alreadysetval() || TypedValue->baseValues_case() != VarBase::kBEnum)
                {
                    return false;
                }
                const LiteralValue& Literal = *Pin.InputValue->Literal;
                const std::int32_t Expected = Literal.Is<bool>()
                    ? (*Literal.TryGet<bool>() ? 1 : 0)
                    : static_cast<std::int32_t>(Literal.TryGet<EnumLiteralValue>()->GetValue());
                return TypedValue->benum().val() == Expected;
            }

            return !TypedValue->alreadysetval() && TypedValue->baseValues_case() == VarBase::kBEnum;
        }

        [[nodiscard]] bool ValidateMonitorSignalNodePins(const GraphNode& Node)
        {
            bool HasFlowOutput = false;
            bool HasSignalName = false;
            std::array<bool, 3> HasDataOutput{};
            for (int Index = 0; Index < Node.pins_size(); ++Index)
            {
                const NodePin& Pin = Node.pins(Index);
                if (!Pin.has_compositepinindex())
                {
                    return false;
                }

                const std::int32_t CompositePin = Pin.compositepinindex();
                if (CompositePin == 4)
                {
                    if (HasFlowOutput || !Pin.has_i1() || !Pin.has_i2() || Pin.has_value() || Pin.has_clientexecnode() ||
                        Pin.type() != 0 || Pin.i1().kind() != NodePin::Index::OutFlow || Pin.i1().index() != 0 ||
                        Pin.i2().kind() != NodePin::Index::OutFlow || Pin.i2().index() != 0)
                    {
                        return false;
                    }
                    for (const NodeConnection& Connection : Pin.connects())
                    {
                        if (!Connection.has_connect() || !Connection.has_connect2() ||
                            Connection.connect().kind() != NodePin::Index::InFlow ||
                            Connection.connect2().kind() != NodePin::Index::InFlow)
                        {
                            return false;
                        }
                    }
                    HasFlowOutput = true;
                    continue;
                }

                if (CompositePin == 5)
                {
                    if (HasSignalName || Pin.connects_size() != 0 || !Pin.has_i1() || Pin.has_i2() || !Pin.has_value() || Pin.type() != 0 ||
                        Pin.i1().kind() != NodePin::Index::ClientExecNode || Pin.i1().index() != 0 ||
                        !Pin.has_clientexecnode() || Pin.clientexecnode().kind() != NodePin::Index::ClientSignal ||
                        Pin.clientexecnode().index() != 1 || Pin.value().class_() != VarBase::StringBase ||
                        !Pin.value().alreadysetval() || Pin.value().baseValues_case() != VarBase::kBString ||
                        !Pin.value().has_itemtype() || Pin.value().itemtype().classbase() != VarBase::ItemType::Server ||
                        !Pin.value().itemtype().has_type_server() || Pin.value().bstring().val().empty())
                    {
                        return false;
                    }
                    HasSignalName = true;
                    continue;
                }

                if (CompositePin < 6 || CompositePin > 8 || Pin.connects_size() != 0 ||
                    !Pin.has_i1() || !Pin.has_i2() || !Pin.has_value() ||
                    Pin.has_clientexecnode())
                {
                    return false;
                }
                const std::size_t OutputIndex = static_cast<std::size_t>(CompositePin - 6);
                const std::int32_t ExpectedType = OutputIndex == 1U ? 2 : 1;
                const std::int32_t ExpectedIndex = static_cast<std::int32_t>(OutputIndex);
                if (HasDataOutput[OutputIndex] || Pin.i1().kind() != NodePin::Index::OutParam ||
                    Pin.i1().index() != ExpectedIndex || Pin.i2().kind() != NodePin::Index::OutParam ||
                    Pin.i2().index() != ExpectedIndex || Pin.type() != ExpectedType ||
                    Pin.value().class_() != VarBase::IdBase || Pin.value().alreadysetval() ||
                    !Pin.value().has_itemtype() || Pin.value().itemtype().classbase() != VarBase::ItemType::Server ||
                    !Pin.value().itemtype().has_type_server() ||
                    static_cast<std::int32_t>(Pin.value().itemtype().type_server().type()) != ExpectedType)
                {
                    return false;
                }
                HasDataOutput[OutputIndex] = true;
            }
            return HasFlowOutput && HasSignalName;
        }

        [[nodiscard]] bool ValidateDecodedStructure(const Root& RootValue, GiaExportTargetProfile TargetProfile)
        {
            if (!RootValue.has_graph() ||
                RootValue.filepath().empty() ||
                RootValue.has_modeflag() ||
                RootValue.gameversion() != "7.2.0")
            {
                return false;
            }

            const GraphUnit& GraphUnitValue = RootValue.graph();
            const bool IsServerEntity = TargetProfile == GiaExportTargetProfile::ServerEntity;
            if (!GraphUnitValue.has_id() ||
                GraphUnitValue.id().class_() != (IsServerEntity ? GraphUnit::Id::Basic : GraphUnit::Id::Node) ||
                GraphUnitValue.id().type() != (IsServerEntity ? GraphUnit::Id::ServerGraph : GraphUnit::Id::ClientGraph) ||
                GraphUnitValue.which() != (IsServerEntity ? GraphUnit::EntityNode : GraphUnit::BooleanFilter) ||
                GraphUnitValue.name().empty() ||
                GraphUnitValue.graphType_case() != GraphUnit::kGraph ||
                !GraphUnitValue.has_graph() ||
                !GraphUnitValue.graph().has_inner() ||
                !GraphUnitValue.graph().inner().has_graph())
            {
                return false;
            }

            const NodeGraph& NodeGraphValue = GraphUnitValue.graph().inner().graph();
            if (!NodeGraphValue.has_id() ||
                NodeGraphValue.id().class_() != NodeGraph::Id::UserDefined ||
                NodeGraphValue.id().type() != (IsServerEntity ? NodeGraph::Id::BasicNode : NodeGraph::Id::BooleanFilter) ||
                NodeGraphValue.id().kind() != NodeGraph::Id::NodeGraph ||
                NodeGraphValue.name().empty() ||
                NodeGraphValue.nodes_size() <= 0 ||
                NodeGraphValue.has_entryslotindex() == IsServerEntity ||
                NodeGraphValue.has_evaluationinterval() == IsServerEntity ||
                NodeGraphValue.compositepins_size() != 0 ||
                NodeGraphValue.comments_size() != 0 ||
                NodeGraphValue.affiliations_size() != 0)
            {
                return false;
            }

            for (int Index = 0; Index < NodeGraphValue.graphvalues_size(); ++Index)
            {
                const ::GraphVariable& Variable = NodeGraphValue.graphvalues(Index);
                if (!IsValidServerGraphVariable(Variable))
                {
                    return false;
                }
            }

            for (int Index = 0; Index < NodeGraphValue.nodes_size(); ++Index)
            {
                const GraphNode& Node = NodeGraphValue.nodes(Index);
                const NodeProperty::Type ExpectedNodeType = IsServerEntity ? NodeProperty::Server : NodeProperty::Filter;
                if (!Node.has_genericid() || !Node.has_concreteid())
                {
                    return false;
                }
                const bool IsMonitorSignal = IsServerEntity && Node.genericid().kind() == NodeGraph::Id::SysGraph;
                const NodeGraph::Id::Kind ExpectedNodeKind = IsMonitorSignal ? NodeGraph::Id::SysGraph : NodeGraph::Id::SysCall;
                if (Node.genericid().class_() != NodeGraph::Id::SystemDefined ||
                    Node.genericid().type() != ExpectedNodeType ||
                    Node.genericid().kind() != ExpectedNodeKind ||
                    Node.concreteid().class_() != NodeGraph::Id::SystemDefined ||
                    Node.concreteid().type() != ExpectedNodeType ||
                    Node.concreteid().kind() != ExpectedNodeKind ||
                    (IsMonitorSignal && (Node.genericid().nodeid() != 1610612738 || Node.concreteid().nodeid() != 1610612738)) ||
                    Node.has_signalversion() != IsMonitorSignal ||
                    (IsMonitorSignal && Node.signalversion() != 1) ||
                    Node.nodeindex() <= 0 ||
                    Node.has_comments() ||
                    Node.has_contextdeclaration() ||
                    Node.usingstruct_size() != 0 ||
                    Node.has_statusnodeextension())
                {
                    return false;
                }
                if (IsMonitorSignal)
                {
                    if (!ValidateMonitorSignalNodePins(Node))
                    {
                        return false;
                    }
                    continue;
                }
                for (int PinIndexValue = 0; PinIndexValue < Node.pins_size(); ++PinIndexValue)
                {
                    const NodePin& Pin = Node.pins(PinIndexValue);
                    if (!Pin.has_i1() ||
                        !Pin.has_i2() ||
                        Pin.i1().kind() != Pin.i2().kind() ||
                        !ToProtoPinKind(
                            Pin.i1().kind() == NodePin::Index::InFlow
                                ? GiaPinKind::InputFlow
                                : Pin.i1().kind() == NodePin::Index::OutFlow
                                    ? GiaPinKind::OutputFlow
                                    : Pin.i1().kind() == NodePin::Index::InParam
                                        ? GiaPinKind::InputParameter
                                        : Pin.i1().kind() == NodePin::Index::OutParam
                                            ? GiaPinKind::OutputParameter
                                            : GiaPinKind::Unknown).has_value() ||
                        Pin.has_clientexecnode() ||
                        Pin.has_compositepinindex())
                    {
                        return false;
                    }
                    const bool IsFlow = Pin.i1().kind() == NodePin::Index::InFlow || Pin.i1().kind() == NodePin::Index::OutFlow;
                    if ((IsFlow && Pin.has_value()) || (!IsFlow && !Pin.has_value()))
                    {
                        return false;
                    }
                    for (int ConnectionIndex = 0; ConnectionIndex < Pin.connects_size(); ++ConnectionIndex)
                    {
                        const NodeConnection& Connection = Pin.connects(ConnectionIndex);
                        if (!Connection.has_connect() ||
                            !Connection.has_connect2() ||
                            Connection.connect().kind() != Connection.connect2().kind())
                        {
                            return false;
                        }
                    }
                }
            }

            bool HasMonitorSignal = false;
            for (int Index = 0; Index < NodeGraphValue.nodes_size(); ++Index)
            {
                HasMonitorSignal = HasMonitorSignal ||
                    (NodeGraphValue.nodes(Index).has_genericid() &&
                        NodeGraphValue.nodes(Index).genericid().kind() == NodeGraph::Id::SysGraph);
            }
            if (HasMonitorSignal)
            {
                if (GraphUnitValue.relatedids_size() != 1 ||
                    GraphUnitValue.relatedids(0).class_() != GraphUnit::Id::AffiliatedNode ||
                    GraphUnitValue.relatedids(0).id() != 1610612738 ||
                    RootValue.accessories_size() != static_cast<int>(MonitorSignalAccessoryTemplates.size()))
                {
                    return false;
                }
            }
            else if (GraphUnitValue.relatedids_size() != 0 || RootValue.accessories_size() != 0)
            {
                return false;
            }
            return true;
        }

        [[nodiscard]] bool CompareDecodedModel(const Root& RootValue, const GiaResolvedBackendGraph& Graph)
        {
            const GiaResolvedGraphHeader& Header = Graph.GetHeader();
            const GraphUnit& GraphUnitValue = RootValue.graph();
            const NodeGraph& NodeGraphValue = GraphUnitValue.graph().inner().graph();
            const bool IsServerEntity = Header.TargetProfile == GiaExportTargetProfile::ServerEntity;
            const std::string ExpectedFilePath = std::to_string(Header.UniqueIdentifier.GetValue()) + "-" +
                std::to_string(Header.TimestampSeconds) + "-" + std::to_string(Header.LevelIdentifier.GetValue()) +
                "-\\" + Header.AssetFileName;
            std::optional<std::string> MonitorSignalName;
            for (const GiaResolvedNode& Node : Graph.GetNodes())
            {
                if (!IsMonitorSignalNode(Node))
                {
                    continue;
                }
                const std::optional<std::string> NodeSignalName = GetMonitorSignalName(Node);
                if (!IsServerEntity || !NodeSignalName.has_value() ||
                    (MonitorSignalName.has_value() && *MonitorSignalName != *NodeSignalName))
                {
                    return false;
                }
                MonitorSignalName = *NodeSignalName;
            }

            if (RootValue.filepath() != ExpectedFilePath ||
                RootValue.gameversion() != "7.2.0" ||
                GraphUnitValue.id().id() != Header.GraphIdentifier.GetValue() ||
                GraphUnitValue.id().class_() != (IsServerEntity ? GraphUnit::Id::Basic : GraphUnit::Id::Node) ||
                GraphUnitValue.id().type() != (IsServerEntity ? GraphUnit::Id::ServerGraph : GraphUnit::Id::ClientGraph) ||
                GraphUnitValue.which() != (IsServerEntity ? GraphUnit::EntityNode : GraphUnit::BooleanFilter) ||
                GraphUnitValue.name() != Header.GraphName ||
                NodeGraphValue.id().id() != Header.GraphIdentifier.GetValue() ||
                NodeGraphValue.id().type() != static_cast<NodeGraph::Id::Type>(Header.GraphType) ||
                NodeGraphValue.name() != Header.GraphName ||
                (!IsServerEntity && (NodeGraphValue.entryslotindex() != Header.EntrySlotIndex ||
                    NodeGraphValue.evaluationinterval() != Header.EvaluationInterval)) ||
                (IsServerEntity && (NodeGraphValue.has_entryslotindex() || NodeGraphValue.has_evaluationinterval())) ||
                NodeGraphValue.graphvalues_size() != static_cast<int>(Graph.GetVariables().size()) ||
                NodeGraphValue.nodes_size() != static_cast<int>(Graph.GetNodes().size()))
            {
                return false;
            }

            if (MonitorSignalName.has_value())
            {
                if (GraphUnitValue.relatedids_size() != 1 ||
                    GraphUnitValue.relatedids(0).class_() != GraphUnit::Id::AffiliatedNode ||
                    GraphUnitValue.relatedids(0).id() != 1610612738 ||
                    RootValue.accessories_size() != static_cast<int>(MonitorSignalAccessoryTemplates.size()))
                {
                    return false;
                }
                std::vector<GraphUnit> ExpectedAccessories;
                if (!BuildMonitorSignalAccessories(*MonitorSignalName, ExpectedAccessories))
                {
                    return false;
                }
                for (std::size_t Index = 0U; Index < ExpectedAccessories.size(); ++Index)
                {
                    if (ExpectedAccessories[Index].SerializeAsString() !=
                        RootValue.accessories(static_cast<int>(Index)).SerializeAsString())
                    {
                        return false;
                    }
                }
            }
            else if (GraphUnitValue.relatedids_size() != 0 || RootValue.accessories_size() != 0)
            {
                return false;
            }

            for (std::size_t VariableIndex = 0U; VariableIndex < Graph.GetVariables().size(); ++VariableIndex)
            {
                const GiaResolvedGraphVariable& Expected = Graph.GetVariables()[VariableIndex];
                const ::GraphVariable& Actual = NodeGraphValue.graphvalues(static_cast<int>(VariableIndex));
                if (!IsValidServerGraphVariable(Actual) || Actual.name() != Expected.Name ||
                    Actual.type() != *ToServerGraphVariableType(Expected.Type) ||
                    Actual.values().alreadysetval() != (*ToServerGraphVariableType(Expected.Type) == VarType::Integer
                        ? Expected.IntegerValue.has_value() : true) ||
                    (Expected.IntegerValue.has_value() && Actual.values().bint().val() != *Expected.IntegerValue))
                {
                    return false;
                }
            }

            for (std::size_t NodeIndex = 0U; NodeIndex < Graph.GetNodes().size(); ++NodeIndex)
            {
                const GiaResolvedNode& ExpectedNode = Graph.GetNodes()[NodeIndex];
                const GraphNode& ActualNode = NodeGraphValue.nodes(static_cast<int>(NodeIndex));
                const NodeProperty::Type ExpectedNodeType = IsServerEntity ? NodeProperty::Server : NodeProperty::Filter;
                const bool IsMonitorSignal = IsServerEntity && IsMonitorSignalNode(ExpectedNode);
                const NodeGraph::Id::Kind ExpectedNodeKind = IsMonitorSignal ? NodeGraph::Id::SysGraph : NodeGraph::Id::SysCall;
                if (ActualNode.nodeindex() != ExpectedNode.NodeIndex.GetValue() ||
                    ActualNode.genericid().class_() != NodeGraph::Id::SystemDefined ||
                    ActualNode.genericid().type() != ExpectedNodeType ||
                    ActualNode.genericid().kind() != ExpectedNodeKind ||
                    ActualNode.genericid().nodeid() != ExpectedNode.GenericNodeIdentifier.GetValue() ||
                    ActualNode.concreteid().class_() != NodeGraph::Id::SystemDefined ||
                    ActualNode.concreteid().type() != ExpectedNodeType ||
                    ActualNode.concreteid().kind() != ExpectedNodeKind ||
                    ActualNode.concreteid().nodeid() != ExpectedNode.ConcreteNodeIdentifier->GetValue() ||
                    ActualNode.has_signalversion() != IsMonitorSignal ||
                    (IsMonitorSignal && ActualNode.signalversion() != 1) ||
                    ActualNode.x() != ExpectedNode.Position.X ||
                    ActualNode.y() != ExpectedNode.Position.Y)
                {
                    return false;
                }

                std::size_t EmittedIndex = 0U;
                for (const GiaResolvedPin& ExpectedPin : ExpectedNode.Pins)
                {
                    if (ExpectedPin.EmissionPolicy == GiaPinEmissionPolicy::Omit ||
                        (IsMonitorSignal && IsMonitorSignalDataOutput(ExpectedPin) &&
                            !IsMonitorSignalDataOutputConnected(Graph, ExpectedNode, ExpectedPin)))
                    {
                        continue;
                    }
                    if (EmittedIndex >= static_cast<std::size_t>(ActualNode.pins_size()))
                    {
                        return false;
                    }
                    const NodePin& ActualPin = ActualNode.pins(static_cast<int>(EmittedIndex++));
                    if (IsMonitorSignal)
                    {
                        NodePin ExpectedActualPin;
                        NodePin ActualPinWithoutConnections = ActualPin;
                        ActualPinWithoutConnections.clear_connects();
                        if (!SetMonitorSignalPin(ExpectedActualPin, ExpectedPin) ||
                            ExpectedActualPin.SerializeAsString() != ActualPinWithoutConnections.SerializeAsString())
                        {
                            return false;
                        }
                        continue;
                    }
                    const auto ProtoKind = ToProtoPinKind(ExpectedPin.Kind);
                    const std::int32_t ExpectedType =
                        ExpectedPin.Kind == GiaPinKind::InputParameter || ExpectedPin.Kind == GiaPinKind::OutputParameter
                            ? ExpectedPin.BackendTypeCode.GetValue()
                            : 0;
                    if (!ProtoKind.has_value() ||
                        ActualPin.i1().kind() != *ProtoKind ||
                        ActualPin.i1().index() != ExpectedPin.PrimaryIndex.GetValue() ||
                        ActualPin.i2().kind() != *ProtoKind ||
                        ActualPin.i2().index() != ExpectedPin.SecondaryIndex.GetValue() ||
                        ActualPin.type() != ExpectedType)
                    {
                        return false;
                    }
                    if (ExpectedPin.Kind == GiaPinKind::InputFlow || ExpectedPin.Kind == GiaPinKind::OutputFlow)
                    {
                        if (ActualPin.has_value())
                        {
                            return false;
                        }
                    }
                    else if (!ActualPin.has_value() || !ValidateVarBase(ActualPin.value(), ExpectedPin, Header.TargetProfile))
                    {
                        return false;
                    }
                }
                if (EmittedIndex != static_cast<std::size_t>(ActualNode.pins_size()))
                {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool CompareConnection(const NodeConnection& Actual, const GiaResolvedPinEndpoint& Peer, bool Control) noexcept
        {
            return Actual.id() == Peer.Node.GetValue() &&
                Actual.has_connect() &&
                Actual.has_connect2() &&
                SamePinIndex(Actual.connect(), Peer.Kind, Peer.PrimaryIndex) &&
                SamePinIndex(Actual.connect2(), Peer.Kind, Peer.SecondaryIndex) &&
                ((Control && Peer.Kind == GiaPinKind::InputFlow) ||
                    (!Control && Peer.Kind == GiaPinKind::OutputParameter));
        }

        [[nodiscard]] bool CompareConnections(const Root& RootValue, const GiaResolvedBackendGraph& Graph)
        {
            const NodeGraph& NodeGraphValue = RootValue.graph().graph().inner().graph();
            std::size_t ActualConnectionCount = 0U;
            for (int NodeIndex = 0; NodeIndex < NodeGraphValue.nodes_size(); ++NodeIndex)
            {
                const GraphNode& Node = NodeGraphValue.nodes(NodeIndex);
                for (int PinIndexValue = 0; PinIndexValue < Node.pins_size(); ++PinIndexValue)
                {
                    ActualConnectionCount += static_cast<std::size_t>(Node.pins(PinIndexValue).connects_size());
                }
            }
            if (ActualConnectionCount != Graph.GetDataConnections().size() + Graph.GetControlConnections().size())
            {
                return false;
            }

            for (const GiaResolvedDataConnection& Expected : Graph.GetDataConnections())
            {
                const GraphNode* DestinationNode = nullptr;
                for (int Index = 0; Index < NodeGraphValue.nodes_size(); ++Index)
                {
                    if (NodeGraphValue.nodes(Index).nodeindex() == Expected.Destination.Node.GetValue())
                    {
                        DestinationNode = &NodeGraphValue.nodes(Index);
                        break;
                    }
                }
                if (DestinationNode == nullptr)
                {
                    return false;
                }
                const NodePin* DestinationPin = FindProtoPin(*DestinationNode, Expected.Destination);
                if (DestinationPin == nullptr)
                {
                    return false;
                }
                std::vector<const GiaResolvedDataConnection*> ExpectedForPin;
                for (const GiaResolvedDataConnection& Candidate : Graph.GetDataConnections())
                {
                    if (Candidate.Destination == Expected.Destination)
                    {
                        ExpectedForPin.push_back(&Candidate);
                    }
                }
                if (DestinationPin->connects_size() != static_cast<int>(ExpectedForPin.size()))
                {
                    return false;
                }
                const auto ExpectedIterator = std::find(ExpectedForPin.begin(), ExpectedForPin.end(), &Expected);
                if (ExpectedIterator == ExpectedForPin.end())
                {
                    return false;
                }
                const std::size_t ExpectedIndex = static_cast<std::size_t>(ExpectedIterator - ExpectedForPin.begin());
                if (!CompareConnection(DestinationPin->connects(static_cast<int>(ExpectedIndex)), Expected.Source, false))
                {
                    return false;
                }
            }

            for (const GiaResolvedControlConnection& Expected : Graph.GetControlConnections())
            {
                const GraphNode* SourceNode = nullptr;
                for (int Index = 0; Index < NodeGraphValue.nodes_size(); ++Index)
                {
                    if (NodeGraphValue.nodes(Index).nodeindex() == Expected.Source.Node.GetValue())
                    {
                        SourceNode = &NodeGraphValue.nodes(Index);
                        break;
                    }
                }
                if (SourceNode == nullptr)
                {
                    return false;
                }
                const NodePin* SourcePin = FindProtoPin(*SourceNode, Expected.Source);
                if (SourcePin == nullptr)
                {
                    return false;
                }
                std::vector<const GiaResolvedControlConnection*> ExpectedForPin;
                for (const GiaResolvedControlConnection& Candidate : Graph.GetControlConnections())
                {
                    if (Candidate.Source == Expected.Source)
                    {
                        ExpectedForPin.push_back(&Candidate);
                    }
                }
                if (SourcePin->connects_size() != static_cast<int>(ExpectedForPin.size()))
                {
                    return false;
                }
                const auto ExpectedIterator = std::find(ExpectedForPin.begin(), ExpectedForPin.end(), &Expected);
                if (ExpectedIterator == ExpectedForPin.end())
                {
                    return false;
                }
                const std::size_t ExpectedIndex = static_cast<std::size_t>(ExpectedIterator - ExpectedForPin.begin());
                if (!CompareConnection(SourcePin->connects(static_cast<int>(ExpectedIndex)), Expected.Destination, true))
                {
                    return false;
                }
            }
            return true;
        }
    }

#if defined(MILIASTRA_PHASE6_TEST_ACCESS)
    void GiaProtobufEncoderDetail::SetTestFailure(GiaProtobufEncoderTestFailure Failure) noexcept
    {
        g_TestFailure.store(Failure);
    }

    std::expected<GiaProtobufEncoderDetail::GiaProtobufTestSnapshot, DiagnosticCollection> GiaProtobufEncoderDetail::InspectForTesting(std::span<const std::byte> Bytes)
    {
        if (Bytes.size() > std::numeric_limits<int>::max())
        {
            return std::unexpected(Failure(EncodingStage::DecodeValidation, DiagnosticCode::GiaProtobufDecodeFailure, "The test protobuf inspection input is too large."));
        }

        Root RootValue;
        if (!RootValue.ParseFromArray(reinterpret_cast<const char*>(Bytes.data()), static_cast<int>(Bytes.size())))
        {
            return std::unexpected(Failure(EncodingStage::DecodeValidation, DiagnosticCode::GiaProtobufDecodeFailure, "The test protobuf inspection input could not be decoded."));
        }

        GiaProtobufTestSnapshot Result;
        Result.HasGraph = RootValue.has_graph();
        Result.FilePath = RootValue.filepath();
        Result.GameVersion = RootValue.gameversion();
        Result.HasModeFlag = RootValue.has_modeflag();
        Result.Accessories = static_cast<std::size_t>(RootValue.accessories_size());

        if (!Result.HasGraph)
        {
            return Result;
        }

        const GraphUnit& GraphUnitValue = RootValue.graph();
        if (GraphUnitValue.has_id())
        {
            Result.GraphClass = static_cast<std::int32_t>(GraphUnitValue.id().class_());
            Result.GraphType = static_cast<std::int32_t>(GraphUnitValue.id().type());
            Result.GraphUnitIdentifier = GraphUnitValue.id().id();
        }
        Result.GraphName = GraphUnitValue.name();
        Result.GraphWhich = static_cast<std::int32_t>(GraphUnitValue.which());
        Result.HasInner = GraphUnitValue.has_graph() && GraphUnitValue.graph().has_inner();

        if (!Result.HasInner)
        {
            return Result;
        }

        const NodeGraphWrapper& Wrapper = GraphUnitValue.graph();
        Result.HasInner = Wrapper.has_inner();
        if (!Result.HasInner)
        {
            return Result;
        }

        const NodeGraphWrapper_InnerWrapper& Inner = Wrapper.inner();
        Result.HasNodeGraph = Inner.has_graph();
        if (!Result.HasNodeGraph)
        {
            return Result;
        }

        const NodeGraph& NodeGraphValue = Inner.graph();
        if (NodeGraphValue.has_id())
        {
            Result.NodeGraphClass = static_cast<std::int32_t>(NodeGraphValue.id().class_());
            Result.NodeGraphType = static_cast<std::int32_t>(NodeGraphValue.id().type());
            Result.NodeGraphKind = static_cast<std::int32_t>(NodeGraphValue.id().kind());
            Result.NodeGraphIdentifier = NodeGraphValue.id().id();
        }
        Result.NodeGraphName = NodeGraphValue.name();
        Result.HasEntrySlot = NodeGraphValue.has_entryslotindex();
        Result.EntrySlot = NodeGraphValue.entryslotindex();
        Result.HasEvaluationInterval = NodeGraphValue.has_evaluationinterval();
        Result.EvaluationInterval = NodeGraphValue.evaluationinterval();
        Result.CompositePins = static_cast<std::size_t>(NodeGraphValue.compositepins_size());
        Result.Comments = static_cast<std::size_t>(NodeGraphValue.comments_size());
        Result.GraphValues = static_cast<std::size_t>(NodeGraphValue.graphvalues_size());
        Result.Affiliations = static_cast<std::size_t>(NodeGraphValue.affiliations_size());

        Result.Nodes.reserve(static_cast<std::size_t>(NodeGraphValue.nodes_size()));
        for (int NodeIndex = 0; NodeIndex < NodeGraphValue.nodes_size(); ++NodeIndex)
        {
            const GraphNode& ProtoNode = NodeGraphValue.nodes(NodeIndex);
            GiaProtobufTestNode& Node = Result.Nodes.emplace_back();
            Node.NodeIndex = ProtoNode.nodeindex();
            if (ProtoNode.has_genericid())
            {
                Node.GenericClass = static_cast<std::int32_t>(ProtoNode.genericid().class_());
                Node.GenericType = static_cast<std::int32_t>(ProtoNode.genericid().type());
                Node.GenericKind = static_cast<std::int32_t>(ProtoNode.genericid().kind());
                Node.GenericNodeId = ProtoNode.genericid().nodeid();
            }
            Node.HasConcrete = ProtoNode.has_concreteid();
            if (Node.HasConcrete)
            {
                Node.ConcreteClass = static_cast<std::int32_t>(ProtoNode.concreteid().class_());
                Node.ConcreteType = static_cast<std::int32_t>(ProtoNode.concreteid().type());
                Node.ConcreteKind = static_cast<std::int32_t>(ProtoNode.concreteid().kind());
                Node.ConcreteNodeId = ProtoNode.concreteid().nodeid();
            }
            Node.X = ProtoNode.x();
            Node.Y = ProtoNode.y();
            Node.Pins.reserve(static_cast<std::size_t>(ProtoNode.pins_size()));
            for (int PinIndex = 0; PinIndex < ProtoNode.pins_size(); ++PinIndex)
            {
                const NodePin& ProtoPin = ProtoNode.pins(PinIndex);
                GiaProtobufTestPin& Pin = Node.Pins.emplace_back();
                if (ProtoPin.has_i1())
                {
                    Pin.Kind = static_cast<std::int32_t>(ProtoPin.i1().kind());
                    Pin.PrimaryIndex = ProtoPin.i1().index();
                }
                if (ProtoPin.has_i2())
                {
                    Pin.SecondaryKind = static_cast<std::int32_t>(ProtoPin.i2().kind());
                    Pin.SecondaryIndex = ProtoPin.i2().index();
                }
                Pin.TypeCode = ProtoPin.type();
                Pin.HasValue = ProtoPin.has_value();
                if (Pin.HasValue)
                {
                    const VarBase& Value = ProtoPin.value();
                    Pin.AlreadySetValue = Value.alreadysetval();
                    if (Value.has_itemtype() && Value.itemtype().has_type_client())
                    {
                        Pin.ValueType = static_cast<std::int32_t>(Value.itemtype().type_client().type());
                    }
                    Pin.HasLiteral = Value.baseValues_case() == VarBase::kBEnum;
                    if (Pin.HasLiteral)
                    {
                        Pin.LiteralValue = Value.benum().val();
                    }
                }
                Pin.Connections.reserve(static_cast<std::size_t>(ProtoPin.connects_size()));
                for (int ConnectionIndex = 0; ConnectionIndex < ProtoPin.connects_size(); ++ConnectionIndex)
                {
                    const NodeConnection& ProtoConnection = ProtoPin.connects(ConnectionIndex);
                    GiaProtobufTestConnection& Connection = Pin.Connections.emplace_back();
                    Connection.PeerNodeIndex = ProtoConnection.id();
                    if (ProtoConnection.has_connect())
                    {
                        Connection.ConnectKind = static_cast<std::int32_t>(ProtoConnection.connect().kind());
                        Connection.ConnectIndex = ProtoConnection.connect().index();
                    }
                    if (ProtoConnection.has_connect2())
                    {
                        Connection.Connect2Kind = static_cast<std::int32_t>(ProtoConnection.connect2().kind());
                        Connection.Connect2Index = ProtoConnection.connect2().index();
                    }
                }
            }
        }
        return Result;
    }
#endif

    std::expected<GiaEncodedProtobuf, DiagnosticCollection> GiaProtobufEncoder::Encode(const GiaResolvedBackendGraph& Graph)
    {
#if defined(MILIASTRA_PHASE6_TEST_ACCESS)
        const GiaProtobufEncoderTestFailure TestFailure = g_TestFailure.exchange(GiaProtobufEncoderTestFailure::None);
#endif

        if (!Graph.IsValid())
        {
            return std::unexpected(Failure(EncodingStage::InputModelValidation, DiagnosticCode::InvalidGiaEncodingInput, "The resolved GIA backend graph is invalid."));
        }
        if (!FitsInt32(Graph.GetHeader().GraphIdentifier.GetValue()))
        {
            return std::unexpected(Failure(EncodingStage::InputModelValidation, DiagnosticCode::InvalidGiaEncodingInput, "The graph identifier cannot be represented by the GIA int32 field."));
        }

        Root RootValue;
        if (!SetGraphRoot(RootValue, Graph))
        {
            return std::unexpected(Failure(EncodingStage::ProtobufConstruction, DiagnosticCode::InvalidGiaProtobufConstruction, "The resolved graph could not be materialized as the bounded GIA Root structure."));
        }

#if defined(MILIASTRA_PHASE6_TEST_ACCESS)
        if (TestFailure == GiaProtobufEncoderTestFailure::Serialization)
        {
            return std::unexpected(Failure(EncodingStage::Serialization, DiagnosticCode::GiaProtobufSerializationFailure, "Injected serialization failure."));
        }
#endif

        std::string Serialized;
        bool SerializationSucceeded = false;
        {
            google::protobuf::io::StringOutputStream StringStream(&Serialized);
            google::protobuf::io::CodedOutputStream CodedStream(&StringStream);
            CodedStream.SetSerializationDeterministic(true);
            SerializationSucceeded = RootValue.SerializeToCodedStream(&CodedStream) && !CodedStream.HadError();
        }
        if (!SerializationSucceeded)
        {
            return std::unexpected(Failure(EncodingStage::Serialization, DiagnosticCode::GiaProtobufSerializationFailure, "The GIA Root protobuf could not be serialized."));
        }

#if defined(MILIASTRA_PHASE6_TEST_ACCESS)
        if (TestFailure == GiaProtobufEncoderTestFailure::Decode)
        {
            return std::unexpected(Failure(EncodingStage::DecodeValidation, DiagnosticCode::GiaProtobufDecodeFailure, "Injected decode failure."));
        }
#endif

        Root Decoded;
        if (Serialized.size() > std::numeric_limits<int>::max() ||
            !Decoded.ParseFromArray(Serialized.data(), static_cast<int>(Serialized.size())))
        {
            return std::unexpected(Failure(EncodingStage::DecodeValidation, DiagnosticCode::GiaProtobufDecodeFailure, "The serialized GIA Root protobuf could not be decoded."));
        }

#if defined(MILIASTRA_PHASE6_TEST_ACCESS)
        if (TestFailure == GiaProtobufEncoderTestFailure::MalformedDecodedStructure)
        {
            Decoded.mutable_graph()->clear_graph();
        }
        else if (TestFailure == GiaProtobufEncoderTestFailure::ModelMismatch)
        {
            Decoded.mutable_graph()->set_name("injected-mismatch");
        }
#endif

        if (!ValidateDecodedStructure(Decoded, Graph.GetHeader().TargetProfile))
        {
            return std::unexpected(Failure(EncodingStage::DecodeValidation, DiagnosticCode::InvalidGiaDecodedProtobuf, "The decoded GIA protobuf violates the bounded structural contract."));
        }
        if (!CompareDecodedModel(Decoded, Graph))
        {
            return std::unexpected(Failure(EncodingStage::ModelComparison, DiagnosticCode::GiaProtobufModelMismatch,
                "The decoded GIA protobuf nodes or graph variables do not match the resolved backend model."));
        }
        if (!CompareConnections(Decoded, Graph))
        {
            return std::unexpected(Failure(EncodingStage::ModelComparison, DiagnosticCode::GiaProtobufModelMismatch,
                "The decoded GIA protobuf connections do not match the resolved backend model."));
        }

        std::vector<std::byte> Bytes(Serialized.size());
        if (!Serialized.empty())
        {
            std::memcpy(Bytes.data(), Serialized.data(), Serialized.size());
        }
        return GiaEncodedProtobuf(std::move(Bytes));
    }
}
