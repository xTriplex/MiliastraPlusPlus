#pragma once

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "MiliastraPlusPlusGiaBackendMapping.h"

namespace MiliastraPlusPlus
{
    enum class GiaBackendInputValueSourceKind
    {
        DescriptorDefault,
        ExplicitLiteral,
        DataConnection
    };

    struct GiaBackendNodeTrace
    {
        NodeInstanceId GraphNode;
        NodeDescriptorId Descriptor;
        ExternalNodeIdentity ExternalIdentity;
        std::optional<SourceProvenance> DescriptorProvenance;
        std::optional<SourceProvenance> MappingProvenance;
    };

    struct GiaBackendGraphHeader
    {
        DescriptorCatalogueIdentity CatalogueIdentity;
        GiaBackendMappingSchemaVersion MappingSchemaVersion;
        GiaExportTargetProfile TargetProfile = GiaExportTargetProfile::ClientBooleanFilter;
        GiaExportMode Mode = GiaExportMode::Beyond;
        GiaGraphIdentifier GraphIdentifier;
        GiaGraphIdentifier LevelIdentifier;
        std::string GraphName;
        std::string AssetFileName;
        GiaUniqueIdentifier UniqueIdentifier;
        std::uint64_t TimestampSeconds = 0U;
        double EvaluationInterval = 0.0;
        std::int32_t GraphType = 0;
        std::int32_t GraphWhich = 0;

        [[nodiscard]] bool IsValid() const noexcept
        {
            if (!CatalogueIdentity.IsValid() ||
                MappingSchemaVersion.GetValue() != 1U ||
                Mode != GiaExportMode::Beyond ||
                !GraphIdentifier.IsValid() ||
                !LevelIdentifier.IsValid() ||
                GraphName.empty() ||
                AssetFileName.empty() ||
                !UniqueIdentifier.IsValid())
            {
                return false;
            }

            switch (TargetProfile)
            {
            case GiaExportTargetProfile::ClientBooleanFilter:
                return std::isfinite(EvaluationInterval) && EvaluationInterval >= 0.0 && GraphType == 20001 && GraphWhich == 10;
            case GiaExportTargetProfile::ServerEntity:
                return EvaluationInterval == 0.0 && GraphType == 20000 && GraphWhich == 9;
            }
            return false;
        }

        bool operator==(const GiaBackendGraphHeader&) const = default;
    };

    struct GiaBackendGraphVariable
    {
        std::string Name;
        TypeDesc Type = TypeDesc::Integer();
        std::optional<std::int32_t> IntegerValue;
        bool Exposed = false;

        [[nodiscard]] bool IsValid() const noexcept
        {
            if (Name.empty() || !Type.IsValid() || Exposed)
            {
                return false;
            }
            if (Type.GetKind() == TypeDesc::Kind::Integer)
            {
                return true;
            }
            if (Type.GetKind() != TypeDesc::Kind::List || Type.GetElementType() == nullptr || IntegerValue.has_value())
            {
                return false;
            }
            const TypeDesc::Kind ElementKind = Type.GetElementType()->GetKind();
            return ElementKind == TypeDesc::Kind::Integer || ElementKind == TypeDesc::Kind::Float ||
                ElementKind == TypeDesc::Kind::GUID || ElementKind == TypeDesc::Kind::PrefabId;
        }

        bool operator==(const GiaBackendGraphVariable&) const = default;
    };

    struct GiaBackendInputValue
    {
        PinIndex SemanticPin;
        TypeDesc SemanticType;
        GiaBackendInputValueSourceKind SourceKind = GiaBackendInputValueSourceKind::DescriptorDefault;
        std::optional<LiteralValue> Literal;

        [[nodiscard]] bool IsValid() const
        {
            if (!SemanticPin.IsValid() || !SemanticType.IsValid())
            {
                return false;
            }

            if (SourceKind == GiaBackendInputValueSourceKind::DataConnection)
            {
                return !Literal.has_value();
            }

            if (SourceKind != GiaBackendInputValueSourceKind::DescriptorDefault && SourceKind != GiaBackendInputValueSourceKind::ExplicitLiteral)
            {
                return false;
            }

            return Literal.has_value() && Literal->IsValid();
        }

        bool operator==(const GiaBackendInputValue&) const = default;
    };

    struct GiaBackendNode
    {
        GiaBackendNodeTrace Trace;
        GiaBackendNodeMapping Mapping;
        std::vector<GiaBackendInputValue> Inputs;

