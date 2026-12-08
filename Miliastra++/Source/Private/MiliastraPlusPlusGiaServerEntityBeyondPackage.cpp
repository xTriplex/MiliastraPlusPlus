#include <cstdint>
#include <expected>
#include <string>
#include <utility>
#include <vector>

#include "MiliastraPlusPlusGiaServerEntityBeyondPackage.h"

namespace MiliastraPlusPlus
{
    namespace
    {
        [[nodiscard]] NormalizedNodeDescriptorRecord MakeEntityCreatedDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("71"),
                "When Entity Is Created",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord(
                        "execution",
                        TypeDesc::Flow(),
                        PinDirection::Output,
                        PinCategory::Execution),
                    NormalizedPinRecord(
                        "event entity",
                        TypeDesc::Entity(),
                        PinDirection::Output,
                        PinCategory::Data,
                        PinCardinality::Single,
                        false),
                    NormalizedPinRecord(
                        "event guid",
                        TypeDesc::GUID(),
                        PinDirection::Output,
                        PinCategory::Data,
                        PinCardinality::Single,
                        false)
                },
                EntryControlSchema{PinIndex(0U)},
                SourceProvenance(
                    "resources/server_node_static_metadata.json; "
                    "src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; "
                    "src/compiler/ir_to_gia_transform/index.ts",
                    "entity/when_entity_is_created/71"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeMonitorSignalDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("300001"),
                "Monitor Signal",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("execution", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution),
                    NormalizedPinRecord("event entity", TypeDesc::Entity(), PinDirection::Output, PinCategory::Data,
                        PinCardinality::Single, false),
                    NormalizedPinRecord("event guid", TypeDesc::GUID(), PinDirection::Output, PinCategory::Data,
                        PinCardinality::Single, false),
                    NormalizedPinRecord("signal source entity", TypeDesc::Entity(), PinDirection::Output, PinCategory::Data,
                        PinCardinality::Single, false),
                    NormalizedPinRecord("signal name", TypeDesc::String(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true)
                },
                EntryControlSchema{PinIndex(0U)},
                SourceProvenance(
                    "src/compiler/ir_to_gia_transform/mappings.ts; "
                    "src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_pin_records.ts; "
                    "src/runtime/core.ts",
                    "SPECIAL_NODE_IDS.monitor_signal=300001; Monitor Signal pins Str -> Ety,Gid,Ety"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakePrintStringDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("1"),
                "Print String",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord(
                        "execution input",
                        TypeDesc::Flow(),
                        PinDirection::Input,
                        PinCategory::Execution,
                        PinCardinality::Multiple),
                    NormalizedPinRecord(
                        "execution output",
                        TypeDesc::Flow(),
                        PinDirection::Output,
                        PinCategory::Execution),
                    NormalizedPinRecord(
                        "string",
                        TypeDesc::String(),
                        PinDirection::Input,
                        PinCategory::Data,
                        PinCardinality::Single,
                        true)
                },
                SequenceControlSchema{PinIndex(0U), PinIndex(1U), true},
                SourceProvenance(
                    "resources/server_node_static_metadata.json; "
                    "src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; "
                    "src/compiler/ir_to_gia_transform/index.ts",
                    "server/print_string/1"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeDoubleBranchDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("2"),
                "Double Branch",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("execution input", TypeDesc::Flow(), PinDirection::Input, PinCategory::Execution),
                    NormalizedPinRecord("condition", TypeDesc::Boolean(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("true output", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution),
                    NormalizedPinRecord("false output", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution)
                },
                BranchControlSchema{PinIndex(0U), PinIndex(1U), PinIndex(2U), PinIndex(3U)},
                SourceProvenance(
                    "resources/server_node_static_metadata.json; node_data/node_pin_records.ts; "
                    "src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; "
                    "src/definitions/nodes.ts",
                    "Double_Branch/2; true and false source indices are 0 and 1"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeFiniteLoopDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("5"),
                "Finite Loop",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("execution input", TypeDesc::Flow(), PinDirection::Input, PinCategory::Execution),
                    NormalizedPinRecord("break input", TypeDesc::Flow(), PinDirection::Input, PinCategory::Execution,
                        PinCardinality::Multiple),
                    NormalizedPinRecord("body output", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution),
                    NormalizedPinRecord("exit output", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution),
                    NormalizedPinRecord("loop start", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("loop end", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("loop value", TypeDesc::Integer(), PinDirection::Output, PinCategory::Data,
                        PinCardinality::Single, false),
                    NormalizedPinRecord("repeat role", TypeDesc::Flow(), PinDirection::Input, PinCategory::Execution,
                        PinCardinality::Multiple)
                },
                LoopControlSchema{
                    PinIndex(0U), PinIndex(2U), PinIndex(3U), PinIndex(7U), PinIndex(1U),
                    LoopExitPolicy::Finite, std::nullopt
                },
                SourceProvenance(
                    "resources/server_node_static_metadata.json; "
                    "src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; "
                    "src/definitions/nodes.ts",
                    "server/finite_loop/5; repeat role is implicit when the native loop body ends"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeBreakLoopDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("6"),
                "Break Loop",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("execution input", TypeDesc::Flow(), PinDirection::Input, PinCategory::Execution),
                    NormalizedPinRecord("execution output", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution)
                },
                SequenceControlSchema{PinIndex(0U), PinIndex(1U)},
                SourceProvenance(
                    "resources/server_node_static_metadata.json; "
                    "src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; "
                    "scripts/client-nodegraph/smoke-client-exec-bindings.ts",
                    "server/break_loop/6"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeSetIntGraphVariableDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("323"),
                "Set Node Graph Variable (Int)",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("execution input", TypeDesc::Flow(), PinDirection::Input, PinCategory::Execution),
                    NormalizedPinRecord("execution output", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution),
                    NormalizedPinRecord("name", TypeDesc::String(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("value", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data),
                    NormalizedPinRecord("trigger event", TypeDesc::Boolean(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true, LiteralValue(LiteralValue::Data{true}))
                },
                SequenceControlSchema{PinIndex(0U), PinIndex(1U)},
                SourceProvenance("resources/server_node_static_metadata.json; node_data/node_id.ts", "Set_Node_Graph_Variable__Int/323"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeGetIntGraphVariableDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("339"),
                "Get Node Graph Variable (Int)",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("name", TypeDesc::String(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("value", TypeDesc::Integer(), PinDirection::Output, PinCategory::Data,
                        PinCardinality::Single, false)
                },
                std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; node_data/node_id.ts", "Get_Node_Graph_Variable__Int/337/339"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeGetFloatListGraphVariableDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("346"),
                "Get Node Graph Variable (Float List)",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("name", TypeDesc::String(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("value", TypeDesc::List(TypeDesc::Float()), PinDirection::Output,
                        PinCategory::Data, PinCardinality::Single, false)
                },
                std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; node_data/node_id.ts",
                    "Get_Node_Graph_Variable__List_Float/337/346"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeGetGuidListGraphVariableDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("343"),
                "Get Node Graph Variable (GUID List)",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("name", TypeDesc::String(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("value", TypeDesc::List(TypeDesc::GUID()), PinDirection::Output,
                        PinCategory::Data, PinCardinality::Single, false)
                },
                std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; node_data/node_id.ts",
                    "Get_Node_Graph_Variable__List_GUID/337/343"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeIntegerAdditionDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("200"),
                "Addition (Int)",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("left", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("right", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("result", TypeDesc::Integer(), PinDirection::Output, PinCategory::Data,
                        PinCardinality::Single, false)
                },
                std::nullopt,
                SourceProvenance(
                    "resources/server_node_static_metadata.json; node_data/node_id.ts; Sandbox-authored TestGraph.gia",
                    "Addition__Int/200; two integer inputs and one integer output"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeIntegerGreaterThanDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("232"),
                "Greater Than (Int)",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("left", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("right", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("result", TypeDesc::Boolean(), PinDirection::Output, PinCategory::Data,
                        PinCardinality::Single, false)
                },
                std::nullopt,
                SourceProvenance(
                    "resources/server_node_static_metadata.json; node_data/node_pin_records.ts; "
                    "src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; "
                    "src/definitions/nodes.ts",
                    "Greater_Than__Int/232"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeIntegerSubtractionDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("202"),
                "Subtraction (Int)",
                {NodeAvailability::Server},
                {
                    NormalizedPinRecord("left", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("right", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data,
                        PinCardinality::Single, true),
                    NormalizedPinRecord("result", TypeDesc::Integer(), PinDirection::Output, PinCategory::Data,
                        PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance(
                    "resources/server_node_static_metadata.json; node_data/node_id.ts; Sandbox-authored TestGraph.gia",
                    "Subtraction__Int/202; two integer inputs and one integer output"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeStartTimerDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("79"), "Start Timer", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("execution input", TypeDesc::Flow(), PinDirection::Input, PinCategory::Execution),
                    NormalizedPinRecord("execution output", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution),
                    NormalizedPinRecord("target entity", TypeDesc::Entity(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, false),
                    NormalizedPinRecord("timer name", TypeDesc::String(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("loop", TypeDesc::Boolean(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("timer sequence", TypeDesc::List(TypeDesc::Float()), PinDirection::Input, PinCategory::Data, PinCardinality::Single, false)
                },
                SequenceControlSchema{PinIndex(0U), PinIndex(1U)},
                SourceProvenance("resources/server_node_static_metadata.json; src/definitions/nodes.ts; src/compiler/ir_to_gia_transform/index.ts", "server/start_timer/79"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeTimerEventDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("83"), "When Timer Is Triggered", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("execution", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution),
                    NormalizedPinRecord("event entity", TypeDesc::Entity(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false),
                    NormalizedPinRecord("event guid", TypeDesc::GUID(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false),
                    NormalizedPinRecord("timer name", TypeDesc::String(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false),
                    NormalizedPinRecord("sequence index", TypeDesc::Integer(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false),
                    NormalizedPinRecord("loop count", TypeDesc::Integer(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false),
                    NormalizedPinRecord("context GUID", TypeDesc::GUID(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false)
                },
                EntryControlSchema{PinIndex(0U)},
                SourceProvenance("resources/server_node_static_metadata.json; src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts", "server/when_timer_is_triggered/83"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakePrefabListGetDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("559"), "Get Prefab ID From List", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("list", TypeDesc::List(TypeDesc::PrefabId()), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("index", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("value", TypeDesc::PrefabId(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; src/definitions/nodes.ts", "server/get_corresponding_value_from_list/prefab/559"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeGetPrefabListGraphVariableDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("541"), "Get Prefab List Graph Variable", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("variable name", TypeDesc::String(), PinDirection::Input,
                        PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("variable value", TypeDesc::List(TypeDesc::PrefabId()), PinDirection::Output,
                        PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; node_data/node_id.ts; gia.proto",
                    "Get_Node_Graph_Variable__List_Prefab/337/541; output VarType::PrefabList=23"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeGetIntListGraphVariableDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("344"), "Get Integer List Graph Variable", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("variable name", TypeDesc::String(), PinDirection::Input,
                        PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("variable value", TypeDesc::List(TypeDesc::Integer()), PinDirection::Output,
                        PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; node_data/node_id.ts; gia.proto",
                    "Get_Node_Graph_Variable__List_Int/337/344; output VarType::IntegerList=8"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakePrefabListLengthDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("563"), "Get Prefab ID List Length", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("list", TypeDesc::List(TypeDesc::PrefabId()), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("length", TypeDesc::Integer(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; src/definitions/nodes.ts", "server/get_list_length/prefab/563"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeGuidListGetDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("131"), "Get GUID From List", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("list", TypeDesc::List(TypeDesc::GUID()), PinDirection::Input,
                        PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("index", TypeDesc::Integer(), PinDirection::Input,
                        PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("value", TypeDesc::GUID(), PinDirection::Output,
                        PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; node_data/node_id.ts; src/definitions/nodes.ts",
                    "server/get_corresponding_value_from_list/guid/131; generic node 128"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeGuidListLengthDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("145"), "Get GUID List Length", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("list", TypeDesc::List(TypeDesc::GUID()), PinDirection::Input,
                        PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("length", TypeDesc::Integer(), PinDirection::Output,
                        PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; node_data/node_id.ts; src/definitions/nodes.ts",
                    "server/get_list_length/guid/145; generic node 142"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeQueryEntityByGuidDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("75"), "Query Entity by GUID", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("guid", TypeDesc::GUID(), PinDirection::Input,
                        PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("entity", TypeDesc::Entity(), PinDirection::Output,
                        PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("src/definitions/nodes.ts; node_data/node_id.ts; resources/server_node_static_metadata.json",
                    "server/query_entity_by_guid/75"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeEntityLocationAndRotationDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("99"), "Get Entity Location and Rotation", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("target entity", TypeDesc::Entity(), PinDirection::Input,
                        PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("location", TypeDesc::Vector3(), PinDirection::Output,
                        PinCategory::Data, PinCardinality::Single, false),
                    NormalizedPinRecord("rotation", TypeDesc::Vector3(), PinDirection::Output,
                        PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("src/definitions/nodes.ts; node_data/node_id.ts; resources/server_node_static_metadata.json",
                    "server/get_entity_location_and_rotation/99; not applicable to Player or Stage entities"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeRandomIntegerDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("257"), "Get Random Integer", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("lower bound", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("upper bound", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("result", TypeDesc::Integer(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; src/definitions/nodes.ts", "server/get_random_integer/257"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakePresetPointsDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("271"), "Get Preset Points By Unit Tag", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("unit tag index", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("point index list", TypeDesc::List(TypeDesc::Integer()), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; src/definitions/nodes.ts", "server/get_preset_point_list_by_unit_tag/271"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakePresetPointTransformDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("270"), "Query Preset Point Transform", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("point index", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("position", TypeDesc::Vector3(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false),
                    NormalizedPinRecord("rotation", TypeDesc::Vector3(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false)
                }, std::nullopt,
                SourceProvenance("resources/server_node_static_metadata.json; src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; src/definitions/nodes.ts", "server/query_preset_point_position_rotation/270"));
        }

        [[nodiscard]] NormalizedNodeDescriptorRecord MakeCreatePrefabDescriptor()
        {
            return NormalizedNodeDescriptorRecord(
                ExternalNodeIdentity("252"), "Create Prefab", {NodeAvailability::Server},
                {
                    NormalizedPinRecord("execution input", TypeDesc::Flow(), PinDirection::Input, PinCategory::Execution),
                    NormalizedPinRecord("execution output", TypeDesc::Flow(), PinDirection::Output, PinCategory::Execution),
                    NormalizedPinRecord("prefab id", TypeDesc::PrefabId(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("position", TypeDesc::Vector3(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("rotation", TypeDesc::Vector3(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("owner entity", TypeDesc::Entity(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("overwrite level", TypeDesc::Boolean(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("level", TypeDesc::Integer(), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("unit tag indexes", TypeDesc::List(TypeDesc::Integer()), PinDirection::Input, PinCategory::Data, PinCardinality::Single, true),
                    NormalizedPinRecord("created entity", TypeDesc::Entity(), PinDirection::Output, PinCategory::Data, PinCardinality::Single, false)
                },
                SequenceControlSchema{PinIndex(0U), PinIndex(1U)},
                SourceProvenance("resources/server_node_static_metadata.json; src/definitions/nodes.ts; src/compiler/ir_to_gia_transform/index.ts", "server/create_prefab/252 (input pin 4 is a serialized null hole)"));
        }

        [[nodiscard]] GiaBackendPinMapping MapPin(
            std::uint32_t SemanticIndex,
            GiaPinKind Kind,
            std::int32_t BackendIndex,
            std::int32_t Type,
            std::optional<std::int32_t> ConcreteValueIndex = std::nullopt)
        {
            const GiaLiteralEncodingKind LiteralEncoding = Kind != GiaPinKind::InputParameter ? GiaLiteralEncodingKind::None :
                Type == 3 ? GiaLiteralEncodingKind::Integer :
                Type == 4 ? GiaLiteralEncodingKind::Boolean :
                Type == 6 ? GiaLiteralEncodingKind::String :
                Type == 14 ? GiaLiteralEncodingKind::Enum : GiaLiteralEncodingKind::None;
            return GiaBackendPinMapping(PinIndex(SemanticIndex), Kind, GiaPinIndex(BackendIndex), std::nullopt,
                GiaBackendTypeCode(Type), LiteralEncoding, GiaPinEmissionPolicy::Emit, true, false, ConcreteValueIndex);
        }

        [[nodiscard]] GiaBackendNodeMapping MapSimpleNode(
            std::int32_t ExternalId, std::int32_t GenericId, std::vector<GiaBackendPinMapping> Pins, std::string Evidence)
        {
            return GiaBackendNodeMapping(
                ExternalNodeIdentity(std::to_string(ExternalId)), GiaNodeGenericId(GenericId), GiaNodeConcreteId(ExternalId),
                std::move(Pins), SourceProvenance("resources/server_node_static_metadata.json; src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; src/compiler/ir_to_gia_transform/index.ts", std::move(Evidence)));
        }

        [[nodiscard]] GiaBackendNodeMapping MakeStartTimerMapping()
        {
            return MapSimpleNode(79, 79,
                {MapPin(0, GiaPinKind::InputFlow, 0, 1), MapPin(1, GiaPinKind::OutputFlow, 0, 1),
                 MapPin(2, GiaPinKind::InputParameter, 0, 1), MapPin(3, GiaPinKind::InputParameter, 1, 6),
                 MapPin(4, GiaPinKind::InputParameter, 2, 4), MapPin(5, GiaPinKind::InputParameter, 3, 10)},
                "server/start_timer/79; context_GUID is backend context, not a public startTimer argument");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeTimerEventMapping()
        {
            return MapSimpleNode(83, 83,
                {MapPin(0, GiaPinKind::OutputFlow, 0, 1), MapPin(1, GiaPinKind::OutputParameter, 0, 1),
                 MapPin(2, GiaPinKind::OutputParameter, 1, 2), MapPin(3, GiaPinKind::OutputParameter, 2, 6),
                 MapPin(4, GiaPinKind::OutputParameter, 3, 3), MapPin(5, GiaPinKind::OutputParameter, 4, 3),
                 MapPin(6, GiaPinKind::OutputParameter, 5, 2)}, "server/when_timer_is_triggered/83");
        }

        [[nodiscard]] GiaBackendNodeMapping MakePrefabListGetMapping()
        {
            return MapSimpleNode(559, 128,
                {MapPin(0, GiaPinKind::InputParameter, 0, 23, 8), MapPin(1, GiaPinKind::InputParameter, 1, 3),
                 MapPin(2, GiaPinKind::OutputParameter, 0, 21, 8)}, "server/get_corresponding_value_from_list/prefab/559; generic metadata node 128");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeGetPrefabListGraphVariableMapping()
        {
            return MapSimpleNode(541, 337,
                {MapPin(0, GiaPinKind::InputParameter, 0, 6), MapPin(1, GiaPinKind::OutputParameter, 0, 23, 17)},
                "Get_Node_Graph_Variable__List_Prefab/337/541; output VarType::PrefabList=23");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeGetIntListGraphVariableMapping()
        {
            return MapSimpleNode(344, 337,
                {MapPin(0, GiaPinKind::InputParameter, 0, 6), MapPin(1, GiaPinKind::OutputParameter, 0, 8)},
                "Get_Node_Graph_Variable__List_Int/337/344; output VarType::IntegerList=8");
        }

        [[nodiscard]] GiaBackendNodeMapping MakePrefabListLengthMapping()
        {
            return MapSimpleNode(563, 142,
                {MapPin(0, GiaPinKind::InputParameter, 0, 23), MapPin(1, GiaPinKind::OutputParameter, 0, 3)},
                "server/get_list_length/prefab/563; generic metadata node 142");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeGuidListGetMapping()
        {
            return MapSimpleNode(131, 128,
                {MapPin(0, GiaPinKind::InputParameter, 0, 7), MapPin(1, GiaPinKind::InputParameter, 1, 3),
                 MapPin(2, GiaPinKind::OutputParameter, 0, 2)},
                "server/get_corresponding_value_from_list/guid/131; generic metadata node 128");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeGuidListLengthMapping()
        {
            return MapSimpleNode(145, 142,
                {MapPin(0, GiaPinKind::InputParameter, 0, 7), MapPin(1, GiaPinKind::OutputParameter, 0, 3)},
                "server/get_list_length/guid/145; generic metadata node 142");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeQueryEntityByGuidMapping()
        {
            return MapSimpleNode(75, 75,
                {MapPin(0, GiaPinKind::InputParameter, 0, 2), MapPin(1, GiaPinKind::OutputParameter, 0, 1)},
                "server/query_entity_by_guid/75; nodes.ts queryEntityByGuid(guid): entity");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeEntityLocationAndRotationMapping()
        {
            return MapSimpleNode(99, 99,
                {MapPin(0, GiaPinKind::InputParameter, 0, 1), MapPin(1, GiaPinKind::OutputParameter, 0, 12),
                 MapPin(2, GiaPinKind::OutputParameter, 1, 12)},
                "server/get_entity_location_and_rotation/99; nodes.ts returns location and rotate Vec3 pins");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeRandomIntegerMapping()
        {
            return MapSimpleNode(257, 257,
                {MapPin(0, GiaPinKind::InputParameter, 0, 3), MapPin(1, GiaPinKind::InputParameter, 1, 3),
                 MapPin(2, GiaPinKind::OutputParameter, 0, 3)}, "server/get_random_integer/257");
        }

        [[nodiscard]] GiaBackendNodeMapping MakePresetPointsMapping()
        {
            return MapSimpleNode(271, 271,
                {MapPin(0, GiaPinKind::InputParameter, 0, 3), MapPin(1, GiaPinKind::OutputParameter, 0, 8)},
                "server/get_preset_point_list_by_unit_tag/271");
        }

        [[nodiscard]] GiaBackendNodeMapping MakePresetPointTransformMapping()
        {
            return MapSimpleNode(270, 270,
                {MapPin(0, GiaPinKind::InputParameter, 0, 3), MapPin(1, GiaPinKind::OutputParameter, 0, 12),
                 MapPin(2, GiaPinKind::OutputParameter, 1, 12)}, "server/query_preset_point_position_rotation/270");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeCreatePrefabMapping()
        {
            return MapSimpleNode(252, 252,
                {MapPin(0, GiaPinKind::InputFlow, 0, 1), MapPin(1, GiaPinKind::OutputFlow, 0, 1),
                 MapPin(2, GiaPinKind::InputParameter, 0, 21, 8), MapPin(3, GiaPinKind::InputParameter, 1, 12),
                 MapPin(4, GiaPinKind::InputParameter, 2, 12), MapPin(5, GiaPinKind::InputParameter, 3, 1),
                 MapPin(6, GiaPinKind::InputParameter, 5, 4), MapPin(7, GiaPinKind::InputParameter, 6, 3),
                 MapPin(8, GiaPinKind::InputParameter, 7, 8), MapPin(9, GiaPinKind::OutputParameter, 0, 1)},
                "server/create_prefab/252; backend input 4 is a null FollowTarget hole");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeEntityCreatedMapping()
        {
            const SourceProvenance Provenance(
                "resources/server_node_static_metadata.json; "
                "src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; "
                "src/compiler/ir_to_gia_transform/index.ts",
                "entity/when_entity_is_created/71 (generic/concrete identity and pin endpoints)");
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("71"),
                GiaNodeGenericId(71),
                GiaNodeConcreteId(71),
                {
                    GiaBackendPinMapping(
                        PinIndex(0U), GiaPinKind::OutputFlow, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(1), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(
                        PinIndex(1U), GiaPinKind::OutputParameter, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(1), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(
                        PinIndex(2U), GiaPinKind::OutputParameter, GiaPinIndex(1), std::nullopt,
                        GiaBackendTypeCode(2), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true)
                },
                Provenance);
        }

        [[nodiscard]] GiaBackendNodeMapping MakeMonitorSignalMapping()
        {
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("300001"),
                GiaNodeGenericId(1610612738),
                GiaNodeConcreteId(1610612738),
                {MapPin(0, GiaPinKind::OutputFlow, 0, 1), MapPin(1, GiaPinKind::OutputParameter, 0, 1),
                 MapPin(2, GiaPinKind::OutputParameter, 1, 2), MapPin(3, GiaPinKind::OutputParameter, 2, 1),
                 MapPin(4, GiaPinKind::InputParameter, 0, 6)},
                SourceProvenance(
                    "Sandbox Monitor Signal composite; src/compiler/ir_to_gia_transform/index.ts",
                    "system graph 1610612738; signal literal uses ClientExecNode and composite accessories"));
        }

        [[nodiscard]] GiaBackendNodeMapping MakePrintStringMapping()
        {
            const SourceProvenance Provenance(
                "resources/server_node_static_metadata.json; "
                "src/thirdparty/Genshin-Impact-Miliastra-Wonderland-Code-Node-Editor-Pack/node_data/node_id.ts; "
                "src/compiler/ir_to_gia_transform/index.ts",
                "server/print_string/1 (generic/concrete identity and pin endpoints)");
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("1"),
                GiaNodeGenericId(1),
                GiaNodeConcreteId(1),
                {
                    GiaBackendPinMapping(
                        PinIndex(0U), GiaPinKind::InputFlow, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(1), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true, true),
                    GiaBackendPinMapping(
                        PinIndex(1U), GiaPinKind::OutputFlow, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(1), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(
                        PinIndex(2U), GiaPinKind::InputParameter, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(6), GiaLiteralEncodingKind::String, GiaPinEmissionPolicy::Emit, true)
                },
                Provenance);
        }

        [[nodiscard]] GiaBackendNodeMapping MakeDoubleBranchMapping()
        {
            return MapSimpleNode(2, 2,
                {
                    MapPin(0, GiaPinKind::InputFlow, 0, 1),
                    MapPin(1, GiaPinKind::InputParameter, 0, 4),
                    MapPin(2, GiaPinKind::OutputFlow, 0, 1),
                    MapPin(3, GiaPinKind::OutputFlow, 1, 1)
                },
                "Double_Branch/2; true and false source indices are 0 and 1");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeFiniteLoopMapping()
        {
            return MapSimpleNode(5, 5,
                {
                    MapPin(0, GiaPinKind::InputFlow, 0, 1),
                    GiaBackendPinMapping(PinIndex(1U), GiaPinKind::InputFlow, GiaPinIndex(1), std::nullopt,
                        GiaBackendTypeCode(1), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true, true),
                    MapPin(2, GiaPinKind::OutputFlow, 0, 1),
                    MapPin(3, GiaPinKind::OutputFlow, 1, 1),
                    MapPin(4, GiaPinKind::InputParameter, 0, 3),
                    MapPin(5, GiaPinKind::InputParameter, 1, 3),
                    MapPin(6, GiaPinKind::OutputParameter, 0, 3),
                    GiaBackendPinMapping(PinIndex(7U), GiaPinKind::InputFlow, GiaPinIndex(2), std::nullopt,
                        GiaBackendTypeCode(1), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Omit, false)
                },
                "Finite_Loop/5; start and end bounds are inclusive; repeat is implicit when body flow ends");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeBreakLoopMapping()
        {
            return MapSimpleNode(6, 6,
                {
                    MapPin(0, GiaPinKind::InputFlow, 0, 1),
                    MapPin(1, GiaPinKind::OutputFlow, 0, 1)
                },
                "Break_Loop/6; output flow targets the owning Finite Loop break input 1");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeSetIntGraphVariableMapping()
        {
            const SourceProvenance Provenance("resources/server_node_static_metadata.json; node_data/node_id.ts", "Set_Node_Graph_Variable__Int/323");
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("323"), GiaNodeGenericId(323), GiaNodeConcreteId(323),
                {
                    GiaBackendPinMapping(PinIndex(0U), GiaPinKind::InputFlow, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(1), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(PinIndex(1U), GiaPinKind::OutputFlow, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(1), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(PinIndex(2U), GiaPinKind::InputParameter, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(6), GiaLiteralEncodingKind::String, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(PinIndex(3U), GiaPinKind::InputParameter, GiaPinIndex(1), std::nullopt,
                        GiaBackendTypeCode(3), GiaLiteralEncodingKind::Integer, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(PinIndex(4U), GiaPinKind::InputParameter, GiaPinIndex(2), std::nullopt,
                        GiaBackendTypeCode(4), GiaLiteralEncodingKind::Boolean, GiaPinEmissionPolicy::Emit, true)
                },
                Provenance);
        }

        [[nodiscard]] GiaBackendNodeMapping MakeGetIntGraphVariableMapping()
        {
            const SourceProvenance Provenance("resources/server_node_static_metadata.json; node_data/node_id.ts", "Get_Node_Graph_Variable__Int/337/339");
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("339"), GiaNodeGenericId(337), GiaNodeConcreteId(339),
                {
                    GiaBackendPinMapping(PinIndex(0U), GiaPinKind::InputParameter, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(6), GiaLiteralEncodingKind::String, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(PinIndex(1U), GiaPinKind::OutputParameter, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(3), GiaLiteralEncodingKind::Integer, GiaPinEmissionPolicy::Emit, true)
                },
                Provenance);
        }

        [[nodiscard]] GiaBackendNodeMapping MakeGetFloatListGraphVariableMapping()
        {
            const SourceProvenance Provenance(
                "resources/server_node_static_metadata.json; node_data/node_id.ts",
                "Get_Node_Graph_Variable__List_Float/337/346");
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("346"), GiaNodeGenericId(337), GiaNodeConcreteId(346),
                {
                    GiaBackendPinMapping(PinIndex(0U), GiaPinKind::InputParameter, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(6), GiaLiteralEncodingKind::String, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(PinIndex(1U), GiaPinKind::OutputParameter, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(10), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true)
                },
                Provenance);
        }

        [[nodiscard]] GiaBackendNodeMapping MakeGetGuidListGraphVariableMapping()
        {
            const SourceProvenance Provenance(
                "resources/server_node_static_metadata.json; node_data/node_id.ts",
                "Get_Node_Graph_Variable__List_GUID/337/343");
            return GiaBackendNodeMapping(
                ExternalNodeIdentity("343"), GiaNodeGenericId(337), GiaNodeConcreteId(343),
                {
                    GiaBackendPinMapping(PinIndex(0U), GiaPinKind::InputParameter, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(6), GiaLiteralEncodingKind::String, GiaPinEmissionPolicy::Emit, true),
                    GiaBackendPinMapping(PinIndex(1U), GiaPinKind::OutputParameter, GiaPinIndex(0), std::nullopt,
                        GiaBackendTypeCode(7), GiaLiteralEncodingKind::None, GiaPinEmissionPolicy::Emit, true)
                },
                Provenance);
        }

        [[nodiscard]] GiaBackendNodeMapping MakeIntegerAdditionMapping()
        {
            return MapSimpleNode(200, 200,
                {MapPin(0, GiaPinKind::InputParameter, 0, 3, 0), MapPin(1, GiaPinKind::InputParameter, 1, 3, 0),
                 MapPin(2, GiaPinKind::OutputParameter, 0, 3, 0)},
                "Addition__Int/200; Sandbox-authored TestGraph.gia pins 0, 1 and 2");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeIntegerGreaterThanMapping()
        {
            return MapSimpleNode(232, 232,
                {
                    MapPin(0, GiaPinKind::InputParameter, 0, 3, 0),
                    MapPin(1, GiaPinKind::InputParameter, 1, 3, 0),
                    MapPin(2, GiaPinKind::OutputParameter, 0, 4)
                },
                "Greater_Than__Int/232");
        }

        [[nodiscard]] GiaBackendNodeMapping MakeIntegerSubtractionMapping()
        {
            return MapSimpleNode(202, 202,
                {MapPin(0, GiaPinKind::InputParameter, 0, 3, 0), MapPin(1, GiaPinKind::InputParameter, 1, 3, 0),
                 MapPin(2, GiaPinKind::OutputParameter, 0, 3, 0)},
                "Subtraction__Int/202; two integer inputs and one integer output");
        }

    }

    std::expected<GiaExportContext, DiagnosticCollection> GiaServerEntityBeyondPackage::CreateContext(
        GiaGraphIdentifier GraphIdentifier,
        std::string GraphName,
        GiaUniqueIdentifier UniqueIdentifier,
        GiaGraphIdentifier LevelIdentifier,
        std::uint64_t TimestampSeconds,
        std::string AssetFileName)
    {
        auto Catalogue = DescriptorCatalogueBuilder::Build(
            "genshin-ts.server-nodegraph",
            std::string(SourceRevision),
            CurrentDescriptorCatalogueSemanticSchemaVersion,
            {
                MakeEntityCreatedDescriptor(), MakeMonitorSignalDescriptor(), MakePrintStringDescriptor(), MakeDoubleBranchDescriptor(),
                MakeFiniteLoopDescriptor(), MakeBreakLoopDescriptor(), MakeIntegerAdditionDescriptor(),
                MakeIntegerGreaterThanDescriptor(), MakeIntegerSubtractionDescriptor(), MakeStartTimerDescriptor(),
                MakeTimerEventDescriptor(), MakePrefabListGetDescriptor(), MakeGetPrefabListGraphVariableDescriptor(),
                MakeGetIntListGraphVariableDescriptor(),
                MakePrefabListLengthDescriptor(),
                MakeGuidListGetDescriptor(), MakeGuidListLengthDescriptor(), MakeQueryEntityByGuidDescriptor(),
                MakeEntityLocationAndRotationDescriptor(),
                MakeRandomIntegerDescriptor(), MakePresetPointsDescriptor(), MakePresetPointTransformDescriptor(),
                MakeCreatePrefabDescriptor(), MakeSetIntGraphVariableDescriptor(), MakeGetIntGraphVariableDescriptor(),
                MakeGetFloatListGraphVariableDescriptor(), MakeGetGuidListGraphVariableDescriptor()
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
                MakeEntityCreatedMapping(), MakeMonitorSignalMapping(), MakePrintStringMapping(), MakeDoubleBranchMapping(),
                MakeFiniteLoopMapping(), MakeBreakLoopMapping(), MakeIntegerAdditionMapping(),
                MakeIntegerGreaterThanMapping(), MakeIntegerSubtractionMapping(), MakeStartTimerMapping(), MakeTimerEventMapping(),
                MakePrefabListGetMapping(), MakeGetPrefabListGraphVariableMapping(), MakeGetIntListGraphVariableMapping(),
                MakePrefabListLengthMapping(), MakeRandomIntegerMapping(),
                MakeGuidListGetMapping(), MakeGuidListLengthMapping(), MakeQueryEntityByGuidMapping(),
                MakeEntityLocationAndRotationMapping(),
                MakePresetPointsMapping(), MakePresetPointTransformMapping(), MakeCreatePrefabMapping(),
                MakeSetIntGraphVariableMapping(), MakeGetIntGraphVariableMapping(),
                MakeGetFloatListGraphVariableMapping(), MakeGetGuidListGraphVariableMapping()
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
