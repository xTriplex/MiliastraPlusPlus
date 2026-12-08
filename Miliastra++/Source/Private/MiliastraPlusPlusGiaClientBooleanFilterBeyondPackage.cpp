#include <cstdint>
#include <expected>
#include <string>
#include <utility>
#include <vector>

#include "MiliastraPlusPlusGiaClientBooleanFilterBeyondPackage.h"

namespace MiliastraPlusPlus
{
    namespace
    {
        constexpr std::int32_t BooleanBackendType = 5;
        constexpr std::int32_t EnumBackendType = 13;
        constexpr std::int64_t BooleanFilterReturnValue = 1000010;

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeBooleanFilterResultDescriptor()
        {
            const EnumTypeIdentity FilterReturnType("filter_return_type");
            std::vector<NormalizedPinRecord> Pins;
            Pins.emplace_back(
                "输出结果（布尔型）",
                TypeDesc::Boolean(),
                PinDirection::Input,
                PinCategory::Data,
                PinCardinality::Single,
                true,
                LiteralValue(LiteralValue::Data{false}));
            Pins.emplace_back(
                "filter返回类型",
                TypeDesc::Enum(FilterReturnType),
                PinDirection::Input,
                PinCategory::Data,
                PinCardinality::Single,
                true,
                LiteralValue(LiteralValue::Data{
                    EnumLiteralValue(FilterReturnType, BooleanFilterReturnValue)
                }));

            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("200000"),
                "节点图结束(布尔型)",
                {NodeAvailability::Client},
                std::move(Pins),
                std::nullopt,
                SourceProvenance("resources/client_node_metadata.json", "bool_filter/node_graph_end_boolean/200000"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeCursorActiveQueryDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("200284"),
                "获取光标是否激活",
                {NodeAvailability::Client},
                {
                    NormalizedPinRecord(
                        "是否激活",
                        TypeDesc::Boolean(),
                        PinDirection::Output,
                        PinCategory::Data,
                        PinCardinality::Single,
                        false)
                },
                std::nullopt,
                SourceProvenance("resources/client_node_metadata.json", "bool_filter/get_whether_cursor_is_active/200284"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeLogicalNotDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("200003"),
                "逻辑非运算",
                {NodeAvailability::Client},
                {
                    NormalizedPinRecord(
                        "输入值",
                        TypeDesc::Boolean(),
                        PinDirection::Input,
                        PinCategory::Data,
                        PinCardinality::Single,
                        true),
                    NormalizedPinRecord(
                        "结果",
                        TypeDesc::Boolean(),
                        PinDirection::Output,
                        PinCategory::Data,
                        PinCardinality::Single,
                        false)
                },
                std::nullopt,
                SourceProvenance("resources/client_node_metadata.json", "bool_filter/logical_not_operation/200003"));
        }

        [[nodiscard]] GiaBackendNodeMapping MakeBooleanFilterResultMapping()
        {
            const SourceProvenance Provenance(
                "resources/client_node_metadata.json",
                "bool_filter/node_graph_end_boolean/200000");
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("200000"),
                GiaNodeGenericId(200000),
                GiaNodeConcreteId(0),
                {
                    GiaBackendPinMapping(
                        PinIndex(0U),
                        GiaPinKind::InputParameter,
                        GiaPinIndex(0),
                        std::nullopt,
                        GiaBackendTypeCode(BooleanBackendType),
                        GiaLiteralEncodingKind::Boolean,
                        GiaPinEmissionPolicy::Emit,
                        true),
                    GiaBackendPinMapping(
                        PinIndex(1U),
                        GiaPinKind::InputParameter,
                        GiaPinIndex(1),
                        std::nullopt,
                        GiaBackendTypeCode(EnumBackendType),
                        GiaLiteralEncodingKind::Enum,
                        GiaPinEmissionPolicy::Emit,
                        true)
                },
                Provenance);
        }

        [[nodiscard]] GiaBackendNodeMapping MakeCursorActiveQueryMapping()
        {
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("200284"),
                GiaNodeGenericId(200284),
                GiaNodeConcreteId(1088),
                {
                    GiaBackendPinMapping(
                        PinIndex(0U),
                        GiaPinKind::OutputParameter,
                        GiaPinIndex(0),
                        std::nullopt,
                        GiaBackendTypeCode(BooleanBackendType),
                        GiaLiteralEncodingKind::Boolean,
                        GiaPinEmissionPolicy::Emit,
                        true)
                },
                SourceProvenance("resources/client_node_metadata.json", "bool_filter/get_whether_cursor_is_active/200284"));
        }

        [[nodiscard]] GiaBackendNodeMapping MakeLogicalNotMapping()
        {
            const SourceProvenance Provenance(
                "resources/client_node_metadata.json",
                "bool_filter/logical_not_operation/200003; src/definitions/nodes.ts result pin 0");
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("200003"),
                GiaNodeGenericId(200003),
                GiaNodeConcreteId(3),
                {
                    GiaBackendPinMapping(
                        PinIndex(0U),
                        GiaPinKind::InputParameter,
                        GiaPinIndex(0),
                        std::nullopt,
                        GiaBackendTypeCode(BooleanBackendType),
                        GiaLiteralEncodingKind::Boolean,
                        GiaPinEmissionPolicy::Emit,
                        true),
                    GiaBackendPinMapping(
                        PinIndex(1U),
                        GiaPinKind::OutputParameter,
                        GiaPinIndex(0),
                        std::nullopt,
                        GiaBackendTypeCode(BooleanBackendType),
                        GiaLiteralEncodingKind::Boolean,
                        GiaPinEmissionPolicy::Emit,
                        true)
                },
                Provenance);
        }
    }

    std::expected<GiaExportContext, DiagnosticCollection> GiaClientBooleanFilterBeyondPackage::CreateContext(
        GiaGraphIdentifier GraphIdentifier,
        std::string GraphName,
        GiaUniqueIdentifier UniqueIdentifier,
        GiaGraphIdentifier LevelIdentifier,
        std::uint64_t TimestampSeconds,
        std::string AssetFileName)
    {
        auto Catalogue = DescriptorCatalogueBuilder::Build(
            "genshin-ts.client-nodegraph",
            std::string(SourceRevision),
            CurrentDescriptorCatalogueSemanticSchemaVersion,
            {
                MakeBooleanFilterResultDescriptor(),
                MakeCursorActiveQueryDescriptor(),
                MakeLogicalNotDescriptor()
            });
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
                GiaBackendMappingSchemaVersion(BackendMappingSchemaVersion),
                TargetProfile,
                Mode),
            {
                MakeBooleanFilterResultMapping(),
                MakeCursorActiveQueryMapping(),
                MakeLogicalNotMapping()
            });
        if (!MappingPackage.has_value())
        {
            return std::unexpected(MappingPackage.error());
        }

        auto Configuration = GiaExportConfiguration::Create(
            TargetProfile,
            Mode,
            GraphIdentifier,
            std::move(GraphName),
            UniqueIdentifier,
            std::nullopt,
            LevelIdentifier,
            TimestampSeconds,
            std::move(AssetFileName));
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
}