        [[nodiscard]] bool IsValid() const
        {
            if (!Trace.GraphNode.IsValid() ||
                !Trace.Descriptor.IsValid() ||
                !Trace.ExternalIdentity.IsValid() ||
                !Mapping.IsValid() ||
                Trace.ExternalIdentity != Mapping.GetExternalIdentity() ||
                !Mapping.GetGenericNodeIdentifier().IsValid() ||
                !Mapping.GetConcreteNodeIdentifier().has_value() ||
                !Mapping.GetConcreteNodeIdentifier()->IsValid())
            {
                return false;
            }

            for (std::size_t Index = 0U; Index < Mapping.GetPinMappings().size(); ++Index)
            {
                const GiaBackendPinMapping& MappingValue = Mapping.GetPinMappings()[Index];
                if (Index > 0U && Mapping.GetPinMappings()[Index - 1U].GetSemanticPinIndex() >= MappingValue.GetSemanticPinIndex())
                {
                    return false;
                }
            }

            for (std::size_t Index = 0U; Index < Inputs.size(); ++Index)
            {
                if (!Inputs[Index].IsValid())
                {
                    return false;
                }
                if (Index > 0U && Inputs[Index - 1U].SemanticPin >= Inputs[Index].SemanticPin)
                {
                    return false;
                }

                const GiaBackendPinMapping* PinMapping = FindPinMapping(Inputs[Index].SemanticPin);
                if (PinMapping == nullptr || !IsSupportedInputMappingTuple(Inputs[Index], *PinMapping))
                {
                    return false;
                }
            }

            return true;
        }

        bool operator==(const GiaBackendNode& Other) const
        {
            return Trace.GraphNode == Other.Trace.GraphNode &&
                Trace.Descriptor == Other.Trace.Descriptor &&
                Trace.ExternalIdentity == Other.Trace.ExternalIdentity &&
                Mapping == Other.Mapping &&
                Inputs == Other.Inputs;
        }

    private:
        [[nodiscard]] const GiaBackendPinMapping* FindPinMapping(PinIndex SemanticPin) const
        {
            for (const GiaBackendPinMapping& MappingValue : Mapping.GetPinMappings())
            {
                if (MappingValue.GetSemanticPinIndex() == SemanticPin)
                {
                    return &MappingValue;
                }
            }
            return nullptr;
        }

        [[nodiscard]] static bool IsLiteralCompatible(const LiteralValue& Literal, const TypeDesc& Type)
        {
            if (!Literal.IsValid() || !Type.IsValid())
            {
                return false;
            }

            switch (Type.GetKind())
            {
            case TypeDesc::Kind::Boolean:
                return Literal.Is<bool>();
            case TypeDesc::Kind::Integer:
                return Literal.Is<std::int64_t>();
            case TypeDesc::Kind::String:
                return Literal.Is<std::string>();
            case TypeDesc::Kind::Enum:
                return Literal.Is<EnumLiteralValue>() && Literal.TryGet<EnumLiteralValue>()->GetEnumTypeIdentity() == Type.GetEnumTypeIdentity();
            default:
                return false;
            }
        }

