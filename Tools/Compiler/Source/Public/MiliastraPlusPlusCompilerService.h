#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <MiliastraPlusPlusGiaExporter.h>
#include <MiliastraPlusPlusGraphIR.h>

namespace MiliastraPlusPlus::SourceCompilation
{
    enum class BooleanValueKind : std::uint32_t
    {
        Literal = 1U,
        CursorActive = 2U,
        NotCursorActive = 3U
    };

    struct SourceLocation final
    {
        std::string FileName;
        std::uint32_t Line = 0U;
        std::uint32_t Column = 0U;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return !FileName.empty() && Line > 0U && Column > 0U;
        }
    };

    struct BooleanValue final
    {
        BooleanValueKind Kind = BooleanValueKind::Literal;
        bool Literal = false;
        SourceLocation Location;
    };

    struct ClientFilterRequest final
    {
        GiaGraphIdentifier GraphIdentifier;
        GiaGraphIdentifier LevelIdentifier;
        std::string GraphName;
        GiaUniqueIdentifier UniqueIdentifier;
        std::uint64_t TimestampSeconds = 0U;
        std::string AssetFileName;
        BooleanValue ReturnValue;
    };

    struct ClientFilterCompilation final
    {
        GraphIR Graph;
        GiaEncodedGia Gia;
    };

    struct ServerPrintAction final
    {
        std::string Message;
        SourceLocation Location;
    };

    struct ServerIntegerIncrement final
    {
        std::string Name;
        std::int32_t InitialValue = 0;
        std::int32_t Amount = 1;
        SourceLocation Location;
    };

    struct ServerIntegerGreaterBranchBegin final
    {
        std::string Name;
        std::int32_t InitialValue = 0;
        std::int32_t Threshold = 0;
        std::optional<std::int32_t> LocalIdentifier;
        SourceLocation Location;
    };

    struct ServerBranchElse final
    {
        SourceLocation Location;
    };

    struct ServerBranchReturn final
    {
        SourceLocation Location;
    };

    struct ServerHandlerReturn final
    {
        SourceLocation Location;
    };

    struct ServerBranchEnd final
    {
        std::uint32_t LiveArmMask = 3U;
        SourceLocation Location;
    };

    struct ServerLocalIntegerDeclaration final
    {
        std::int32_t Identifier = 0;
        std::int32_t InitialValue = 0;
        std::string Name;
        std::string PersistentName;
        SourceLocation Location;
    };

    struct ServerLocalIntegerAlias final
    {
        std::int32_t DestinationIdentifier = 0;
        std::int32_t SourceIdentifier = 0;
        SourceLocation Location;
    };

    struct ServerLocalIntegerAddition final
    {
        std::int32_t Identifier = 0;
        std::int32_t Amount = 0;
        SourceLocation Location;
    };

    struct ServerPersistentIntegerWrite final
    {
        std::string Name;
        std::int32_t ValueIdentifier = 0;
        SourceLocation Location;
    };

    struct ServerCountedLoopBegin final
    {
        std::int32_t Start = 0;
        std::int32_t End = -1;
        std::optional<std::int32_t> LocalIdentifier;
        SourceLocation Location;
    };

    enum class ServerCountedLoopTransferKind : std::uint32_t
    {
        None = 0U,
        Break = 1U,
        Continue = 2U
    };

    struct ServerCountedLoopEnd final
    {
        ServerCountedLoopTransferKind Transfer = ServerCountedLoopTransferKind::None;
        SourceLocation Location;
    };

    struct ServerStartRepeatingTimer final
    {
        std::string TimerName;
        SourceLocation Location;
    };

    struct ServerSpawnRandomPrefabFromLists final
    {
        std::string PrefabListName;
        std::string SpawnPointGuidListName;
        SourceLocation Location;
    };

    using ServerEntityOperation = std::variant<
        ServerPrintAction,
        ServerIntegerIncrement,
        ServerIntegerGreaterBranchBegin,
        ServerBranchElse,
        ServerBranchReturn,
        ServerHandlerReturn,
        ServerBranchEnd,
        ServerLocalIntegerDeclaration,
        ServerLocalIntegerAlias,
        ServerLocalIntegerAddition,
        ServerPersistentIntegerWrite,
        ServerCountedLoopBegin,
        ServerCountedLoopEnd,
        ServerStartRepeatingTimer,
        ServerSpawnRandomPrefabFromLists>;

    struct ServerEntityEventRequest final
    {
        GiaGraphIdentifier GraphIdentifier;
        GiaGraphIdentifier LevelIdentifier;
        std::string GraphName;
        GiaUniqueIdentifier UniqueIdentifier;
        std::uint64_t TimestampSeconds = 0U;
        std::string AssetFileName;
        std::string EventName = "EntityCreated";
        std::string SignalName;
        std::vector<ServerEntityOperation> Operations;
    };

    struct ServerEntityEventCompilation final
    {
        GraphIR Graph;
        GiaEncodedGia Gia;
    };

    class CompilerService final
    {
    public:
        [[nodiscard]] static std::expected<ClientFilterCompilation, DiagnosticCollection> CompileClientFilter(
            ClientFilterRequest Request);

        [[nodiscard]] static std::expected<ServerEntityEventCompilation, DiagnosticCollection> CompileServerEntityEvent(
            ServerEntityEventRequest Request);
    };
}
