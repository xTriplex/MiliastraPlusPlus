#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "MiliastraPlusPlusCompilerFrontend.h"
#include "MiliastraPlusPlusCompilerService.h"

#include <Windows.h>

#include <MiliastraPlusPlusGiaArtifactWriter.h>
#include <MiliastraPlusPlusGraphIRJson.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace
{
    using namespace MiliastraPlusPlus;

    constexpr int UsageFailure = 2;
    constexpr int SourceFailure = 3;
    constexpr int ArtifactFailure = 4;
    constexpr std::size_t MaximumSourceBytes = 16U * 1024U * 1024U;

    struct CommandLine final
    {
        std::filesystem::path SourcePath;
        std::filesystem::path OutputPath;
        std::string EntryName;
        std::string EventName;
        std::string SignalName;
        std::string GraphName;
        std::string AssetFileName;
        std::uint32_t TargetProfile = MILIASTRA_COMPILER_FRONTEND_TARGET_CLIENT_BOOL_FILTER;
        std::int64_t GraphIdentifier = 0;
        std::int64_t LevelIdentifier = 0;
        std::int64_t UniqueIdentifier = 0;
        std::uint64_t TimestampSeconds = 0U;
        bool CheckOnly = false;
        bool EmitGraphJson = false;
        bool ReplaceExisting = false;
        bool CreateParent = false;
    };

    struct FrontendCallbackState final
    {
        std::string MainSourceName;
        std::vector<std::filesystem::path> ConsumedInputPaths;
        std::optional<SourceCompilation::BooleanValue> LoweringValue;
        std::vector<SourceCompilation::ServerEntityOperation> ServerOperations;
    };

    [[nodiscard]] bool PathsMatch(const std::filesystem::path& Left, const std::filesystem::path& Right);

    [[nodiscard]] std::string WideToUtf8(std::wstring_view Value)
    {
        if (Value.empty())
        {
            return {};
        }

        const int RequiredBytes = WideCharToMultiByte(
            CP_UTF8,
            WC_ERR_INVALID_CHARS,
            Value.data(),
            static_cast<int>(Value.size()),
            nullptr,
            0,
            nullptr,
            nullptr);
        if (RequiredBytes <= 0)
        {
            return {};
        }

        std::string Result(static_cast<std::size_t>(RequiredBytes), '\0');
        const int WrittenBytes = WideCharToMultiByte(
            CP_UTF8,
            WC_ERR_INVALID_CHARS,
            Value.data(),
            static_cast<int>(Value.size()),
            Result.data(),
            RequiredBytes,
            nullptr,
            nullptr);
        if (WrittenBytes != RequiredBytes)
        {
            return {};
        }
        return Result;
    }

    [[nodiscard]] std::string PathToUtf8(const std::filesystem::path& Path)
    {
        const std::u8string Utf8Path = Path.u8string();
        return std::string(reinterpret_cast<const char*>(Utf8Path.data()), Utf8Path.size());
    }

    [[nodiscard]] bool ParsePositiveInteger(std::wstring_view Text, std::int64_t& Value)
    {
        if (Text.empty())
        {
            return false;
        }

        std::string Ascii;
        Ascii.reserve(Text.size());
        for (wchar_t Character : Text)
        {
            if (Character < L'0' || Character > L'9')
            {
                return false;
            }
            Ascii.push_back(static_cast<char>(Character));
        }

        const auto [End, Error] = std::from_chars(Ascii.data(), Ascii.data() + Ascii.size(), Value);
        return Error == std::errc{} && End == Ascii.data() + Ascii.size() && Value > 0;
    }

    [[nodiscard]] bool ParseCommandLine(int ArgumentCount, wchar_t** Arguments, CommandLine& Parsed)
    {
        if (ArgumentCount < 3)
        {
            return false;
        }

        const std::wstring_view Command(Arguments[1]);
        if (Command == L"check")
        {
            Parsed.CheckOnly = true;
        }
        else if (Command != L"compile")
        {
            return false;
        }

        Parsed.SourcePath = Arguments[2];
        if (Parsed.SourcePath.empty())
        {
            return false;
        }

        std::map<std::wstring, std::wstring> Values;
        for (int Index = 3; Index < ArgumentCount;)
        {
            const std::wstring_view Option(Arguments[Index]);
            if (Option == L"--replace" || Option == L"--create-parent")
            {
                if (!Values.emplace(std::wstring(Option), std::wstring()).second)
                {
                    return false;
                }
                Index += 1;
                continue;
            }

            if (!Option.starts_with(L"--") || Index + 1 >= ArgumentCount)
            {
                return false;
            }

            const std::wstring Key(Option);
            if (Key != L"--entry" && Key != L"--event" && Key != L"--signal-name" && Key != L"--target" && Key != L"--mode" &&
                Key != L"--graph-name" && Key != L"--graph-id" && Key != L"--unique-id" &&
                Key != L"--level-id" && Key != L"--timestamp" && Key != L"--file-name" &&
                Key != L"--output" && Key != L"--emit")
            {
                return false;
            }
            if (!Values.emplace(Key, Arguments[Index + 1]).second)
            {
                return false;
            }
            Index += 2;
        }

        const std::size_t RequiredValues = Parsed.CheckOnly ? 6U : 7U;
        const bool HasReplace = Values.contains(L"--replace");
        const bool HasCreateParent = Values.contains(L"--create-parent");
        const bool HasEmit = Values.contains(L"--emit");
        const bool HasSignalName = Values.contains(L"--signal-name");
        const bool HasLevelIdentifier = Values.contains(L"--level-id");
        const bool HasTimestamp = Values.contains(L"--timestamp");
        const bool HasAssetFileName = Values.contains(L"--file-name");
        const std::size_t ExpectedValueCount = RequiredValues + static_cast<std::size_t>(HasSignalName) +
            static_cast<std::size_t>(HasLevelIdentifier) + static_cast<std::size_t>(HasTimestamp) + static_cast<std::size_t>(HasAssetFileName) +
            (Parsed.CheckOnly ? 0U : static_cast<std::size_t>(HasReplace) +
                static_cast<std::size_t>(HasCreateParent) + static_cast<std::size_t>(HasEmit));
        const bool ServerTarget = Values.contains(L"--target") && Values.at(L"--target") == L"server-entity";
        const bool HasEntry = Values.contains(L"--entry");
        const bool HasEvent = Values.contains(L"--event");
        if (Values.size() != ExpectedValueCount || !Values.contains(L"--target") ||
            !Values.contains(L"--mode") || !Values.contains(L"--graph-name") || !Values.contains(L"--graph-id") ||
            !Values.contains(L"--unique-id") || (!Parsed.CheckOnly && !Values.contains(L"--output")) ||
            (!ServerTarget && Values.at(L"--target") != L"client-bool-filter") || Values.at(L"--mode") != L"beyond" ||
            (ServerTarget ? (!HasEvent || HasEntry) : (!HasEntry || HasEvent)) ||
            (!ServerTarget && HasSignalName) ||
            (HasEmit && (Parsed.CheckOnly || Values.at(L"--emit") != L"graph-json")) ||
            (Parsed.CheckOnly && (Values.contains(L"--output") || HasReplace || HasCreateParent)))
        {
            return false;
        }

        if (ServerTarget)
        {
            const std::wstring& EventBinding = Values[L"--event"];
            const std::size_t Separator = EventBinding.find(L'=');
            if (Separator == std::wstring::npos || Separator == 0U || Separator + 1U >= EventBinding.size() ||
                EventBinding.find(L'=', Separator + 1U) != std::wstring::npos)
            {
                return false;
            }
            Parsed.EventName = WideToUtf8(std::wstring_view(EventBinding).substr(0U, Separator));
            Parsed.EntryName = WideToUtf8(std::wstring_view(EventBinding).substr(Separator + 1U));
            if ((Parsed.EventName == "MonitorSignal") != HasSignalName ||
                (HasSignalName && Values.at(L"--signal-name").empty()))
            {
                return false;
            }
            if (HasSignalName)
            {
                Parsed.SignalName = WideToUtf8(Values.at(L"--signal-name"));
            }
            Parsed.TargetProfile = MILIASTRA_COMPILER_FRONTEND_TARGET_SERVER_ENTITY;
        }
        else
        {
            Parsed.EntryName = WideToUtf8(Values[L"--entry"]);
        }
        Parsed.GraphName = WideToUtf8(Values[L"--graph-name"]);
        if (!ParsePositiveInteger(Values[L"--graph-id"], Parsed.GraphIdentifier) ||
            !ParsePositiveInteger(Values[L"--unique-id"], Parsed.UniqueIdentifier))
        {
            return false;
        }
        Parsed.LevelIdentifier = Parsed.GraphIdentifier;
        if (HasLevelIdentifier && !ParsePositiveInteger(Values[L"--level-id"], Parsed.LevelIdentifier))
        {
            return false;
        }
        if (HasTimestamp)
        {
            const std::wstring& TimestampText = Values[L"--timestamp"];
            std::string TimestampAscii;
            TimestampAscii.reserve(TimestampText.size());
            for (wchar_t Character : TimestampText)
            {
                if (Character < L'0' || Character > L'9')
                {
                    return false;
                }
                TimestampAscii.push_back(static_cast<char>(Character));
            }
            const auto [End, Error] = std::from_chars(
                TimestampAscii.data(), TimestampAscii.data() + TimestampAscii.size(), Parsed.TimestampSeconds);
            if (TimestampAscii.empty() || Error != std::errc{} || End != TimestampAscii.data() + TimestampAscii.size())
            {
                return false;
            }
        }
        else
        {
            Parsed.TimestampSeconds = static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
        }
        if (HasAssetFileName)
        {
            Parsed.AssetFileName = WideToUtf8(Values[L"--file-name"]);
            if (Parsed.AssetFileName.empty())
            {
                return false;
            }
        }
        if (!Parsed.CheckOnly)
        {
            Parsed.OutputPath = Values[L"--output"];
        }
        Parsed.ReplaceExisting = Values.contains(L"--replace");
        Parsed.CreateParent = Values.contains(L"--create-parent");
        Parsed.EmitGraphJson = HasEmit;
        return !Parsed.EntryName.empty() && (!ServerTarget || !Parsed.EventName.empty()) && !Parsed.GraphName.empty() &&
            Parsed.LevelIdentifier > 0 &&
            (Parsed.CheckOnly || !Parsed.OutputPath.empty());
    }

    void PrintHelp()
    {
        std::cout <<
            "mppc check <source.cpp> --entry <qualified-name> --target client-bool-filter --mode beyond "
            "--graph-name <name> --graph-id <positive-id> --unique-id <positive-id> [--level-id <positive-id>] "
            "[--timestamp <seconds>] [--file-name <name.gia>]\n"
            "mppc check <source.cpp> --event EntityCreated=<qualified-handler> --target server-entity --mode beyond "
            "--graph-name <name> --graph-id <positive-id> --unique-id <positive-id> [--level-id <positive-id>] "
            "[--timestamp <seconds>] [--file-name <name.gia>]\n"
            "mppc check <source.cpp> --event MonitorSignal=<qualified-handler> --signal-name <registered-name> "
            "--target server-entity --mode beyond --graph-name <name> --graph-id <positive-id> --unique-id <positive-id> "
            "[--level-id <positive-id>] [--timestamp <seconds>] [--file-name <name.gia>]\n"
            "mppc check <source.cpp> --event TimerTriggered=<qualified-handler> --target server-entity --mode beyond "
            "--graph-name <name> --graph-id <positive-id> --unique-id <positive-id> [--level-id <positive-id>] [--timestamp <seconds>]\n"
            "mppc compile <source.cpp> --entry <qualified-name> --target client-bool-filter --mode beyond "
            "--graph-name <name> --graph-id <positive-id> --unique-id <positive-id> [--level-id <positive-id>] "
            "[--timestamp <seconds>] [--file-name <name.gia>] --output <file> "
            "[--emit graph-json] [--replace] [--create-parent]\n"
            "mppc compile <source.cpp> --event EntityCreated=<qualified-handler> --target server-entity --mode beyond "
            "--graph-name <name> --graph-id <positive-id> --unique-id <positive-id> [--level-id <positive-id>] "
            "[--timestamp <seconds>] [--file-name <name.gia>] --output <file> "
            "[--emit graph-json] [--replace] [--create-parent]\n"
            "mppc compile <source.cpp> --event MonitorSignal=<qualified-handler> --signal-name <registered-name> "
            "--target server-entity --mode beyond --graph-name <name> --graph-id <positive-id> "
            "--unique-id <positive-id> [--level-id <positive-id>] [--timestamp <seconds>] [--file-name <name.gia>] "
            "--output <file> "
            "[--emit graph-json] [--replace] [--create-parent]\n"
            "mppc compile <source.cpp> --event TimerTriggered=<qualified-handler> --target server-entity --mode beyond "
            "--graph-name <name> --graph-id <positive-id> --unique-id <positive-id> [--level-id <positive-id>] "
            "[--timestamp <seconds>] [--file-name <name.gia>] --output <file> "
            "[--emit graph-json] [--replace] [--create-parent]\n"
            "Compile emits GIA by default; --emit graph-json writes canonical GraphIR v3 JSON instead.\n"
            "Client accepts bool filter functions. Server handlers are void() functions and support PrintString, "
            "persistent integer reads, writes, and increments (increment amount defaults to 1), local integer values, "
            "if/else branches, valueless returns, counted loops, repeating timers, and the wave prefab/spawn-point helper.\n"
            "Event payload pins remain available in the graph and are not exposed to handler parameters yet. "
            "MonitorSignal requires --signal-name. See the compiler guide for supported forms and limits.\n"
            "Exit codes: 0 success, 2 usage, 3 source or profile validation, 4 filesystem or artifact failure.\n";
    }

        void PrintFrontendDiagnostic(void* UserData, const MiliastraCompilerFrontendDiagnosticV7* Diagnostic)
    {
        if (Diagnostic == nullptr)
        {
            return;
        }

        const auto* CallbackState = static_cast<const FrontendCallbackState*>(UserData);
        std::string_view FileName;
        if (Diagnostic->FileNameUtf8 != nullptr && Diagnostic->FileNameLength > 0U)
        {
            FileName = std::string_view(Diagnostic->FileNameUtf8, Diagnostic->FileNameLength);
            if (FileName.size() >= 2U && FileName.front() == '<' && FileName.back() == '>')
            {
                FileName = {};
            }
        }
        if (FileName.empty() && CallbackState != nullptr)
        {
            FileName = CallbackState->MainSourceName;
        }

        if (!FileName.empty())
        {
            std::cerr.write(FileName.data(), static_cast<std::streamsize>(FileName.size()));
            if (Diagnostic->Line != 0U)
            {
                std::cerr << ':' << Diagnostic->Line;
                if (Diagnostic->Column != 0U)
                {
                    std::cerr << ':' << Diagnostic->Column;
                }
            }
            std::cerr << ": ";
        }

        if (Diagnostic->Severity == MILIASTRA_COMPILER_FRONTEND_SEVERITY_WARNING)
        {
            std::cerr << "warning: ";
        }
        else if (Diagnostic->Severity == MILIASTRA_COMPILER_FRONTEND_SEVERITY_ERROR)
        {
            std::cerr << "error: ";
        }
        else
        {
            std::cerr << "note: ";
        }

        if (Diagnostic->MessageUtf8 != nullptr)
        {
            std::cerr.write(Diagnostic->MessageUtf8, static_cast<std::streamsize>(Diagnostic->MessageLength));
        }
        std::cerr << '\n';
    }

    void RecordFrontendInputFile(void* UserData, const char* FileNameUtf8, std::size_t FileNameLength)
    {
        auto* CallbackState = static_cast<FrontendCallbackState*>(UserData);
        if (CallbackState == nullptr || FileNameUtf8 == nullptr || FileNameLength == 0U)
        {
            return;
        }

        std::error_code Error;
        const std::filesystem::path InputPath = std::filesystem::absolute(
            std::filesystem::u8path(FileNameUtf8, FileNameUtf8 + FileNameLength), Error);
        if (Error)
        {
            return;
        }
        const std::filesystem::path NormalizedInput = InputPath.lexically_normal();
        if (std::none_of(CallbackState->ConsumedInputPaths.begin(), CallbackState->ConsumedInputPaths.end(),
                [&NormalizedInput](const std::filesystem::path& Existing)
                {
                    return PathsMatch(Existing, NormalizedInput);
                }))
        {
            CallbackState->ConsumedInputPaths.push_back(NormalizedInput);
        }
    }

    void CaptureFrontendLoweringValue(
        void* UserData,
        const MiliastraCompilerFrontendLoweringOperationV7* Value)
    {
        auto* CallbackState = static_cast<FrontendCallbackState*>(UserData);
        if (CallbackState == nullptr || Value == nullptr ||
            Value->StructSize < sizeof(MiliastraCompilerFrontendLoweringOperationV7))
        {
            return;
        }

        SourceCompilation::SourceLocation Location;
        if (Value->FileNameUtf8 != nullptr && Value->FileNameLength > 0U)
        {
            Location.FileName.assign(Value->FileNameUtf8, Value->FileNameLength);
            if (Location.FileName.size() >= 2U && Location.FileName.front() == '<' && Location.FileName.back() == '>')
            {
                Location.FileName.clear();
            }
        }
        Location.Line = Value->Line;
        Location.Column = Value->Column;
        if (Location.FileName.empty())
        {
            Location.FileName = CallbackState->MainSourceName;
        }

        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_PRINT_STRING)
        {
            if (Value->TextUtf8 == nullptr && Value->TextLength != 0U)
            {
                return;
            }
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerPrintAction{
                .Message = Value->TextLength == 0U ? std::string() : std::string(Value->TextUtf8, Value->TextLength),
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_INCREMENT_PERSISTENT_INTEGER)
        {
            if (Value->TextUtf8 == nullptr || Value->TextLength == 0U)
            {
                return;
            }
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerIntegerIncrement{
                .Name = std::string(Value->TextUtf8, Value->TextLength),
                .InitialValue = Value->IntegerValue,
                .Amount = Value->IncrementAmount,
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_BEGIN_INTEGER_GREATER_BRANCH)
        {
            if (Value->TextUtf8 == nullptr || Value->TextLength == 0U)
            {
                return;
            }
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerIntegerGreaterBranchBegin{
                .Name = std::string(Value->TextUtf8, Value->TextLength),
                .InitialValue = Value->IntegerValue,
                .Threshold = Value->IncrementAmount,
                .LocalIdentifier = Value->LocalIdentifier > 0
                    ? std::optional<std::int32_t>(Value->LocalIdentifier)
                    : std::nullopt,
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_BRANCH_ELSE)
        {
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerBranchElse{
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_BRANCH_RETURN)
        {
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerBranchReturn{
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_HANDLER_RETURN)
        {
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerHandlerReturn{
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_END_BRANCH)
        {
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerBranchEnd{
                .LiveArmMask = static_cast<std::uint32_t>(Value->IntegerValue),
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_DECLARE_LOCAL_INTEGER)
        {
            if (Value->TextUtf8 == nullptr || Value->TextLength == 0U ||
                (Value->BooleanLiteral != 0U && (Value->SecondTextUtf8 == nullptr || Value->SecondTextLength == 0U)))
            {
                return;
            }
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerLocalIntegerDeclaration{
                .Identifier = Value->IntegerValue,
                .InitialValue = Value->IncrementAmount,
                .Name = std::string(Value->TextUtf8, Value->TextLength),
                .PersistentName = Value->BooleanLiteral != 0U
                    ? std::string(Value->SecondTextUtf8, Value->SecondTextLength)
                    : std::string(),
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_ALIAS_LOCAL_INTEGER)
        {
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerLocalIntegerAlias{
                .DestinationIdentifier = Value->IntegerValue,
                .SourceIdentifier = Value->IncrementAmount,
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_ADD_LOCAL_INTEGER)
        {
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerLocalIntegerAddition{
                .Identifier = Value->IntegerValue,
                .Amount = Value->IncrementAmount,
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_WRITE_LOCAL_INTEGER)
        {
            if (Value->TextUtf8 == nullptr || Value->TextLength == 0U)
            {
                return;
            }
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerPersistentIntegerWrite{
                .Name = std::string(Value->TextUtf8, Value->TextLength),
                .ValueIdentifier = Value->IntegerValue,
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_BEGIN_COUNTED_LOOP)
        {
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerCountedLoopBegin{
                .Start = Value->IntegerValue,
                .End = Value->IncrementAmount,
                .LocalIdentifier = Value->LocalIdentifier > 0
                    ? std::optional<std::int32_t>(Value->LocalIdentifier)
                    : std::nullopt,
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_END_COUNTED_LOOP)
        {
            SourceCompilation::ServerCountedLoopTransferKind Transfer =
                SourceCompilation::ServerCountedLoopTransferKind::None;
            if (Value->IntegerValue == MILIASTRA_COMPILER_FRONTEND_LOOP_TRANSFER_BREAK)
            {
                Transfer = SourceCompilation::ServerCountedLoopTransferKind::Break;
            }
            else if (Value->IntegerValue == MILIASTRA_COMPILER_FRONTEND_LOOP_TRANSFER_CONTINUE)
            {
                Transfer = SourceCompilation::ServerCountedLoopTransferKind::Continue;
            }
            else if (Value->IntegerValue != MILIASTRA_COMPILER_FRONTEND_LOOP_TRANSFER_NONE)
            {
                return;
            }
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerCountedLoopEnd{
                .Transfer = Transfer,
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_START_REPEATING_TIMER)
        {
            if (Value->TextUtf8 == nullptr || Value->TextLength == 0U)
            {
                return;
            }
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerStartRepeatingTimer{
                .TimerName = std::string(Value->TextUtf8, Value->TextLength),
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind == MILIASTRA_COMPILER_FRONTEND_LOWERING_SPAWN_RANDOM_PREFAB_FROM_LISTS)
        {
            if (Value->TextUtf8 == nullptr || Value->TextLength == 0U ||
                Value->SecondTextUtf8 == nullptr || Value->SecondTextLength == 0U)
            {
                return;
            }
            CallbackState->ServerOperations.emplace_back(SourceCompilation::ServerSpawnRandomPrefabFromLists{
                .PrefabListName = std::string(Value->TextUtf8, Value->TextLength),
                .SpawnPointGuidListName = std::string(Value->SecondTextUtf8, Value->SecondTextLength),
                .Location = std::move(Location)
            });
            return;
        }
        if (Value->Kind != MILIASTRA_COMPILER_FRONTEND_LOWERING_BOOLEAN_VALUE)
        {
            return;
        }

        SourceCompilation::BooleanValueKind Kind;
        if (Value->BooleanKind == MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL)
        {
            Kind = SourceCompilation::BooleanValueKind::Literal;
        }
        else if (Value->BooleanKind == MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_CURSOR_ACTIVE)
        {
            Kind = SourceCompilation::BooleanValueKind::CursorActive;
        }
        else if (Value->BooleanKind == MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_NOT_CURSOR_ACTIVE)
        {
            Kind = SourceCompilation::BooleanValueKind::NotCursorActive;
        }
        else
        {
            return;
        }

        CallbackState->LoweringValue = SourceCompilation::BooleanValue{
            .Kind = Kind,
            .Literal = Value->BooleanLiteral != 0U,
            .Location = std::move(Location)
        };
    }

    void PrintEngineDiagnostics(const DiagnosticCollection& Diagnostics)
    {
        for (const Diagnostic& Value : Diagnostics)
        {
            std::cerr << "error: " << Value.Message << '\n';
        }
    }

    void PrintSourceLocatedEngineDiagnostics(
        const DiagnosticCollection& Diagnostics,
        const SourceCompilation::SourceLocation& Location)
    {
        if (Diagnostics.empty())
        {
            std::cerr << "error: the selected graph profile could not lower this source operation.\n";
            return;
        }
        for (const Diagnostic& Value : Diagnostics)
        {
            if (Location.IsValid())
            {
                std::cerr << Location.FileName << ':' << Location.Line << ':' << Location.Column << ": ";
            }
            std::cerr << "error: " << Value.Message << '\n';
        }
    }

    [[nodiscard]] std::filesystem::path GetExecutableDirectory()
    {
        std::wstring ModulePath(32768U, L'\0');
        const DWORD Length = GetModuleFileNameW(nullptr, ModulePath.data(), static_cast<DWORD>(ModulePath.size()));
        if (Length == 0U || Length >= ModulePath.size())
        {
            return {};
        }
        ModulePath.resize(Length);
        return std::filesystem::path(ModulePath).parent_path();
    }

    [[nodiscard]] bool PathsMatch(const std::filesystem::path& Left, const std::filesystem::path& Right)
    {
        const std::wstring LeftText = Left.lexically_normal().native();
        const std::wstring RightText = Right.lexically_normal().native();
        if (CompareStringOrdinal(
                LeftText.data(), static_cast<int>(LeftText.size()),
                RightText.data(), static_cast<int>(RightText.size()), TRUE) == CSTR_EQUAL)
        {
            return true;
        }

        const auto OpenForIdentity = [](const std::filesystem::path& Path)
        {
            return CreateFileW(
                Path.c_str(),
                FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS,
                nullptr);
        };

        HANDLE LeftHandle = OpenForIdentity(Left);
        if (LeftHandle == INVALID_HANDLE_VALUE)
        {
            return false;
        }
        HANDLE RightHandle = OpenForIdentity(Right);
        if (RightHandle == INVALID_HANDLE_VALUE)
        {
            CloseHandle(LeftHandle);
            return false;
        }

        BY_HANDLE_FILE_INFORMATION LeftInformation{};
        BY_HANDLE_FILE_INFORMATION RightInformation{};
        const bool HaveInformation = GetFileInformationByHandle(LeftHandle, &LeftInformation) != FALSE &&
            GetFileInformationByHandle(RightHandle, &RightInformation) != FALSE;
        CloseHandle(LeftHandle);
        CloseHandle(RightHandle);
        return HaveInformation && LeftInformation.dwVolumeSerialNumber == RightInformation.dwVolumeSerialNumber &&
            LeftInformation.nFileIndexHigh == RightInformation.nFileIndexHigh &&
            LeftInformation.nFileIndexLow == RightInformation.nFileIndexLow;
    }

    [[nodiscard]] bool IsWithinDirectory(const std::filesystem::path& Path, const std::filesystem::path& Directory)
    {
        std::error_code PathError;
        std::filesystem::path CanonicalPath = std::filesystem::weakly_canonical(Path, PathError);
        if (PathError)
        {
            CanonicalPath = Path.lexically_normal();
        }
        std::error_code DirectoryError;
        std::filesystem::path CanonicalDirectory = std::filesystem::weakly_canonical(Directory, DirectoryError);
        if (DirectoryError)
        {
            CanonicalDirectory = Directory.lexically_normal();
        }

        const std::wstring PathText = CanonicalPath.native();
        std::wstring DirectoryText = CanonicalDirectory.native();
        while (DirectoryText.size() > 1U && (DirectoryText.back() == L'\\' || DirectoryText.back() == L'/'))
        {
            DirectoryText.pop_back();
        }
        if (CompareStringOrdinal(
                PathText.data(), static_cast<int>(PathText.size()),
                DirectoryText.data(), static_cast<int>(DirectoryText.size()), TRUE) == CSTR_EQUAL)
        {
            return true;
        }
        if (PathText.size() <= DirectoryText.size() ||
            (PathText[DirectoryText.size()] != L'\\' && PathText[DirectoryText.size()] != L'/') ||
            CompareStringOrdinal(
                PathText.data(), static_cast<int>(DirectoryText.size()),
                DirectoryText.data(), static_cast<int>(DirectoryText.size()), TRUE) != CSTR_EQUAL)
        {
            return false;
        }
        return true;
    }

    [[nodiscard]] bool OutputAliasesProtectedInput(
        std::span<const std::filesystem::path> ConsumedInputs,
        const std::filesystem::path& OutputPath)
    {
        const std::filesystem::path ExecutableDirectory = GetExecutableDirectory();
        if (ExecutableDirectory.empty())
        {
            return true;
        }

        if (std::any_of(ConsumedInputs.begin(), ConsumedInputs.end(),
                [&OutputPath](const std::filesystem::path& InputPath)
                {
                    return PathsMatch(InputPath, OutputPath);
                }) ||
            PathsMatch(ExecutableDirectory / L"mppc.exe", OutputPath) ||
            PathsMatch(ExecutableDirectory / L"MiliastraCompilerFrontend.dll", OutputPath) ||
            IsWithinDirectory(OutputPath, ExecutableDirectory / L"include") ||
            IsWithinDirectory(OutputPath, ExecutableDirectory / L"lib" / L"clang"))
        {
            return true;
        }
        return false;
    }

    [[nodiscard]] int Run(const CommandLine& Arguments)
    {
        std::error_code PathError;
        const std::filesystem::path AbsoluteSourcePath = std::filesystem::absolute(Arguments.SourcePath, PathError);
        if (PathError)
        {
            std::cerr << "error: could not resolve the source path.\n";
            return SourceFailure;
        }

        const std::uintmax_t SourceSize = std::filesystem::file_size(AbsoluteSourcePath, PathError);
        if (PathError || SourceSize == 0U || SourceSize > MaximumSourceBytes)
        {
            std::cerr << "error: the source file is empty, unavailable, or larger than 16 MiB.\n";
            return SourceFailure;
        }

        std::ifstream SourceFile(AbsoluteSourcePath, std::ios::binary);
        if (!SourceFile)
        {
            std::cerr << "error: could not open the source file.\n";
            return SourceFailure;
        }

        std::string Source(static_cast<std::size_t>(SourceSize), '\0');
        SourceFile.read(Source.data(), static_cast<std::streamsize>(Source.size()));
        if (SourceFile.bad() || SourceFile.gcount() != static_cast<std::streamsize>(Source.size()))
        {
            std::cerr << "error: the source file changed or could not be read completely.\n";
            return SourceFailure;
        }

        std::string SourceName = PathToUtf8(AbsoluteSourcePath);
        const std::string SourceIncludeDirectory = PathToUtf8(AbsoluteSourcePath.parent_path());
        FrontendCallbackState CallbackState{SourceName, {AbsoluteSourcePath}};
        const MiliastraCompilerFrontendRequestV7 Request{
            .StructSize = sizeof(MiliastraCompilerFrontendRequestV7),
            .ApiVersion = MILIASTRA_COMPILER_FRONTEND_API_VERSION_V7,
            .SourceUtf8 = Source.data(),
            .SourceLength = Source.size(),
            .EntryNameUtf8 = Arguments.EntryName.data(),
            .EntryNameLength = Arguments.EntryName.size(),
            .TargetProfile = Arguments.TargetProfile,
            .EventNameUtf8 = Arguments.EventName.empty() ? nullptr : Arguments.EventName.data(),
            .EventNameLength = Arguments.EventName.size(),
            .SignalNameUtf8 = Arguments.SignalName.empty() ? nullptr : Arguments.SignalName.data(),
            .SignalNameLength = Arguments.SignalName.size(),
            .VirtualFileNameUtf8 = SourceName.data(),
            .VirtualFileNameLength = SourceName.size(),
            .SourceIncludeDirectoryUtf8 = SourceIncludeDirectory.data(),
            .SourceIncludeDirectoryLength = SourceIncludeDirectory.size(),
            .DiagnosticCallback = PrintFrontendDiagnostic,
            .InputFileCallback = RecordFrontendInputFile,
            .LoweringCallback = CaptureFrontendLoweringValue,
            .UserData = &CallbackState
        };
        MiliastraCompilerFrontendResultV7 FrontendResult{
            .StructSize = sizeof(MiliastraCompilerFrontendResultV7)
        };
        const std::uint32_t FrontendStatus = MiliastraCompilerFrontend_CompileV7(&Request, &FrontendResult);
        if (FrontendStatus != MILIASTRA_COMPILER_FRONTEND_STATUS_SUCCESS)
        {
            return SourceFailure;
        }
        if (Arguments.TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_CLIENT_BOOL_FILTER &&
            !CallbackState.LoweringValue.has_value())
        {
            std::cerr << "error: the source frontend completed without providing a typed lowering value.\n";
            return SourceFailure;
        }

        if (Arguments.TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_SERVER_ENTITY && CallbackState.ServerOperations.empty())
        {
            std::cerr << "error: the source frontend completed without a supported Server authoring operation.\n";
            return SourceFailure;
        }

        std::optional<GraphIR> CompiledGraph;
        std::optional<GiaEncodedGia> CompiledGia;
        if (Arguments.TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_CLIENT_BOOL_FILTER)
        {
            const SourceCompilation::SourceLocation& LoweringLocation = CallbackState.LoweringValue->Location;
            const auto Compilation = SourceCompilation::CompilerService::CompileClientFilter(SourceCompilation::ClientFilterRequest{
                .GraphIdentifier = GiaGraphIdentifier(Arguments.GraphIdentifier),
                .LevelIdentifier = GiaGraphIdentifier(Arguments.LevelIdentifier),
                .GraphName = Arguments.GraphName,
                .UniqueIdentifier = GiaUniqueIdentifier(Arguments.UniqueIdentifier),
                .TimestampSeconds = Arguments.TimestampSeconds,
                .AssetFileName = Arguments.AssetFileName,
                .ReturnValue = *CallbackState.LoweringValue
            });
            if (!Compilation.has_value())
            {
                PrintSourceLocatedEngineDiagnostics(Compilation.error(), LoweringLocation);
                return SourceFailure;
            }
            CompiledGraph = Compilation->Graph;
            CompiledGia = Compilation->Gia;
        }
        else
        {
            const SourceCompilation::SourceLocation& LoweringLocation =
                std::visit([](const auto& Operation) -> const SourceCompilation::SourceLocation&
                {
                    return Operation.Location;
                }, CallbackState.ServerOperations.front());
            const auto Compilation = SourceCompilation::CompilerService::CompileServerEntityEvent(SourceCompilation::ServerEntityEventRequest{
                .GraphIdentifier = GiaGraphIdentifier(Arguments.GraphIdentifier),
                .LevelIdentifier = GiaGraphIdentifier(Arguments.LevelIdentifier),
                .GraphName = Arguments.GraphName,
                .UniqueIdentifier = GiaUniqueIdentifier(Arguments.UniqueIdentifier),
                .TimestampSeconds = Arguments.TimestampSeconds,
                .AssetFileName = Arguments.AssetFileName,
                .EventName = Arguments.EventName,
                .SignalName = Arguments.SignalName,
                .Operations = CallbackState.ServerOperations
            });
            if (!Compilation.has_value())
            {
                PrintSourceLocatedEngineDiagnostics(Compilation.error(), LoweringLocation);
                return SourceFailure;
            }
            CompiledGraph = Compilation->Graph;
            CompiledGia = Compilation->Gia;
        }

        if (Arguments.CheckOnly)
        {
            std::cout << (Arguments.TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_SERVER_ENTITY
                ? "Source and Server Entity / Beyond checks passed.\n"
                : "Source and Client bool_filter / Beyond checks passed.\n");
            return 0;
        }

        const std::filesystem::path AbsoluteOutputPath = std::filesystem::absolute(Arguments.OutputPath, PathError);
        const std::wstring_view ExpectedExtension = Arguments.EmitGraphJson ? L".json" : L".gia";
        const std::wstring ActualExtension = AbsoluteOutputPath.extension().native();
        if (PathError || CompareStringOrdinal(
                ActualExtension.data(), static_cast<int>(ActualExtension.size()),
                ExpectedExtension.data(), static_cast<int>(ExpectedExtension.size()), TRUE) != CSTR_EQUAL ||
            OutputAliasesProtectedInput(CallbackState.ConsumedInputPaths, AbsoluteOutputPath))
        {
            std::cerr << "error: the output path has the wrong extension, is invalid, or aliases an input used by the compiler.\n";
            return ArtifactFailure;
        }

        const ArtifactWriteRequest WriteRequest(
            AbsoluteOutputPath,
            Arguments.ReplaceExisting
                ? ArtifactExistingDestinationPolicy::CreateOrReplace
                : ArtifactExistingDestinationPolicy::FailIfExists,
            Arguments.CreateParent
                ? ArtifactParentDirectoryPolicy::CreateMissing
                : ArtifactParentDirectoryPolicy::RequireExisting);
        const auto Written = Arguments.EmitGraphJson
            ? ArtifactWriter::WriteText(GraphIRJson::Serialize(*CompiledGraph).dump(), WriteRequest)
            : GiaArtifactWriter::Write(*CompiledGia, WriteRequest);
        if (!Written.has_value())
        {
            PrintEngineDiagnostics(Written.error());
            return ArtifactFailure;
        }

        std::cout << "Wrote " << PathToUtf8(AbsoluteOutputPath) << '\n';
        return 0;
    }
}

int wmain(int ArgumentCount, wchar_t** Arguments)
{
    if (ArgumentCount == 2 &&
        (std::wstring_view(Arguments[1]) == L"--help" || std::wstring_view(Arguments[1]) == L"-h" ||
            std::wstring_view(Arguments[1]) == L"help"))
    {
        PrintHelp();
        return 0;
    }

    CommandLine Parsed;
    if (!ParseCommandLine(ArgumentCount, Arguments, Parsed))
    {
        PrintHelp();
        return UsageFailure;
    }

    try
    {
        return Run(Parsed);
    }
    catch (const std::exception& Exception)
    {
        std::cerr << "error: " << Exception.what() << '\n';
        return SourceFailure;
    }
    catch (...)
    {
        std::cerr << "error: unexpected compiler failure.\n";
        return SourceFailure;
    }
}