        [[nodiscard]] static bool IsSupportedInputMappingTuple(const GiaBackendInputValue& Input, const GiaBackendPinMapping& PinMapping)
        {
            if (PinMapping.GetPinKind() != GiaPinKind::InputParameter || PinMapping.GetEmissionPolicy() != GiaPinEmissionPolicy::Emit)
            {
                return false;
            }

            if (Input.SourceKind == GiaBackendInputValueSourceKind::DataConnection && !Input.Literal.has_value())
            {
                const std::int32_t TypeCode = PinMapping.GetBackendTypeCode().GetValue();
                if (Input.SemanticType.GetKind() == TypeDesc::Kind::Entity)
                {
                    return TypeCode == 1 && PinMapping.GetLiteralEncoding() == GiaLiteralEncodingKind::None;
                }
                if (Input.SemanticType.GetKind() == TypeDesc::Kind::GUID ||
                    Input.SemanticType.GetKind() == TypeDesc::Kind::PrefabId ||
                    Input.SemanticType.GetKind() == TypeDesc::Kind::Vector3)
                {
                    const std::int32_t ExpectedTypeCode = Input.SemanticType.GetKind() == TypeDesc::Kind::GUID ? 2 :
                        Input.SemanticType.GetKind() == TypeDesc::Kind::PrefabId ? 21 : 12;
                    return TypeCode == ExpectedTypeCode && PinMapping.GetLiteralEncoding() == GiaLiteralEncodingKind::None;
                }
                if (Input.SemanticType.GetKind() == TypeDesc::Kind::List && Input.SemanticType.GetElementType() != nullptr)
                {
                    const TypeDesc::Kind ElementKind = Input.SemanticType.GetElementType()->GetKind();
                    const std::int32_t ExpectedTypeCode = ElementKind == TypeDesc::Kind::Integer ? 8 :
                        ElementKind == TypeDesc::Kind::Float ? 10 :
                        ElementKind == TypeDesc::Kind::GUID ? 7 :
                        ElementKind == TypeDesc::Kind::PrefabId ? 23 : 0;
                    return ExpectedTypeCode != 0 && TypeCode == ExpectedTypeCode &&
                        PinMapping.GetLiteralEncoding() == GiaLiteralEncodingKind::None;
                }
            }

            if (Input.SemanticType.GetKind() == TypeDesc::Kind::Boolean)
            {
                const std::int32_t TypeCode = PinMapping.GetBackendTypeCode().GetValue();
                if ((TypeCode != 4 && TypeCode != 5) || PinMapping.GetLiteralEncoding() != GiaLiteralEncodingKind::Boolean)
                {
                    return false;
                }
            }
            else if (Input.SemanticType.GetKind() == TypeDesc::Kind::String)
            {
                if (PinMapping.GetBackendTypeCode().GetValue() != 6 ||
                    PinMapping.GetLiteralEncoding() != GiaLiteralEncodingKind::String)
                {
                    return false;
                }
            }
            else if (Input.SemanticType.GetKind() == TypeDesc::Kind::Integer)
            {
                if (PinMapping.GetBackendTypeCode().GetValue() != 3 ||
                    PinMapping.GetLiteralEncoding() != GiaLiteralEncodingKind::Integer)
                {
                    return false;
                }
            }
            else if (Input.SemanticType.GetKind() == TypeDesc::Kind::Enum)
            {
                const bool IsClientFilterReturn = Input.SemanticType.GetEnumTypeIdentity() == EnumTypeIdentity("filter_return_type") &&
                    PinMapping.GetBackendTypeCode().GetValue() == 13;
                const bool IsServerMathOperator = Input.SemanticType.GetEnumTypeIdentity() == EnumTypeIdentity("MathematicalOperator") &&
                    PinMapping.GetBackendTypeCode().GetValue() == 14;
                if ((!IsClientFilterReturn && !IsServerMathOperator) || PinMapping.GetLiteralEncoding() != GiaLiteralEncodingKind::Enum)
                {
                    return false;
                }
            }
            else
            {
                return false;
            }

            if (Input.SourceKind == GiaBackendInputValueSourceKind::DataConnection)
            {
                return !Input.Literal.has_value();
            }

            return Input.Literal.has_value() && IsLiteralCompatible(*Input.Literal, Input.SemanticType);
        }
    };

    struct GiaBackendDataConnection
    {
        NodeInstanceId SourceNode;
        PinIndex SourcePin;
        NodeInstanceId DestinationNode;
        PinIndex DestinationPin;
        TypeDesc ValueType;

        [[nodiscard]] bool IsValid() const
        {
            return SourceNode.IsValid() && SourcePin.IsValid() && DestinationNode.IsValid() && DestinationPin.IsValid() && ValueType.IsValid();
        }

        auto operator<=>(const GiaBackendDataConnection&) const = default;
    };

    struct GiaBackendControlConnection
    {
        NodeInstanceId SourceNode;
        PinIndex SourcePin;
        NodeInstanceId DestinationNode;
        PinIndex DestinationPin;

        [[nodiscard]] bool IsValid() const
        {
            return SourceNode.IsValid() && SourcePin.IsValid() && DestinationNode.IsValid() && DestinationPin.IsValid();
        }

        auto operator<=>(const GiaBackendControlConnection&) const = default;
    };

    class GiaBackendGraph;

    namespace GiaBackendGraphDetail
    {
        [[nodiscard]] GiaBackendGraph CreateForTesting(
            GiaBackendGraphHeader Header,
            std::vector<GiaBackendNode> Nodes,
            std::vector<GiaBackendDataConnection> DataConnections,
            std::vector<GiaBackendControlConnection> ControlConnections,
            std::vector<GiaBackendGraphVariable> Variables = {});
    }

    class GiaBackendGraph final
    {
    public:
        GiaBackendGraph(const GiaBackendGraph&) = default;
        GiaBackendGraph(GiaBackendGraph&&) = default;
        GiaBackendGraph& operator=(const GiaBackendGraph&) = default;
        GiaBackendGraph& operator=(GiaBackendGraph&&) = default;

        [[nodiscard]] const GiaBackendGraphHeader& GetHeader() const noexcept
        {
            return m_Header;
        }

        [[nodiscard]] const std::vector<GiaBackendNode>& GetNodes() const noexcept
        {
            return m_Nodes;
        }

        [[nodiscard]] const std::vector<GiaBackendDataConnection>& GetDataConnections() const noexcept
        {
            return m_DataConnections;
        }

        [[nodiscard]] const std::vector<GiaBackendControlConnection>& GetControlConnections() const noexcept
        {
            return m_ControlConnections;
        }

        [[nodiscard]] const std::vector<GiaBackendGraphVariable>& GetVariables() const noexcept
        {
            return m_Variables;
        }

        [[nodiscard]] bool IsValid() const
        {
            if (!m_Header.IsValid() || m_Nodes.empty() ||
                (!m_Variables.empty() && m_Header.TargetProfile != GiaExportTargetProfile::ServerEntity))
            {
                return false;
            }

            for (std::size_t Index = 0U; Index < m_Variables.size(); ++Index)
            {
                if (!m_Variables[Index].IsValid())
                {
                    return false;
                }
                for (std::size_t PriorIndex = 0U; PriorIndex < Index; ++PriorIndex)
                {
                    if (m_Variables[PriorIndex].Name == m_Variables[Index].Name)
                    {
                        return false;
                    }
                }
            }

            for (std::size_t Index = 0U; Index < m_Nodes.size(); ++Index)
            {
                if (!m_Nodes[Index].IsValid())
                {
                    return false;
                }
                if (Index > 0U && m_Nodes[Index - 1U].Trace.GraphNode >= m_Nodes[Index].Trace.GraphNode)
                {
                    return false;
                }
            }

            for (std::size_t Index = 0U; Index < m_DataConnections.size(); ++Index)
            {
                const GiaBackendDataConnection& Connection = m_DataConnections[Index];
                if (!Connection.IsValid() || !IsCanonicalConnectionOrder(m_DataConnections, Index))
                {
                    return false;
                }
                if (!ValidateDataConnection(Connection))
                {
                    return false;
                }
            }

            for (std::size_t Index = 0U; Index < m_ControlConnections.size(); ++Index)
            {
                const GiaBackendControlConnection& Connection = m_ControlConnections[Index];
                if (!Connection.IsValid() ||
                    !IsCanonicalConnectionOrder(m_ControlConnections, Index) ||
                    !ValidateControlConnection(Connection))
                {
                    return false;
                }
            }

            for (const GiaBackendNode& Node : m_Nodes)
            {
                for (const GiaBackendInputValue& Input : Node.Inputs)
                {
                    if (Input.SourceKind == GiaBackendInputValueSourceKind::DataConnection)
                    {
                        const std::size_t ConnectionCount = std::count_if(m_DataConnections.begin(), m_DataConnections.end(),
                            [&Node, &Input](const GiaBackendDataConnection& Connection)
                            {
                                return Connection.DestinationNode == Node.Trace.GraphNode && Connection.DestinationPin == Input.SemanticPin;
                            }
                        );
                        if (ConnectionCount != 1U)
                        {
                            return false;
                        }
                    }
                }
            }

            return true;
        }

        bool operator==(const GiaBackendGraph& Other) const
        {
            return m_Header == Other.m_Header && m_Nodes == Other.m_Nodes && m_DataConnections == Other.m_DataConnections &&
                m_ControlConnections == Other.m_ControlConnections && m_Variables == Other.m_Variables;
        }

    private:
        friend class GiaGraphLowerer;
        friend GiaBackendGraph GiaBackendGraphDetail::CreateForTesting(
            GiaBackendGraphHeader Header,
            std::vector<GiaBackendNode> Nodes,
            std::vector<GiaBackendDataConnection> DataConnections,
            std::vector<GiaBackendControlConnection> ControlConnections,
            std::vector<GiaBackendGraphVariable> Variables);

        GiaBackendGraph(
            GiaBackendGraphHeader Header,
            std::vector<GiaBackendNode> Nodes,
            std::vector<GiaBackendDataConnection> DataConnections,
            std::vector<GiaBackendControlConnection> ControlConnections,
            std::vector<GiaBackendGraphVariable> Variables)
            : m_Header(std::move(Header))
            , m_Nodes(std::move(Nodes))
            , m_DataConnections(std::move(DataConnections))
            , m_ControlConnections(std::move(ControlConnections))
            , m_Variables(std::move(Variables))
        {
        }

        [[nodiscard]] const GiaBackendNode* FindNode(NodeInstanceId Identifier) const
        {
            for (const GiaBackendNode& Node : m_Nodes)
            {
                if (Node.Trace.GraphNode == Identifier)
                {
                    return &Node;
                }
            }
            return nullptr;
        }

        [[nodiscard]] static bool IsCanonicalConnectionOrder(const std::vector<GiaBackendDataConnection>& Connections, std::size_t Index)
        {
            return Index == 0U || Connections[Index - 1U] < Connections[Index];
        }

        [[nodiscard]] static bool IsCanonicalConnectionOrder(const std::vector<GiaBackendControlConnection>& Connections, std::size_t Index)
        {
            return Index == 0U || Connections[Index - 1U] < Connections[Index];
        }

        [[nodiscard]] bool ValidateDataConnection(const GiaBackendDataConnection& Connection) const
        {
            const GiaBackendNode* Source = FindNode(Connection.SourceNode);
            const GiaBackendNode* Destination = FindNode(Connection.DestinationNode);
            if (Source == nullptr || Destination == nullptr)
            {
                return false;
            }

            const GiaBackendPinMapping* SourceMapping = FindMapping(*Source, Connection.SourcePin);
            const GiaBackendPinMapping* DestinationMapping = FindMapping(*Destination, Connection.DestinationPin);
            const GiaBackendInputValue* DestinationInput = FindInput(*Destination, Connection.DestinationPin);
            return SourceMapping != nullptr && DestinationMapping != nullptr &&
                DestinationInput != nullptr &&
                SourceMapping->GetPinKind() == GiaPinKind::OutputParameter &&
                DestinationMapping->GetPinKind() == GiaPinKind::InputParameter &&
                DestinationMapping->IsConnectable() &&
                DestinationMapping->GetEmissionPolicy() == GiaPinEmissionPolicy::Emit &&
                DestinationInput->SourceKind == GiaBackendInputValueSourceKind::DataConnection &&
                DestinationInput->SemanticType.IsCompatibleWith(Connection.ValueType);
        }

        [[nodiscard]] bool ValidateControlConnection(const GiaBackendControlConnection& Connection) const
        {
            const GiaBackendNode* Source = FindNode(Connection.SourceNode);
            const GiaBackendNode* Destination = FindNode(Connection.DestinationNode);
            if (Source == nullptr || Destination == nullptr)
            {
                return false;
            }

            const GiaBackendPinMapping* SourceMapping = FindMapping(*Source, Connection.SourcePin);
            const GiaBackendPinMapping* DestinationMapping = FindMapping(*Destination, Connection.DestinationPin);
            return SourceMapping != nullptr &&
                DestinationMapping != nullptr &&
                SourceMapping->GetPinKind() == GiaPinKind::OutputFlow &&
                DestinationMapping->GetPinKind() == GiaPinKind::InputFlow;
        }

        [[nodiscard]] static const GiaBackendPinMapping* FindMapping(const GiaBackendNode& Node, PinIndex Pin)
        {
            for (const GiaBackendPinMapping& Mapping : Node.Mapping.GetPinMappings())
            {
                if (Mapping.GetSemanticPinIndex() == Pin)
                {
                    return &Mapping;
                }
            }
            return nullptr;
        }

        [[nodiscard]] static const GiaBackendInputValue* FindInput(const GiaBackendNode& Node, PinIndex Pin)
        {
            for (const GiaBackendInputValue& Input : Node.Inputs)
            {
                if (Input.SemanticPin == Pin)
                {
                    return &Input;
                }
            }
            return nullptr;
        }

        GiaBackendGraphHeader m_Header;
        std::vector<GiaBackendNode> m_Nodes;
        std::vector<GiaBackendDataConnection> m_DataConnections;
        std::vector<GiaBackendControlConnection> m_ControlConnections;
        std::vector<GiaBackendGraphVariable> m_Variables;
    };

    namespace GiaBackendGraphDetail
    {
        inline GiaBackendGraph CreateForTesting(
            GiaBackendGraphHeader Header,
            std::vector<GiaBackendNode> Nodes,
            std::vector<GiaBackendDataConnection> DataConnections,
            std::vector<GiaBackendControlConnection> ControlConnections,
            std::vector<GiaBackendGraphVariable> Variables)
        {
            return GiaBackendGraph(std::move(Header), std::move(Nodes), std::move(DataConnections), std::move(ControlConnections), std::move(Variables));
        }
    }
}
