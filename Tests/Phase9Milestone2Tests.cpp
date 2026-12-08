#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define GUID WindowsGuid

#include <Windows.h>

#undef GUID

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <expected>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "gia.pb.h"

#include "MiliastraPlusPlusGiaClientBooleanFilterBeyondPackage.h"
#include "MiliastraPlusPlusGiaExporter.h"
#include "MiliastraPlusPlusGraphBuilder.h"
#include "MiliastraPlusPlusGraphIRJson.h"

using namespace MiliastraPlusPlus;

#define MPP_CHECK(Expression)                                                   \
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
    constexpr std::int64_t LiteralGraphIdentifier = 93001;
    constexpr std::int64_t LiteralUniqueIdentifier = 93002;
    constexpr std::int64_t QueryGraphIdentifier = 93003;
    constexpr std::int64_t QueryUniqueIdentifier = 93004;
    constexpr std::string_view GraphName = "Phase 9 Source Filter";
    constexpr std::string_view ResultIdentity = "200000";
    constexpr std::string_view CursorActiveIdentity = "200284";

    struct ProcessResult final
    {
        DWORD ExitCode = 0xffffffffU;
        std::string StandardOutput;
        std::string StandardError;
    };

    struct ExpectedLiteralGraph final
    {
        GraphIR Graph;
        GiaEncodedGia Artifact;
    };

    class TemporaryDirectory final
    {
    public:
        TemporaryDirectory()
        {
            std::array<wchar_t, MAX_PATH> TemporaryPath{};
            std::array<wchar_t, MAX_PATH> TemporaryFile{};
            const DWORD PathLength = GetTempPathW(static_cast<DWORD>(TemporaryPath.size()), TemporaryPath.data());
            MPP_CHECK(PathLength != 0U && PathLength < TemporaryPath.size());
            MPP_CHECK(GetTempFileNameW(TemporaryPath.data(), L"mpp", 0U, TemporaryFile.data()) != 0U);
            MPP_CHECK(DeleteFileW(TemporaryFile.data()) != FALSE);
            MPP_CHECK(CreateDirectoryW(TemporaryFile.data(), nullptr) != FALSE);
            m_Path = TemporaryFile.data();
        }

        TemporaryDirectory(const TemporaryDirectory&) = delete;
        TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

        ~TemporaryDirectory()
        {
            std::error_code Error;
            std::filesystem::remove_all(m_Path, Error);
        }

        [[nodiscard]] const std::filesystem::path& GetPath() const noexcept
        {
            return m_Path;
        }

    private:
        std::filesystem::path m_Path;
    };

    [[nodiscard]] std::wstring QuoteArgument(std::wstring_view Argument)
    {
        std::wstring Result(1U, L'"');
        std::size_t BackslashCount = 0U;
        for (wchar_t Character : Argument)
        {
            if (Character == L'\\')
            {
                ++BackslashCount;
                continue;
            }
            if (Character == L'"')
            {
                Result.append(BackslashCount * 2U + 1U, L'\\');
                Result.push_back(L'"');
                BackslashCount = 0U;
                continue;
            }

            Result.append(BackslashCount, L'\\');
            BackslashCount = 0U;
            Result.push_back(Character);
        }
        Result.append(BackslashCount * 2U, L'\\');
        Result.push_back(L'"');
        return Result;
    }

    [[nodiscard]] std::wstring GetDirectoryPath(bool SystemDirectory)
    {
        std::array<wchar_t, MAX_PATH> Path{};
        const UINT Length = SystemDirectory
            ? GetSystemDirectoryW(Path.data(), static_cast<UINT>(Path.size()))
            : GetWindowsDirectoryW(Path.data(), static_cast<UINT>(Path.size()));
        MPP_CHECK(Length != 0U && Length < Path.size());
        return std::wstring(Path.data(), Length);
    }

    [[nodiscard]] std::vector<wchar_t> MakeRestrictedEnvironment(const std::filesystem::path& TemporaryPath)
    {
        const std::wstring SystemPath = GetDirectoryPath(true);
        const std::wstring WindowsPath = GetDirectoryPath(false);
        const std::wstring TempPath = TemporaryPath.native();
        const std::array<std::wstring, 4U> Variables{
            L"PATH=" + SystemPath + L";" + WindowsPath,
            L"SystemRoot=" + WindowsPath,
            L"TEMP=" + TempPath,
            L"TMP=" + TempPath
        };

        std::vector<wchar_t> Environment;
        for (const std::wstring& Variable : Variables)
        {
            Environment.insert(Environment.end(), Variable.begin(), Variable.end());
            Environment.push_back(L'\0');
        }
        Environment.push_back(L'\0');
        return Environment;
    }

    [[nodiscard]] std::string ReadText(const std::filesystem::path& Path)
    {
        std::ifstream Stream(Path, std::ios::binary);
        if (!Stream)
        {
            return {};
        }
        return std::string(std::istreambuf_iterator<char>(Stream), std::istreambuf_iterator<char>());
    }

    [[nodiscard]] std::string PathToUtf8(const std::filesystem::path& Path)
    {
        const std::u8string Utf8Path = Path.u8string();
        return std::string(reinterpret_cast<const char*>(Utf8Path.data()), Utf8Path.size());
    }

    [[nodiscard]] std::vector<char> ReadBytes(const std::filesystem::path& Path)
    {
        std::ifstream Stream(Path, std::ios::binary);
        if (!Stream)
        {
            return {};
        }
        return std::vector<char>(std::istreambuf_iterator<char>(Stream), std::istreambuf_iterator<char>());
    }

    void WriteText(const std::filesystem::path& Path, std::string_view Text)
    {
        std::ofstream Stream(Path, std::ios::binary | std::ios::trunc);
        MPP_CHECK(Stream.is_open());
        Stream.write(Text.data(), static_cast<std::streamsize>(Text.size()));
        Stream.close();
        MPP_CHECK(Stream.good());
    }

    [[nodiscard]] ProcessResult RunCompiler(
        const std::filesystem::path& Executable,
        const std::filesystem::path& WorkingDirectory,
        const std::vector<std::wstring>& Arguments)
    {
        const std::filesystem::path StandardOutputPath = WorkingDirectory / L"process stdout.txt";
        const std::filesystem::path StandardErrorPath = WorkingDirectory / L"process stderr.txt";
        const std::filesystem::path NullInputPath = L"NUL";
        SECURITY_ATTRIBUTES InheritableAttributes{
            .nLength = sizeof(SECURITY_ATTRIBUTES),
            .lpSecurityDescriptor = nullptr,
            .bInheritHandle = TRUE
        };

        HANDLE StandardOutput = CreateFileW(
            StandardOutputPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &InheritableAttributes,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        HANDLE StandardError = CreateFileW(
            StandardErrorPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &InheritableAttributes,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        HANDLE StandardInput = CreateFileW(
            NullInputPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &InheritableAttributes,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        MPP_CHECK(StandardOutput != INVALID_HANDLE_VALUE && StandardError != INVALID_HANDLE_VALUE &&
            StandardInput != INVALID_HANDLE_VALUE);

        STARTUPINFOW Startup{};
        Startup.cb = sizeof(STARTUPINFOW);
        Startup.dwFlags = STARTF_USESTDHANDLES;
        Startup.hStdInput = StandardInput;
        Startup.hStdOutput = StandardOutput;
        Startup.hStdError = StandardError;

        std::wstring CommandLine = QuoteArgument(Executable.native());
        for (const std::wstring& Argument : Arguments)
        {
            CommandLine.push_back(L' ');
            CommandLine.append(QuoteArgument(Argument));
        }
        std::vector<wchar_t> MutableCommandLine(CommandLine.begin(), CommandLine.end());
        MutableCommandLine.push_back(L'\0');
        std::vector<wchar_t> Environment = MakeRestrictedEnvironment(WorkingDirectory);

        PROCESS_INFORMATION Process{};
        const BOOL Started = CreateProcessW(
            Executable.c_str(),
            MutableCommandLine.data(),
            nullptr,
            nullptr,
            TRUE,
            CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
            Environment.data(),
            WorkingDirectory.c_str(),
            &Startup,
            &Process);
        CloseHandle(StandardOutput);
        CloseHandle(StandardError);
        CloseHandle(StandardInput);
        MPP_CHECK(Started != FALSE);

        const DWORD WaitResult = WaitForSingleObject(Process.hProcess, 30000U);
        if (WaitResult != WAIT_OBJECT_0)
        {
            TerminateProcess(Process.hProcess, 0xffffffffU);
            WaitForSingleObject(Process.hProcess, 5000U);
        }

        ProcessResult Result;
        MPP_CHECK(WaitResult == WAIT_OBJECT_0);
        MPP_CHECK(GetExitCodeProcess(Process.hProcess, &Result.ExitCode) != FALSE);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        Result.StandardOutput = ReadText(StandardOutputPath);
        Result.StandardError = ReadText(StandardErrorPath);
        return Result;
    }

    [[nodiscard]] std::vector<std::wstring> MakeCompileArguments(
        std::wstring_view Source,
        std::wstring_view Output,
        std::wstring_view Entry,
        std::wstring_view GraphIdentifier,
        std::wstring_view UniqueIdentifier,
        bool Replace = false,
        bool CreateParent = false,
        bool EmitGraphJson = false,
        std::wstring_view AssetFileName = {})
    {
        std::vector<std::wstring> Arguments{
            L"compile",
            std::wstring(Source),
            L"--entry", std::wstring(Entry),
            L"--target", L"client-bool-filter",
            L"--mode", L"beyond",
            L"--graph-name", std::wstring(GraphName.begin(), GraphName.end()),
            L"--graph-id", std::wstring(GraphIdentifier),
            L"--unique-id", std::wstring(UniqueIdentifier),
            L"--timestamp", L"0",
            L"--output", std::wstring(Output)
        };
        if (Replace)
        {
            Arguments.push_back(L"--replace");
        }
        if (CreateParent)
        {
            Arguments.push_back(L"--create-parent");
        }
        if (EmitGraphJson)
        {
            Arguments.push_back(L"--emit");
            Arguments.push_back(L"graph-json");
        }
        if (!AssetFileName.empty())
        {
            Arguments.push_back(L"--file-name");
            Arguments.emplace_back(AssetFileName);
        }
        return Arguments;
    }

    [[nodiscard]] std::vector<std::wstring> MakeServerCompileArguments(
        std::wstring_view Source,
        std::wstring_view Output,
        std::wstring_view EventName,
        std::wstring_view HandlerName,
        std::wstring_view GraphIdentifier,
        std::wstring_view UniqueIdentifier,
        bool CheckOnly = false,
        bool EmitGraphJson = false,
        std::wstring_view SignalName = {})
    {
        std::vector<std::wstring> Arguments{
            CheckOnly ? L"check" : L"compile",
            std::wstring(Source),
            L"--event", std::wstring(EventName) + L"=" + std::wstring(HandlerName),
            L"--target", L"server-entity",
            L"--mode", L"beyond",
            L"--graph-name", L"Phase 10 Server Entity Created",
            L"--graph-id", std::wstring(GraphIdentifier),
            L"--unique-id", std::wstring(UniqueIdentifier),
            L"--timestamp", L"0"
        };
        if (!SignalName.empty())
        {
            Arguments.push_back(L"--signal-name");
            Arguments.emplace_back(SignalName);
        }
        if (!CheckOnly)
        {
            Arguments.push_back(L"--output");
            Arguments.push_back(std::wstring(Output));
        }
        if (EmitGraphJson)
        {
            Arguments.push_back(L"--emit");
            Arguments.push_back(L"graph-json");
        }
        return Arguments;
    }

    [[nodiscard]] std::expected<ExpectedLiteralGraph, DiagnosticCollection> BuildExpectedLiteral(bool Value)
    {
        const auto Context = GiaClientBooleanFilterBeyondPackage::CreateContext(
            GiaGraphIdentifier(LiteralGraphIdentifier), std::string(GraphName), GiaUniqueIdentifier(LiteralUniqueIdentifier));
        if (!Context.has_value())
        {
            return std::unexpected(Context.error());
        }

        const DescriptorCatalogueEntry* Entry = Context->GetRegistryContext().GetCatalogue().FindByExternalIdentity(
            ExternalNodeIdentity(std::string(ResultIdentity)));
        if (Entry == nullptr)
        {
            return std::unexpected(DiagnosticCollection{});
        }

        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        const auto Node = Builder.AddNode(Entry->GetDescriptorIdentifier());
        if (!Node.has_value())
        {
            return std::unexpected(Node.error());
        }
        const auto Binding = Builder.BindInput<bool>(
            *Node, PinIndex(0U), ValueOrExpr<bool>(LiteralValue(LiteralValue::Data{Value})));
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

        return ExpectedLiteralGraph{std::move(*Graph), std::move(*Artifact)};
    }

    [[nodiscard]] std::expected<GiaEncodedGia, DiagnosticCollection> BuildExpectedCursorQuery(
        bool CursorFirst,
        std::string AssetFileName = {})
    {
        const auto Context = GiaClientBooleanFilterBeyondPackage::CreateContext(
            GiaGraphIdentifier(QueryGraphIdentifier), std::string(GraphName), GiaUniqueIdentifier(QueryUniqueIdentifier),
            {}, 0U, std::move(AssetFileName));
        if (!Context.has_value())
        {
            return std::unexpected(Context.error());
        }

        const auto& Catalogue = Context->GetRegistryContext().GetCatalogue();
        const DescriptorCatalogueEntry* CursorEntry = Catalogue.FindByExternalIdentity(
            ExternalNodeIdentity(std::string(CursorActiveIdentity)));
        const DescriptorCatalogueEntry* ResultEntry = Catalogue.FindByExternalIdentity(
            ExternalNodeIdentity(std::string(ResultIdentity)));
        if (CursorEntry == nullptr || ResultEntry == nullptr)
        {
            return std::unexpected(DiagnosticCollection{});
        }

        GraphBuilder Builder(Context->GetRegistryContext().GetRegistry());
        std::optional<NodeHandle> CursorNode;
        std::optional<NodeHandle> ResultNode;
        if (CursorFirst)
        {
            const auto AddedCursor = Builder.AddNode(CursorEntry->GetDescriptorIdentifier());
            if (!AddedCursor.has_value())
            {
                return std::unexpected(AddedCursor.error());
            }
            CursorNode = *AddedCursor;
        }

        const auto AddedResult = Builder.AddNode(ResultEntry->GetDescriptorIdentifier());
        if (!AddedResult.has_value())
        {
            return std::unexpected(AddedResult.error());
        }
        ResultNode = *AddedResult;

        if (!CursorFirst)
        {
            const auto AddedCursor = Builder.AddNode(CursorEntry->GetDescriptorIdentifier());
            if (!AddedCursor.has_value())
            {
                return std::unexpected(AddedCursor.error());
            }
            CursorNode = *AddedCursor;
        }

        const auto CursorOutput = Builder.GetOutput<bool>(*CursorNode, PinIndex(0U));
        if (!CursorOutput.has_value())
        {
            return std::unexpected(CursorOutput.error());
        }
        const auto Binding = Builder.BindInput<bool>(*ResultNode, PinIndex(0U), ValueOrExpr<bool>(*CursorOutput));
        if (!Binding.has_value())
        {
            return std::unexpected(Binding.error());
        }
        auto Graph = std::move(Builder).Finalize();
        if (!Graph.has_value())
        {
            return std::unexpected(Graph.error());
        }
        return GiaExporter::Export(*Graph, *Context);
    }

    [[nodiscard]] bool MatchesArtifact(const std::vector<char>& Actual, const GiaEncodedGia& Expected)
    {
        const std::span<const std::byte> ExpectedBytes = Expected.GetBytes();
        return Actual.size() == ExpectedBytes.size() &&
            std::equal(Actual.begin(), Actual.end(), reinterpret_cast<const char*>(ExpectedBytes.data()));
    }

    [[nodiscard]] Root DecodeArtifact(const std::vector<char>& Bytes)
    {
        constexpr std::size_t GiaHeaderBytes = 20U;
        constexpr std::size_t GiaTailBytes = 4U;
        MPP_CHECK(Bytes.size() > GiaHeaderBytes + GiaTailBytes);
        const std::size_t PayloadSize = Bytes.size() - GiaHeaderBytes - GiaTailBytes;
        MPP_CHECK(PayloadSize <= static_cast<std::size_t>(std::numeric_limits<int>::max()));
        Root Decoded;
        MPP_CHECK(Decoded.ParseFromArray(Bytes.data() + GiaHeaderBytes, static_cast<int>(PayloadSize)));
        MPP_CHECK(Decoded.has_graph());
        return Decoded;
    }

    void ExpectSourceFailure(
        const std::filesystem::path& Executable,
        const std::filesystem::path& WorkingDirectory,
        std::wstring_view SourceName,
        std::string_view SourceText,
        std::wstring_view EntryName,
        std::wstring_view OutputName,
        std::wstring_view GraphIdentifier,
        std::wstring_view UniqueIdentifier,
        std::string_view ExpectedDiagnostic,
        std::uint32_t ExpectedLine = 0U,
        std::uint32_t ExpectedColumn = 0U)
    {
        const std::filesystem::path SourcePath = WorkingDirectory / SourceName;
        const std::filesystem::path OutputPath = WorkingDirectory / OutputName;
        WriteText(SourcePath, SourceText);
        MPP_CHECK(!std::filesystem::exists(OutputPath));

        const ProcessResult Result = RunCompiler(
            Executable,
            WorkingDirectory,
            MakeCompileArguments(SourceName, OutputName, EntryName, GraphIdentifier, UniqueIdentifier));
        MPP_CHECK(Result.ExitCode == 3U);
        const std::string DiagnosticPath = PathToUtf8(SourcePath);
        MPP_CHECK(Result.StandardError.find(DiagnosticPath) != std::string::npos);
        MPP_CHECK(Result.StandardError.find(ExpectedDiagnostic) != std::string::npos);
        if (ExpectedLine != 0U)
        {
            std::string Location = DiagnosticPath + ":" + std::to_string(ExpectedLine) + ":";
            if (ExpectedColumn != 0U)
            {
                Location += std::to_string(ExpectedColumn) + ":";
            }
            MPP_CHECK(Result.StandardError.find(Location) != std::string::npos);
        }
        MPP_CHECK(!std::filesystem::exists(OutputPath));
    }

    void TestLiteralAndConnectedSamples(
        const std::filesystem::path& Executable,
        const std::filesystem::path& LiteralSample,
        const std::filesystem::path& CursorSample)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path LiteralSource = Temporary.GetPath() / L"Keep Entity from sample.cpp";
        const std::filesystem::path CursorSource = Temporary.GetPath() / L"Cursor Active from sample.cpp";
        const std::filesystem::path LiteralOutput = Temporary.GetPath() / L"keep entity output.gia";
        const std::filesystem::path CursorOutput = Temporary.GetPath() / L"cursor active output.gia";
        std::filesystem::copy_file(LiteralSample, LiteralSource);
        std::filesystem::copy_file(CursorSample, CursorSource);

        ProcessResult LiteralRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), LiteralOutput.filename().native(),
                L"Samples::Client::KeepEntity", L"93001", L"93002"));
        MPP_CHECK(LiteralRun.ExitCode == 0U);
        const auto ExpectedTrue = BuildExpectedLiteral(true);
        MPP_CHECK(ExpectedTrue.has_value());
        std::vector<char> TrueBytes = ReadBytes(LiteralOutput);
        MPP_CHECK(MatchesArtifact(TrueBytes, ExpectedTrue->Artifact));
        MPP_CHECK(DecodeArtifact(TrueBytes).graph().which() == GraphUnit::BooleanFilter);

        const std::filesystem::path LiteralJsonOutput = Temporary.GetPath() / L"keep entity output.json";
        const ProcessResult LiteralJsonRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), LiteralJsonOutput.filename().native(),
                L"Samples::Client::KeepEntity", L"93001", L"93002", false, false, true));
        MPP_CHECK(LiteralJsonRun.ExitCode == 0U);
        const std::string LiteralJson = ReadText(LiteralJsonOutput);
        const GraphIRJson::Json ExpectedJson = GraphIRJson::Serialize(ExpectedTrue->Graph);
        MPP_CHECK(ExpectedJson.at("irVersion") == 3);
        MPP_CHECK(LiteralJson == ExpectedJson.dump());
        const GraphIRJson::Json ParsedJson = GraphIRJson::Json::parse(LiteralJson, nullptr, false);
        MPP_CHECK(!ParsedJson.is_discarded());
        const auto DecodedGraph = GraphIRJson::Deserialize(ParsedJson);
        MPP_CHECK(DecodedGraph.has_value());
        MPP_CHECK(GraphIRJson::Serialize(*DecodedGraph) == ExpectedJson);

        const ProcessResult CheckRun = RunCompiler(
            Executable,
            Temporary.GetPath(),
            {
                L"check",
                LiteralSource.filename().native(),
                L"--entry", L"Samples::Client::KeepEntity",
                L"--target", L"client-bool-filter",
                L"--mode", L"beyond",
                L"--graph-name", std::wstring(GraphName.begin(), GraphName.end()),
                L"--graph-id", L"93001",
                L"--unique-id", L"93002"
            });
        MPP_CHECK(CheckRun.ExitCode == 0U);
        MPP_CHECK(!std::filesystem::exists(Temporary.GetPath() / L"unused.gia"));

        std::string ChangedSource = ReadText(LiteralSource);
        const std::size_t TrueLiteral = ChangedSource.find("= true;");
        MPP_CHECK(TrueLiteral != std::string::npos);
        ChangedSource.replace(TrueLiteral, 7U, "= false;");
        WriteText(LiteralSource, ChangedSource);
        const std::filesystem::path ChangedOutput = Temporary.GetPath() / L"changed output.gia";
        const ProcessResult ChangedRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), ChangedOutput.filename().native(),
                L"Samples::Client::KeepEntity", L"93001", L"93002"));
        MPP_CHECK(ChangedRun.ExitCode == 0U);
        const auto ExpectedFalse = BuildExpectedLiteral(false);
        MPP_CHECK(ExpectedFalse.has_value());
        const std::vector<char> FalseBytes = ReadBytes(ChangedOutput);
        MPP_CHECK(MatchesArtifact(FalseBytes, ExpectedFalse->Artifact));
        MPP_CHECK(FalseBytes != TrueBytes);

        const ProcessResult ReplaceJsonRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), LiteralJsonOutput.filename().native(),
                L"Samples::Client::KeepEntity", L"93001", L"93002", true, false, true));
        MPP_CHECK(ReplaceJsonRun.ExitCode == 0U);
        MPP_CHECK(ReadText(LiteralJsonOutput) == GraphIRJson::Serialize(ExpectedFalse->Graph).dump());

        const ProcessResult QueryRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(CursorSource.filename().native(), CursorOutput.filename().native(),
                L"Samples::Client::KeepCursorActiveEntity", L"93003", L"93004", false, false, false,
                L"CursorActiveFilterTest.gia"));
        MPP_CHECK(QueryRun.ExitCode == 0U);
        const auto ExpectedQuery = BuildExpectedCursorQuery(true, "CursorActiveFilterTest.gia");
        MPP_CHECK(ExpectedQuery.has_value());
        const std::vector<char> QueryBytes = ReadBytes(CursorOutput);
        MPP_CHECK(MatchesArtifact(QueryBytes, *ExpectedQuery));

        const Root QueryRoot = DecodeArtifact(QueryBytes);
        MPP_CHECK(QueryRoot.filepath() == "93004-0-93003-\\CursorActiveFilterTest.gia");
        MPP_CHECK(QueryRoot.gameversion() == "7.2.0");
        const NodeGraph& Graph = QueryRoot.graph().graph().inner().graph();
        MPP_CHECK(Graph.nodes_size() == 2);
        const GraphNode* CursorNode = nullptr;
        const GraphNode* ResultNode = nullptr;
        for (const GraphNode& Node : Graph.nodes())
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
        MPP_CHECK(ResultNode->nodeindex() == 1);
        MPP_CHECK(CursorNode->nodeindex() != ResultNode->nodeindex());
        MPP_CHECK(ResultNode->pins_size() == 2);
        MPP_CHECK(ResultNode->pins(1).value().has_benum());
        MPP_CHECK(ResultNode->pins(1).value().benum().val() == 1000010);
        MPP_CHECK(!ResultNode->pins(1).value().alreadysetval());
        MPP_CHECK(ResultNode->pins(0).connects_size() == 1);
        MPP_CHECK(ResultNode->pins(0).connects(0).id() == CursorNode->nodeindex());
        MPP_CHECK(ResultNode->pins(0).i1().kind() == NodePin::Index::InParam);
        MPP_CHECK(ResultNode->pins(0).i1().index() == 0);
        MPP_CHECK(ResultNode->pins(0).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(ResultNode->pins(0).connects(0).connect().index() == 0);
        MPP_CHECK(ResultNode->pins(0).connects(0).connect2().kind() == NodePin::Index::OutParam);
        MPP_CHECK(ResultNode->pins(0).connects(0).connect2().index() == 0);
        const auto ExpectedReverseOrder = BuildExpectedCursorQuery(false);
        MPP_CHECK(ExpectedReverseOrder.has_value());
        const std::span<const std::byte> ReverseOrderBytes = ExpectedReverseOrder->GetBytes();
        std::vector<char> ReverseOrderArtifact(ReverseOrderBytes.size());
        std::transform(ReverseOrderBytes.begin(), ReverseOrderBytes.end(), ReverseOrderArtifact.begin(),
            [](std::byte Value)
            {
                return static_cast<char>(Value);
            });
        const Root ReverseOrderRoot = DecodeArtifact(ReverseOrderArtifact);
        const NodeGraph& ReverseGraph = ReverseOrderRoot.graph().graph().inner().graph();
        const GraphNode* ReverseCursor = nullptr;
        const GraphNode* ReverseResult = nullptr;
        for (const GraphNode& Node : ReverseGraph.nodes())
        {
            if (Node.genericid().nodeid() == 200284)
            {
                ReverseCursor = &Node;
            }
            else if (Node.genericid().nodeid() == 200000)
            {
                ReverseResult = &Node;
            }
        }
        MPP_CHECK(ReverseCursor != nullptr && ReverseResult != nullptr);
        MPP_CHECK(ReverseResult->nodeindex() == 1);
        MPP_CHECK(ReverseCursor->nodeindex() != ReverseResult->nodeindex());
        MPP_CHECK(ReverseResult->pins(0).connects(0).id() == ReverseCursor->nodeindex());
        MPP_CHECK(ReverseResult->pins(0).i1().kind() == NodePin::Index::InParam);
        MPP_CHECK(ReverseResult->pins(0).i1().index() == 0);
        MPP_CHECK(ReverseResult->pins(0).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(ReverseResult->pins(0).connects(0).connect().index() == 0);
        MPP_CHECK(ReverseResult->pins(0).connects(0).connect2().kind() == NodePin::Index::OutParam);
        MPP_CHECK(ReverseResult->pins(0).connects(0).connect2().index() == 0);

        const std::filesystem::path NegatedSource = Temporary.GetPath() / L"negated cursor sample.cpp";
        const std::filesystem::path NegatedOutput = Temporary.GetPath() / L"negated cursor output.gia";
        WriteText(
            NegatedSource,
            "#include \"MiliastraPlusPlusAuthoring.h\"\n"
            "namespace Samples::Client { bool KeepWhenCursorInactive() { return !MiliastraPlusPlus::Authoring::IsCursorActive(); } }\n");
        const ProcessResult NegatedRun = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeCompileArguments(
                NegatedSource.filename().native(),
                NegatedOutput.filename().native(),
                L"Samples::Client::KeepWhenCursorInactive",
                L"93005",
                L"93006"));
        MPP_CHECK(NegatedRun.ExitCode == 0U);
        const Root NegatedRoot = DecodeArtifact(ReadBytes(NegatedOutput));
        const NodeGraph& NegatedGraph = NegatedRoot.graph().graph().inner().graph();
        MPP_CHECK(NegatedGraph.nodes_size() == 3);
        const GraphNode* NegatedQuery = nullptr;
        const GraphNode* NotNode = nullptr;
        const GraphNode* NegatedResult = nullptr;
        for (const GraphNode& Node : NegatedGraph.nodes())
        {
            if (Node.genericid().nodeid() == 200284)
            {
                NegatedQuery = &Node;
            }
            else if (Node.genericid().nodeid() == 200003)
            {
                NotNode = &Node;
            }
            else if (Node.genericid().nodeid() == 200000)
            {
                NegatedResult = &Node;
            }
        }
        MPP_CHECK(NegatedQuery != nullptr && NotNode != nullptr && NegatedResult != nullptr);
        MPP_CHECK(NegatedResult->nodeindex() == 1);
        MPP_CHECK(NegatedQuery->nodeindex() != NotNode->nodeindex());
        MPP_CHECK(NegatedQuery->nodeindex() != NegatedResult->nodeindex());
        MPP_CHECK(NotNode->pins(0).i1().kind() == NodePin::Index::InParam);
        MPP_CHECK(NotNode->pins(0).connects_size() == 1);
        MPP_CHECK(NotNode->pins(0).connects(0).id() == NegatedQuery->nodeindex());
        MPP_CHECK(NotNode->pins(0).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(NotNode->pins(0).connects(0).connect().index() == 0);
        MPP_CHECK(NotNode->pins(0).connects(0).connect2().kind() == NodePin::Index::OutParam);
        MPP_CHECK(NotNode->pins(0).connects(0).connect2().index() == 0);
        MPP_CHECK(NegatedResult->pins(0).connects_size() == 1);
        MPP_CHECK(NegatedResult->pins(0).connects(0).id() == NotNode->nodeindex());
        MPP_CHECK(NegatedResult->pins(0).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(NegatedResult->pins(0).connects(0).connect().index() == 0);
        MPP_CHECK(NegatedResult->pins(0).connects(0).connect2().kind() == NodePin::Index::OutParam);
        MPP_CHECK(NegatedResult->pins(0).connects(0).connect2().index() == 0);
    }

    void TestServerEntityCreatedSample(const std::filesystem::path& Executable, const std::filesystem::path& ServerSample)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path Source = Temporary.GetPath() / L"EntityCreated.cpp";
        std::filesystem::copy_file(ServerSample, Source);

        const ProcessResult Check = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"EntityCreated", L"Samples::Server::OnCreated",
                L"93101", L"93102", true));
        MPP_CHECK(Check.ExitCode == 0U);
        MPP_CHECK(Check.StandardOutput.find("Server Entity / Beyond checks passed") != std::string::npos);

        const std::filesystem::path Output = Temporary.GetPath() / L"entity-created.gia";
        const ProcessResult Compile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), Output.filename().native(),
                L"EntityCreated", L"Samples::Server::OnCreated", L"93101", L"93102"));
        MPP_CHECK(Compile.ExitCode == 0U);
        const Root RootValue = DecodeArtifact(ReadBytes(Output));
        const GraphUnit& Unit = RootValue.graph();
        MPP_CHECK(Unit.has_id());
        MPP_CHECK(Unit.id().type() == GraphUnit::Id::ServerGraph);
        MPP_CHECK(Unit.id().id() == 93101);
        MPP_CHECK(Unit.which() == GraphUnit::EntityNode);
        const NodeGraph& Graph = Unit.graph().inner().graph();
        MPP_CHECK(!Graph.has_entryslotindex());
        MPP_CHECK(!Graph.has_evaluationinterval());
        MPP_CHECK(Graph.nodes_size() == 5);
        MPP_CHECK(Graph.graphvalues_size() == 1);
        const ::GraphVariable& SpawnCount = Graph.graphvalues(0);
        MPP_CHECK(SpawnCount.name() == "SpawnCount");
        MPP_CHECK(SpawnCount.type() == VarType::Integer);
        MPP_CHECK(!SpawnCount.exposed());
        MPP_CHECK(SpawnCount.values().alreadysetval());
        MPP_CHECK(SpawnCount.values().bint().val() == 7);

        const GraphNode* EventNode = nullptr;
        const GraphNode* PrintNode = nullptr;
        const GraphNode* GetCountNode = nullptr;
        const GraphNode* AddCountNode = nullptr;
        const GraphNode* SetCountNode = nullptr;
        for (const GraphNode& Node : Graph.nodes())
        {
            if (Node.genericid().nodeid() == 71)
            {
                EventNode = &Node;
            }
            else if (Node.genericid().nodeid() == 1)
            {
                PrintNode = &Node;
            }
            else if (Node.genericid().nodeid() == 337)
            {
                GetCountNode = &Node;
            }
            else if (Node.genericid().nodeid() == 200)
            {
                AddCountNode = &Node;
            }
            else if (Node.genericid().nodeid() == 323)
            {
                SetCountNode = &Node;
            }
        }
        MPP_CHECK(EventNode != nullptr && PrintNode != nullptr && GetCountNode != nullptr &&
            AddCountNode != nullptr && SetCountNode != nullptr);
        MPP_CHECK(EventNode->concreteid().nodeid() == 71);
        MPP_CHECK(PrintNode->concreteid().nodeid() == 1);
        MPP_CHECK(GetCountNode->concreteid().nodeid() == 339);
        MPP_CHECK(AddCountNode->concreteid().nodeid() == 200);
        MPP_CHECK(SetCountNode->concreteid().nodeid() == 323);
        MPP_CHECK(EventNode->pins(0).i1().kind() == NodePin::Index::OutFlow);
        MPP_CHECK(EventNode->pins(0).i1().index() == 0);
        MPP_CHECK(EventNode->pins(1).i1().kind() == NodePin::Index::OutParam);
        MPP_CHECK(EventNode->pins(1).i1().index() == 0);
        MPP_CHECK(EventNode->pins(2).i1().kind() == NodePin::Index::OutParam);
        MPP_CHECK(EventNode->pins(2).i1().index() == 1);
        MPP_CHECK(EventNode->pins(0).connects_size() == 1);
        MPP_CHECK(EventNode->pins(0).connects(0).id() == SetCountNode->nodeindex());
        MPP_CHECK(EventNode->pins(0).connects(0).connect().kind() == NodePin::Index::InFlow);
        MPP_CHECK(EventNode->pins(0).connects(0).connect().index() == 0);
        MPP_CHECK(EventNode->pins(0).connects(0).connect2().kind() == NodePin::Index::InFlow);
        MPP_CHECK(EventNode->pins(0).connects(0).connect2().index() == 0);
        MPP_CHECK(PrintNode->pins(0).i1().kind() == NodePin::Index::InFlow);
        MPP_CHECK(PrintNode->pins(0).i1().index() == 0);
        MPP_CHECK(PrintNode->pins(2).i1().kind() == NodePin::Index::InParam);
        MPP_CHECK(PrintNode->pins(2).i1().index() == 0);
        MPP_CHECK(PrintNode->pins(2).type() == 6);
        MPP_CHECK(PrintNode->pins(2).value().class_() == VarBase::StringBase);
        constexpr std::string_view InitialMessage = "Miliastra++ entity-created handler ran";
        MPP_CHECK(PrintNode->pins(2).value().bstring().val() == InitialMessage);
        MPP_CHECK(SetCountNode->pins(1).connects_size() == 1);
        MPP_CHECK(SetCountNode->pins(1).connects(0).id() == PrintNode->nodeindex());
        MPP_CHECK(SetCountNode->pins(1).connects(0).connect().kind() == NodePin::Index::InFlow);
        MPP_CHECK(GetCountNode->pins(1).connects_size() == 0);
        MPP_CHECK(AddCountNode->pins(0).connects_size() == 1);
        MPP_CHECK(AddCountNode->pins(0).connects(0).id() == GetCountNode->nodeindex());
        MPP_CHECK(AddCountNode->pins(1).i1().kind() == NodePin::Index::InParam);
        MPP_CHECK(AddCountNode->pins(1).i1().index() == 1);
        MPP_CHECK(AddCountNode->pins(1).type() == VarType::Integer);
        MPP_CHECK(AddCountNode->pins(1).value().class_() == VarBase::ConcreteBase);
        MPP_CHECK(AddCountNode->pins(1).value().alreadysetval());
        MPP_CHECK(AddCountNode->pins(1).value().bconcretevalue().indexofconcrete() == 0);
        MPP_CHECK(AddCountNode->pins(1).value().bconcretevalue().value().itemtype().classbase() == VarBase::ItemType::Server);
        MPP_CHECK(AddCountNode->pins(1).value().bconcretevalue().value().itemtype().type_server().type() == VarType::Integer);
        MPP_CHECK(AddCountNode->pins(1).value().bconcretevalue().value().bint().val() == 1);
        MPP_CHECK(SetCountNode->pins(3).connects_size() == 1);
        MPP_CHECK(SetCountNode->pins(3).connects(0).id() == AddCountNode->nodeindex());
        MPP_CHECK(SetCountNode->pins(3).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(SetCountNode->pins(3).connects(0).connect().index() == 0);

        const std::filesystem::path GraphJsonOutput = Temporary.GetPath() / L"entity-created.graph.json";
        const ProcessResult GraphJsonCompile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), GraphJsonOutput.filename().native(),
                L"EntityCreated", L"Samples::Server::OnCreated", L"93101", L"93102", false, true));
        MPP_CHECK(GraphJsonCompile.ExitCode == 0U);
        const GraphIRJson::Json GraphJson = GraphIRJson::Json::parse(ReadText(GraphJsonOutput), nullptr, false);
        MPP_CHECK(GraphJson.is_object());
        MPP_CHECK(GraphJson.at("nodes").size() == 5U);
        MPP_CHECK(GraphJson.at("executionEntries").size() == 1U);

        std::string ChangedSource = ReadText(Source);
        const std::size_t MessagePosition = ChangedSource.find(InitialMessage);
        MPP_CHECK(MessagePosition != std::string::npos);
        ChangedSource.replace(MessagePosition, InitialMessage.size(), "changed Server action");
        WriteText(Source, ChangedSource);
        const std::filesystem::path ChangedOutput = Temporary.GetPath() / L"entity-created-changed.gia";
        const ProcessResult ChangedCompile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), ChangedOutput.filename().native(),
                L"EntityCreated", L"Samples::Server::OnCreated", L"93101", L"93102"));
        MPP_CHECK(ChangedCompile.ExitCode == 0U);
        const Root ChangedRoot = DecodeArtifact(ReadBytes(ChangedOutput));
        const GraphNode* ChangedPrintNode = nullptr;
        for (const GraphNode& Node : ChangedRoot.graph().graph().inner().graph().nodes())
        {
            if (Node.genericid().nodeid() == 1)
            {
                ChangedPrintNode = &Node;
            }
        }
        MPP_CHECK(ChangedPrintNode != nullptr);
        MPP_CHECK(ChangedPrintNode->pins(2).value().bstring().val() == "changed Server action");

        const ProcessResult UnknownEvent = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"EntityRemoved", L"Samples::Server::OnCreated",
                L"93101", L"93102", true));
        MPP_CHECK(UnknownEvent.ExitCode == 3U);
        MPP_CHECK(UnknownEvent.StandardError.find(
            "EntityCreated, MonitorSignal, and TimerTriggered bindings") != std::string::npos);
        MPP_CHECK(UnknownEvent.StandardError.find(PathToUtf8(Source)) != std::string::npos);

        const std::filesystem::path AmbiguousHandlerSource = Temporary.GetPath() / L"ambiguous Server handler.cpp";
        WriteText(AmbiguousHandlerSource,
            "namespace Samples::Server\n"
            "{\n"
            "    void OnAmbiguous() {}\n"
            "    void OnAmbiguous(int) {}\n"
            "}\n");
        const ProcessResult AmbiguousHandler = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(AmbiguousHandlerSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnAmbiguous", L"93103", L"93104", true));
        MPP_CHECK(AmbiguousHandler.ExitCode == 3U);
        MPP_CHECK(AmbiguousHandler.StandardError.find("ambiguous Server handler.cpp:3:") != std::string::npos);
        MPP_CHECK(AmbiguousHandler.StandardError.find("binding is ambiguous") != std::string::npos);

        const std::filesystem::path UnsupportedHandlerSource = Temporary.GetPath() / L"unsupported Server handler.cpp";
        WriteText(UnsupportedHandlerSource,
            "namespace Samples::Server\n"
            "{\n"
            "    void OnUnsupported()\n"
            "    {\n"
            "        MiliastraPlusPlus::Authoring::PrintString(static_cast<const char*>(\"runtime text is unsupported\"));\n"
            "    }\n"
            "}\n");
        const ProcessResult UnsupportedHandler = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(UnsupportedHandlerSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnUnsupported", L"93105", L"93106", true));
        MPP_CHECK(UnsupportedHandler.ExitCode == 3U);
        MPP_CHECK(UnsupportedHandler.StandardError.find("unsupported Server handler.cpp:5:") != std::string::npos);
        MPP_CHECK(UnsupportedHandler.StandardError.find("PrintString requires a string literal") != std::string::npos);

        const std::filesystem::path AutomaticLocalSource = Temporary.GetPath() / L"automatic local Server handler.cpp";
        WriteText(AutomaticLocalSource,
            "namespace Samples::Server\n"
            "{\n"
            "    void OnAutomaticLocal()\n"
            "    {\n"
            "        int Count = 7;\n"
            "        ++Count;\n"
            "    }\n"
            "}\n");
        const ProcessResult UnsupportedAutomaticLocal = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(AutomaticLocalSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnAutomaticLocal", L"93107", L"93108", true));
        MPP_CHECK(UnsupportedAutomaticLocal.ExitCode == 3U);
        MPP_CHECK(UnsupportedAutomaticLocal.StandardError.find("automatic local Server handler.cpp:6:") != std::string::npos);
        MPP_CHECK(UnsupportedAutomaticLocal.StandardError.find("initialized local integer operations") != std::string::npos);
    }

    void TestServerLocalIntegerState(const std::filesystem::path& Executable)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path Source = Temporary.GetPath() / L"local integer state.cpp";
        WriteText(Source,
            "#include <MiliastraPlusPlusAuthoring.h>\n"
            "namespace Samples::Server\n"
            "{\n"
            "    void OnCounterUpdated()\n"
            "    {\n"
            "        int Count = MiliastraPlusPlus::Authoring::ReadPersistentInteger(\"SpawnCount\", 7);\n"
            "        int Previous = Count;\n"
            "        Count = Count + 1;\n"
            "        MiliastraPlusPlus::Authoring::WritePersistentInteger(\"SpawnCount\", Count);\n"
            "        if (Previous > 8)\n"
            "        {\n"
            "            MiliastraPlusPlus::Authoring::PrintString(\"Counter is above eight\");\n"
            "        }\n"
            "        else\n"
            "        {\n"
            "            MiliastraPlusPlus::Authoring::PrintString(\"Counter is eight or below\");\n"
            "        }\n"
            "    }\n"
            "}\n");

        const ProcessResult Check = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnCounterUpdated", L"93121", L"93122", true));
        MPP_CHECK(Check.ExitCode == 0U);

        const std::filesystem::path Output = Temporary.GetPath() / L"local integer state.gia";
        const ProcessResult Compile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), Output.filename().native(), L"EntityCreated",
                L"Samples::Server::OnCounterUpdated", L"93121", L"93122"));
        MPP_CHECK(Compile.ExitCode == 0U);

        const Root Decoded = DecodeArtifact(ReadBytes(Output));
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        MPP_CHECK(Graph.graphvalues_size() == 1);
        MPP_CHECK(Graph.graphvalues(0).name() == "SpawnCount");
        MPP_CHECK(Graph.graphvalues(0).values().alreadysetval());
        MPP_CHECK(Graph.graphvalues(0).values().bint().val() == 7);
        const GraphNode* PersistentRead = nullptr;
        const GraphNode* Addition = nullptr;
        const GraphNode* PersistentWrite = nullptr;
        const GraphNode* Comparison = nullptr;
        const GraphNode* AbovePrint = nullptr;
        const GraphNode* BelowPrint = nullptr;
        for (const GraphNode& Node : Graph.nodes())
        {
            switch (Node.genericid().nodeid())
            {
            case 337:
                PersistentRead = &Node;
                break;
            case 200:
                Addition = &Node;
                break;
            case 323:
                PersistentWrite = &Node;
                break;
            case 232:
                Comparison = &Node;
                break;
            case 1:
                if (Node.pins(2).value().bstring().val() == "Counter is above eight") AbovePrint = &Node;
                if (Node.pins(2).value().bstring().val() == "Counter is eight or below") BelowPrint = &Node;
                break;
            default:
                break;
            }
        }
        MPP_CHECK(PersistentRead != nullptr && Addition != nullptr && PersistentWrite != nullptr &&
            Comparison != nullptr && AbovePrint != nullptr && BelowPrint != nullptr);
        MPP_CHECK(Addition->pins(0).connects_size() == 1);
        MPP_CHECK(Addition->pins(0).connects(0).id() == PersistentRead->nodeindex());
        MPP_CHECK(Addition->pins(0).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(Addition->pins(1).value().bconcretevalue().value().bint().val() == 1);
        MPP_CHECK(PersistentWrite->pins(3).connects_size() == 1);
        MPP_CHECK(PersistentWrite->pins(3).connects(0).id() == Addition->nodeindex());
        MPP_CHECK(PersistentWrite->pins(3).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(Comparison->pins(0).connects_size() == 1);
        MPP_CHECK(Comparison->pins(0).connects(0).id() == PersistentRead->nodeindex());

        const std::filesystem::path ShadowSource = Temporary.GetPath() / L"shadowed locals.cpp";
        WriteText(ShadowSource,
            "#include <MiliastraPlusPlusAuthoring.h>\n"
            "namespace Samples::Server\n"
            "{\n"
            "    void OnShadowedLocals()\n"
            "    {\n"
            "        int Count = 1;\n"
            "        {\n"
            "            int Count = 2;\n"
            "            Count += 3;\n"
            "        }\n"
            "        Count += 4;\n"
            "        MiliastraPlusPlus::Authoring::PrintString(\"shadowed locals completed\");\n"
            "    }\n"
            "}\n");
        const std::filesystem::path ShadowOutput = Temporary.GetPath() / L"shadowed locals.gia";
        const ProcessResult ShadowCompile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(ShadowSource.filename().native(), ShadowOutput.filename().native(),
                L"EntityCreated", L"Samples::Server::OnShadowedLocals", L"93127", L"93128"));
        MPP_CHECK(ShadowCompile.ExitCode == 0U);
        const Root ShadowDecoded = DecodeArtifact(ReadBytes(ShadowOutput));
        const NodeGraph& ShadowGraph = ShadowDecoded.graph().graph().inner().graph();
        std::size_t AdditionCount = 0U;
        bool SawInnerUpdate = false;
        bool SawOuterUpdate = false;
        for (const GraphNode& Node : ShadowGraph.nodes())
        {
            if (Node.genericid().nodeid() != 200)
            {
                continue;
            }
            ++AdditionCount;
            if (Node.pins(0).value().bconcretevalue().value().bint().val() == 2 &&
                Node.pins(1).value().bconcretevalue().value().bint().val() == 3)
            {
                SawInnerUpdate = true;
            }
            if (Node.pins(0).value().bconcretevalue().value().bint().val() == 1 &&
                Node.pins(1).value().bconcretevalue().value().bint().val() == 4)
            {
                SawOuterUpdate = true;
            }
        }
        MPP_CHECK(AdditionCount == 2U && SawInnerUpdate && SawOuterUpdate);

        const std::filesystem::path UninitializedSource = Temporary.GetPath() / L"uninitialized local.cpp";
        WriteText(UninitializedSource,
            "namespace Samples::Server { void OnUninitialized() { int Count; } }\n");
        const ProcessResult Uninitialized = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(UninitializedSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnUninitialized", L"93123", L"93124", true));
        MPP_CHECK(Uninitialized.ExitCode == 3U);
        MPP_CHECK(Uninitialized.StandardError.find("must be initialized automatic signed int variables") != std::string::npos);

        const std::filesystem::path UnsupportedSource = Temporary.GetPath() / L"unsupported local assignment.cpp";
        WriteText(UnsupportedSource,
            "namespace Samples::Server { void OnUnsupportedAssignment() { int Count = 1; Count = 4; } }\n");
        const ProcessResult Unsupported = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(UnsupportedSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnUnsupportedAssignment", L"93125", L"93126", true));
        MPP_CHECK(Unsupported.ExitCode == 3U);
        MPP_CHECK(Unsupported.StandardError.find("local += signedIntLiteral") != std::string::npos);
    }

    void TestServerBranchReturns(const std::filesystem::path& Executable)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path Source = Temporary.GetPath() / L"branch return.cpp";
        WriteText(Source,
            "#include <MiliastraPlusPlusAuthoring.h>\n"
            "namespace Samples::Server {\n"
            "    void OnBranchReturn() {\n"
            "        int Count = 2;\n"
            "        if (Count > 0) { return; }\n"
            "        else { MiliastraPlusPlus::Authoring::PrintString(\"surviving arm\"); }\n"
            "        MiliastraPlusPlus::Authoring::PrintString(\"joined continuation\");\n"
            "    }\n"
            "}\n");
        const std::filesystem::path Output = Temporary.GetPath() / L"branch return.gia";
        const ProcessResult Check = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnBranchReturn", L"93131", L"93132", true));
        MPP_CHECK(Check.ExitCode == 0U);
        const auto Arguments = MakeServerCompileArguments(Source.filename().native(), Output.filename().native(),
            L"EntityCreated", L"Samples::Server::OnBranchReturn", L"93131", L"93132");
        const ProcessResult Compile = RunCompiler(Executable, Temporary.GetPath(), Arguments);
        MPP_CHECK(Compile.ExitCode == 0U);
        const Root Decoded = DecodeArtifact(ReadBytes(Output));
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        const GraphNode* Branch = nullptr;
        const GraphNode* SurvivingPrint = nullptr;
        const GraphNode* ContinuationPrint = nullptr;
        for (const GraphNode& Node : Graph.nodes())
        {
            if (Node.genericid().nodeid() == 2) Branch = &Node;
            if (Node.genericid().nodeid() == 1 && Node.pins_size() > 2)
            {
                if (Node.pins(2).value().bstring().val() == "surviving arm") SurvivingPrint = &Node;
                if (Node.pins(2).value().bstring().val() == "joined continuation") ContinuationPrint = &Node;
            }
        }
        MPP_CHECK(Branch != nullptr && SurvivingPrint != nullptr && ContinuationPrint != nullptr);
        MPP_CHECK(Branch->pins_size() == 4);
        MPP_CHECK(Branch->pins(1).i1().kind() == NodePin::Index::OutFlow);
        MPP_CHECK(Branch->pins(1).connects_size() == 0);
        MPP_CHECK(Branch->pins(2).i1().kind() == NodePin::Index::OutFlow);
        MPP_CHECK(Branch->pins(2).connects_size() == 1);
        MPP_CHECK(Branch->pins(2).connects(0).id() == SurvivingPrint->nodeindex());
        MPP_CHECK(SurvivingPrint->pins(1).connects_size() == 1);
        MPP_CHECK(SurvivingPrint->pins(1).connects(0).id() == ContinuationPrint->nodeindex());

        const std::filesystem::path HandlerReturnSource = Temporary.GetPath() / L"handler return.cpp";
        WriteText(HandlerReturnSource,
            "#include <MiliastraPlusPlusAuthoring.h>\n"
            "namespace Samples::Server { void OnHandlerReturn() {\n"
            "    MiliastraPlusPlus::Authoring::PrintString(\"before return\");\n"
            "    return;\n"
            "} }\n");
        const ProcessResult HandlerReturnCheck = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeServerCompileArguments(HandlerReturnSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnHandlerReturn", L"93137", L"93138", true));
        MPP_CHECK(HandlerReturnCheck.ExitCode == 0U);
        const std::filesystem::path HandlerReturnOutput = Temporary.GetPath() / L"handler return.gia";
        const ProcessResult HandlerReturnCompile = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeServerCompileArguments(HandlerReturnSource.filename().native(), HandlerReturnOutput.filename().native(),
                L"EntityCreated", L"Samples::Server::OnHandlerReturn", L"93137", L"93138"));
        MPP_CHECK(HandlerReturnCompile.ExitCode == 0U);
        const Root HandlerReturnDecoded = DecodeArtifact(ReadBytes(HandlerReturnOutput));
        const NodeGraph& HandlerReturnGraph = HandlerReturnDecoded.graph().graph().inner().graph();
        const GraphNode* HandlerReturnPrint = nullptr;
        for (const GraphNode& Node : HandlerReturnGraph.nodes())
        {
            if (Node.genericid().nodeid() == 1) HandlerReturnPrint = &Node;
        }
        MPP_CHECK(HandlerReturnPrint != nullptr && HandlerReturnPrint->pins(1).connects_size() == 0);

        const std::filesystem::path BothReturnSource = Temporary.GetPath() / L"both return.cpp";
        WriteText(BothReturnSource,
            "namespace Samples::Server { void OnBothReturn() {\n"
            "    int Count = 1;\n"
            "    if (Count > 0) { return; } else { return; }\n"
            "} }\n");
        const std::filesystem::path BothReturnOutput = Temporary.GetPath() / L"both return.gia";
        const ProcessResult BothReturnCompile = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeServerCompileArguments(BothReturnSource.filename().native(), BothReturnOutput.filename().native(),
                L"EntityCreated", L"Samples::Server::OnBothReturn", L"93133", L"93134"));
        MPP_CHECK(BothReturnCompile.ExitCode == 0U);
        const Root BothReturnDecoded = DecodeArtifact(ReadBytes(BothReturnOutput));
        const NodeGraph& BothReturnGraph = BothReturnDecoded.graph().graph().inner().graph();
        const GraphNode* BothReturnBranch = nullptr;
        std::size_t PrintCount = 0U;
        for (const GraphNode& Node : BothReturnGraph.nodes())
        {
            if (Node.genericid().nodeid() == 2) BothReturnBranch = &Node;
            PrintCount += Node.genericid().nodeid() == 1 ? 1U : 0U;
        }
        MPP_CHECK(BothReturnBranch != nullptr && PrintCount == 0U);
        MPP_CHECK(BothReturnBranch->pins(1).connects_size() == 0);
        MPP_CHECK(BothReturnBranch->pins(2).connects_size() == 0);

        const std::filesystem::path UnreachableSource = Temporary.GetPath() / L"unreachable after return.cpp";
        WriteText(UnreachableSource,
            "namespace Samples::Server { void OnUnreachable() {\n"
            "    int Count = 1;\n"
            "    if (Count > 0) { return; } else { return; }\n"
            "    MiliastraPlusPlus::Authoring::PrintString(\"unreachable\");\n"
            "} }\n");
        const ProcessResult Unreachable = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeServerCompileArguments(UnreachableSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnUnreachable", L"93135", L"93136", true));
        MPP_CHECK(Unreachable.ExitCode == 3U);
        MPP_CHECK(Unreachable.StandardError.find("unreachable when both arms return") != std::string::npos);
    }

    void TestServerPersistentIntegerBranchSample(
        const std::filesystem::path& Executable,
        const std::filesystem::path& BranchSample)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path Source = Temporary.GetPath() / L"PersistentCounterBranch.cpp";
        std::filesystem::copy_file(BranchSample, Source);

        const ProcessResult Check = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnCounterChecked", L"93111", L"93112", true));
        MPP_CHECK(Check.ExitCode == 0U);
        MPP_CHECK(Check.StandardOutput.find("Server Entity / Beyond checks passed") != std::string::npos);

        const std::filesystem::path Output = Temporary.GetPath() / L"counter-branch.gia";
        const ProcessResult Compile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), Output.filename().native(), L"EntityCreated",
                L"Samples::Server::OnCounterChecked", L"93111", L"93112"));
        MPP_CHECK(Compile.ExitCode == 0U);
        const Root Decoded = DecodeArtifact(ReadBytes(Output));
        MPP_CHECK(Decoded.graph().id().type() == GraphUnit::Id::ServerGraph);
        MPP_CHECK(Decoded.graph().which() == GraphUnit::EntityNode);
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        MPP_CHECK(Graph.nodes_size() == 9);
        MPP_CHECK(Graph.graphvalues_size() == 1);
        MPP_CHECK(Graph.graphvalues(0).name() == "SpawnCount");
        MPP_CHECK(Graph.graphvalues(0).values().alreadysetval());
        MPP_CHECK(Graph.graphvalues(0).values().bint().val() == 7);

        const GraphNode* EventNode = nullptr;
        const GraphNode* GetCountNode = nullptr;
        const GraphNode* GreaterThanNode = nullptr;
        const GraphNode* BranchNode = nullptr;
        const GraphNode* AbovePrintNode = nullptr;
        const GraphNode* BelowPrintNode = nullptr;
        const GraphNode* ContinuationPrintNode = nullptr;
        for (const GraphNode& Node : Graph.nodes())
        {
            if (Node.genericid().nodeid() == 71) EventNode = &Node;
            else if (Node.genericid().nodeid() == 337) GetCountNode = &Node;
            else if (Node.genericid().nodeid() == 232) GreaterThanNode = &Node;
            else if (Node.genericid().nodeid() == 2) BranchNode = &Node;
            else if (Node.genericid().nodeid() == 1 && Node.pins_size() == 3)
            {
                const std::string& Text = Node.pins(2).value().bstring().val();
                if (Text == "SpawnCount is above eight") AbovePrintNode = &Node;
                if (Text == "SpawnCount is eight or below") BelowPrintNode = &Node;
                if (Text == "Counter check completed") ContinuationPrintNode = &Node;
            }
        }
        MPP_CHECK(EventNode != nullptr && GetCountNode != nullptr && GreaterThanNode != nullptr &&
            BranchNode != nullptr && AbovePrintNode != nullptr && BelowPrintNode != nullptr && ContinuationPrintNode != nullptr);
        MPP_CHECK(EventNode->pins(0).connects_size() == 1);
        const GraphNode* SetCountNode = nullptr;
        const GraphNode* AddCountNode = nullptr;
        for (const GraphNode& Node : Graph.nodes())
        {
            if (Node.genericid().nodeid() == 323) SetCountNode = &Node;
            else if (Node.genericid().nodeid() == 200) AddCountNode = &Node;
        }
        MPP_CHECK(SetCountNode != nullptr && AddCountNode != nullptr);
        MPP_CHECK(EventNode->pins(0).connects(0).id() == SetCountNode->nodeindex());
        MPP_CHECK(SetCountNode->pins(1).connects_size() == 1);
        MPP_CHECK(SetCountNode->pins(1).connects(0).id() == BranchNode->nodeindex());
        MPP_CHECK(SetCountNode->pins(3).connects_size() == 1);
        MPP_CHECK(SetCountNode->pins(3).connects(0).id() == AddCountNode->nodeindex());
        MPP_CHECK(AddCountNode->pins(1).value().bconcretevalue().value().bint().val() == 1);
        MPP_CHECK(BranchNode->pins_size() == 4);
        MPP_CHECK(BranchNode->pins(1).i1().kind() == NodePin::Index::OutFlow);
        MPP_CHECK(BranchNode->pins(1).i1().index() == 0);
        MPP_CHECK(BranchNode->pins(1).connects_size() == 1);
        MPP_CHECK(BranchNode->pins(1).connects(0).id() == AbovePrintNode->nodeindex());
        MPP_CHECK(BranchNode->pins(2).i1().kind() == NodePin::Index::OutFlow);
        MPP_CHECK(BranchNode->pins(2).i1().index() == 1);
        MPP_CHECK(BranchNode->pins(2).connects_size() == 1);
        MPP_CHECK(BranchNode->pins(2).connects(0).id() == BelowPrintNode->nodeindex());
        MPP_CHECK(AbovePrintNode->pins(1).connects_size() == 1);
        MPP_CHECK(AbovePrintNode->pins(1).connects(0).id() == ContinuationPrintNode->nodeindex());
        MPP_CHECK(AbovePrintNode->pins(1).connects(0).connect().kind() == NodePin::Index::InFlow);
        MPP_CHECK(AbovePrintNode->pins(1).connects(0).connect().index() == 0);
        MPP_CHECK(BelowPrintNode->pins(1).connects_size() == 1);
        MPP_CHECK(BelowPrintNode->pins(1).connects(0).id() == ContinuationPrintNode->nodeindex());
        MPP_CHECK(BelowPrintNode->pins(1).connects(0).connect().kind() == NodePin::Index::InFlow);
        MPP_CHECK(BelowPrintNode->pins(1).connects(0).connect().index() == 0);
        MPP_CHECK(BranchNode->pins(3).i1().kind() == NodePin::Index::InParam);
        MPP_CHECK(BranchNode->pins(3).i1().index() == 0);
        MPP_CHECK(BranchNode->pins(3).connects_size() == 1);
        MPP_CHECK(BranchNode->pins(3).connects(0).id() == GreaterThanNode->nodeindex());
        MPP_CHECK(BranchNode->pins(3).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(BranchNode->pins(3).connects(0).connect().index() == 0);
        MPP_CHECK(GreaterThanNode->pins(0).connects_size() == 1);
        MPP_CHECK(GreaterThanNode->pins(0).connects(0).id() == GetCountNode->nodeindex());
        MPP_CHECK(GreaterThanNode->pins(1).value().bconcretevalue().value().bint().val() == 8);
        MPP_CHECK(GreaterThanNode->pins(2).i1().kind() == NodePin::Index::OutParam);
        MPP_CHECK(GreaterThanNode->pins(2).type() == 4);

        const std::filesystem::path CustomIncrementSource = Temporary.GetPath() / L"custom increment.cpp";
        WriteText(CustomIncrementSource,
            "namespace Samples::Server { void OnCustomIncrement() {\n"
            "  MiliastraPlusPlus::Authoring::IncrementPersistentInteger(\"SpawnCount\", 2, 5);\n"
            "} }\n");
        const std::filesystem::path CustomIncrementOutput = Temporary.GetPath() / L"custom-increment.gia";
        const ProcessResult CustomIncrement = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(CustomIncrementSource.filename().native(), CustomIncrementOutput.filename().native(),
                L"EntityCreated", L"Samples::Server::OnCustomIncrement", L"93121", L"93122"));
        MPP_CHECK(CustomIncrement.ExitCode == 0U);
        const Root CustomIncrementDecoded = DecodeArtifact(ReadBytes(CustomIncrementOutput));
        const NodeGraph& CustomIncrementGraph = CustomIncrementDecoded.graph().graph().inner().graph();
        MPP_CHECK(CustomIncrementGraph.graphvalues_size() == 1);
        MPP_CHECK(CustomIncrementGraph.graphvalues(0).name() == "SpawnCount");
        MPP_CHECK(CustomIncrementGraph.graphvalues(0).values().bint().val() == 2);
        const GraphNode* CustomAddition = nullptr;
        for (const GraphNode& Node : CustomIncrementGraph.nodes())
        {
            if (Node.genericid().nodeid() == 200)
            {
                CustomAddition = &Node;
                break;
            }
        }
        MPP_CHECK(CustomAddition != nullptr);
        MPP_CHECK(CustomAddition->pins(1).value().bconcretevalue().value().bint().val() == 5);

        const std::filesystem::path UnsupportedSource = Temporary.GetPath() / L"unsupported branch.cpp";
        WriteText(UnsupportedSource,
            "namespace Samples::Server { void OnUnsupportedBranch() {\n"
            "  if (MiliastraPlusPlus::Authoring::ReadPersistentInteger(\"SpawnCount\", 7) >= 7) {\n"
            "    MiliastraPlusPlus::Authoring::PrintString(\"above\");\n"
            "  } else { MiliastraPlusPlus::Authoring::PrintString(\"below\"); }\n"
            "} }\n");
        const ProcessResult Unsupported = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(UnsupportedSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnUnsupportedBranch", L"93113", L"93114", true));
        MPP_CHECK(Unsupported.ExitCode == 3U);
        MPP_CHECK(Unsupported.StandardError.find("requires an initialized local or ReadPersistentInteger") != std::string::npos);
        MPP_CHECK(Unsupported.StandardError.find("unsupported branch.cpp:2:") != std::string::npos);
    }

    void TestServerMonitorSignalSample(
        const std::filesystem::path& Executable,
        const std::filesystem::path& SignalSample)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path Source = Temporary.GetPath() / L"SignalReceiver.cpp";
        std::filesystem::copy_file(SignalSample, Source);

        const ProcessResult Check = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"MonitorSignal",
                L"Samples::Server::OnWaveStartSignal", L"93131", L"93132", true, false, L"WaveStart"));
        MPP_CHECK(Check.ExitCode == 0U);
        MPP_CHECK(Check.StandardOutput.find("Server Entity / Beyond checks passed") != std::string::npos);

        const std::filesystem::path Output = Temporary.GetPath() / L"signal-receiver.gia";
        const ProcessResult Compile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), Output.filename().native(), L"MonitorSignal",
                L"Samples::Server::OnWaveStartSignal", L"93131", L"93132", false, false, L"WaveStart"));
        MPP_CHECK(Compile.ExitCode == 0U);
        const Root Decoded = DecodeArtifact(ReadBytes(Output));
        MPP_CHECK(Decoded.graph().id().type() == GraphUnit::Id::ServerGraph);
        MPP_CHECK(Decoded.graph().which() == GraphUnit::EntityNode);
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        MPP_CHECK(Graph.nodes_size() == 2);
        MPP_CHECK(Decoded.accessories_size() == 4);
        MPP_CHECK(Decoded.graph().relatedids_size() == 1);
        MPP_CHECK(Decoded.graph().relatedids(0).class_() == GraphUnit::Id::AffiliatedNode);
        MPP_CHECK(Decoded.graph().relatedids(0).id() == 1610612738);

        const GraphNode* SignalNode = nullptr;
        const GraphNode* PrintNode = nullptr;
        for (const GraphNode& Node : Graph.nodes())
        {
            if (Node.genericid().kind() == NodeGraph::Id::SysGraph && Node.genericid().nodeid() == 1610612738) SignalNode = &Node;
            else if (Node.genericid().nodeid() == 1) PrintNode = &Node;
        }
        MPP_CHECK(SignalNode != nullptr && PrintNode != nullptr);
        MPP_CHECK(SignalNode->concreteid().kind() == NodeGraph::Id::SysGraph);
        MPP_CHECK(SignalNode->concreteid().nodeid() == 1610612738);
        MPP_CHECK(SignalNode->has_signalversion() && SignalNode->signalversion() == 1);
        MPP_CHECK(SignalNode->pins_size() == 2);
        const NodePin* SignalNamePin = nullptr;
        const NodePin* EventFlowPin = nullptr;
        for (const NodePin& Pin : SignalNode->pins())
        {
            if (Pin.i1().kind() == NodePin::Index::ClientExecNode) SignalNamePin = &Pin;
            if (Pin.i1().kind() == NodePin::Index::OutFlow) EventFlowPin = &Pin;
        }
        MPP_CHECK(SignalNamePin != nullptr && EventFlowPin != nullptr);
        MPP_CHECK(SignalNamePin->has_compositepinindex() && SignalNamePin->compositepinindex() == 5);
        MPP_CHECK(SignalNamePin->clientexecnode().kind() == NodePin::Index::ClientSignal);
        MPP_CHECK(SignalNamePin->clientexecnode().index() == 1);
        MPP_CHECK(EventFlowPin->has_compositepinindex() && EventFlowPin->compositepinindex() == 4);
        MPP_CHECK(SignalNamePin->value().bstring().val() == "WaveStart");
        MPP_CHECK(EventFlowPin->connects_size() == 1);
        MPP_CHECK(EventFlowPin->connects(0).id() == PrintNode->nodeindex());
        MPP_CHECK(PrintNode->pins(2).value().bstring().val() == "Wave start signal received");

        const ProcessResult MissingName = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"MonitorSignal",
                L"Samples::Server::OnWaveStartSignal", L"93131", L"93132", true));
        MPP_CHECK(MissingName.ExitCode == 2U);
    }

    void TestServerRepeatingTimerSample(
        const std::filesystem::path& Executable,
        const std::filesystem::path& TimerSample)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path Source = Temporary.GetPath() / L"RepeatingTimer.cpp";
        std::filesystem::copy_file(TimerSample, Source);

        const ProcessResult StartCheck = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnWaveStart", L"93141", L"93142", true));
        MPP_CHECK(StartCheck.ExitCode == 0U);

        const std::filesystem::path StartOutput = Temporary.GetPath() / L"timer-start.gia";
        const ProcessResult StartCompile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), StartOutput.filename().native(), L"EntityCreated",
                L"Samples::Server::OnWaveStart", L"93141", L"93142"));
        MPP_CHECK(StartCompile.ExitCode == 0U);
        const Root StartDecoded = DecodeArtifact(ReadBytes(StartOutput));
        const NodeGraph& StartGraph = StartDecoded.graph().graph().inner().graph();
        MPP_CHECK(StartGraph.nodes_size() == 3);
        MPP_CHECK(StartGraph.graphvalues_size() == 1);
        MPP_CHECK(StartGraph.graphvalues(0).name() == "WaveSpawnSequence");
        MPP_CHECK(StartGraph.graphvalues(0).type() == VarType::FloatList);
        MPP_CHECK(StartGraph.graphvalues(0).exposed() == false);

        const GraphNode* EntityCreated = nullptr;
        const GraphNode* StartTimer = nullptr;
        const GraphNode* GetSequence = nullptr;
        for (const GraphNode& Node : StartGraph.nodes())
        {
            if (Node.genericid().nodeid() == 71) EntityCreated = &Node;
            else if (Node.genericid().nodeid() == 79) StartTimer = &Node;
            else if (Node.genericid().nodeid() == 337) GetSequence = &Node;
        }
        MPP_CHECK(EntityCreated != nullptr && StartTimer != nullptr && GetSequence != nullptr);
        MPP_CHECK(StartTimer->concreteid().nodeid() == 79);
        MPP_CHECK(GetSequence->concreteid().nodeid() == 346);
        const NodePin* StartTimerFlow = nullptr;
        const NodePin* TimerNamePin = nullptr;
        const NodePin* TimerLoopPin = nullptr;
        const NodePin* TimerSequencePin = nullptr;
        for (const NodePin& Pin : StartTimer->pins())
        {
            if (Pin.i1().kind() == NodePin::Index::InFlow) StartTimerFlow = &Pin;
            if (Pin.i1().kind() == NodePin::Index::InParam && Pin.i1().index() == 1) TimerNamePin = &Pin;
            if (Pin.i1().kind() == NodePin::Index::InParam && Pin.i1().index() == 2) TimerLoopPin = &Pin;
            if (Pin.i1().kind() == NodePin::Index::InParam && Pin.i1().index() == 3) TimerSequencePin = &Pin;
        }
        MPP_CHECK(StartTimerFlow != nullptr && TimerNamePin != nullptr && TimerLoopPin != nullptr && TimerSequencePin != nullptr);
        MPP_CHECK(TimerNamePin->value().bstring().val() == "WaveSpawn");
        MPP_CHECK(TimerLoopPin->value().benum().val() == 1);
        MPP_CHECK(TimerSequencePin->connects_size() == 1);
        MPP_CHECK(TimerSequencePin->connects(0).id() == GetSequence->nodeindex());
        const NodePin* CreatedFlow = nullptr;
        for (const NodePin& Pin : EntityCreated->pins())
        {
            if (Pin.i1().kind() == NodePin::Index::OutFlow) CreatedFlow = &Pin;
        }
        MPP_CHECK(CreatedFlow != nullptr && CreatedFlow->connects_size() == 1);
        MPP_CHECK(CreatedFlow->connects(0).id() == StartTimer->nodeindex());

        const std::filesystem::path TickOutput = Temporary.GetPath() / L"timer-tick.gia";
        const ProcessResult TickCompile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), TickOutput.filename().native(), L"TimerTriggered",
                L"Samples::Server::OnWaveTick", L"93143", L"93144"));
        MPP_CHECK(TickCompile.ExitCode == 0U);
        const Root TickDecoded = DecodeArtifact(ReadBytes(TickOutput));
        const NodeGraph& TickGraph = TickDecoded.graph().graph().inner().graph();
        MPP_CHECK(TickGraph.nodes_size() == 2);
        const GraphNode* TimerEvent = nullptr;
        const GraphNode* TickPrint = nullptr;
        for (const GraphNode& Node : TickGraph.nodes())
        {
            if (Node.genericid().nodeid() == 83) TimerEvent = &Node;
            else if (Node.genericid().nodeid() == 1) TickPrint = &Node;
        }
        MPP_CHECK(TimerEvent != nullptr && TickPrint != nullptr);
        MPP_CHECK(TimerEvent->concreteid().nodeid() == 83);
        MPP_CHECK(TickPrint->pins(2).value().bstring().val() == "Wave timer tick");
        const NodePin* TimerEventFlow = nullptr;
        for (const NodePin& Pin : TimerEvent->pins())
        {
            if (Pin.i1().kind() == NodePin::Index::OutFlow) TimerEventFlow = &Pin;
        }
        MPP_CHECK(TimerEventFlow != nullptr && TimerEventFlow->connects_size() == 1);
        MPP_CHECK(TimerEventFlow->connects(0).id() == TickPrint->nodeindex());
    }

    void TestProjectChaosWaveSample(
        const std::filesystem::path& Executable,
        const std::filesystem::path& WaveSample)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path Source = Temporary.GetPath() / L"ProjectChaosWave.cpp";
        std::filesystem::copy_file(WaveSample, Source);

        const ProcessResult StartCheck = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"MonitorSignal",
                L"Samples::Server::OnWaveStartSignal", L"93201", L"93202", true, false, L"ChaosWaveStart"));
        MPP_CHECK(StartCheck.ExitCode == 0U);
        const ProcessResult TickCheck = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), {}, L"TimerTriggered",
                L"Samples::Server::OnWaveTick", L"93203", L"93204", true));
        MPP_CHECK(TickCheck.ExitCode == 0U);

        const std::filesystem::path StartOutput = Temporary.GetPath() / L"ProjectChaosWaveStart.gia";
        const ProcessResult StartCompile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), StartOutput.filename().native(), L"MonitorSignal",
                L"Samples::Server::OnWaveStartSignal", L"93201", L"93202", false, false, L"ChaosWaveStart"));
        MPP_CHECK(StartCompile.ExitCode == 0U);
        const Root StartDecoded = DecodeArtifact(ReadBytes(StartOutput));
        const NodeGraph& StartGraph = StartDecoded.graph().graph().inner().graph();
        MPP_CHECK(StartGraph.nodes_size() == 3);
        MPP_CHECK(StartGraph.graphvalues_size() == 1);
        MPP_CHECK(StartGraph.graphvalues(0).name() == "ChaosWaveSequence");
        MPP_CHECK(StartGraph.graphvalues(0).type() == VarType::FloatList);
        const GraphNode* StartSignal = nullptr;
        const GraphNode* StartTimer = nullptr;
        for (const GraphNode& Node : StartGraph.nodes())
        {
            if (Node.genericid().kind() == NodeGraph::Id::SysGraph && Node.genericid().nodeid() == 1610612738) StartSignal = &Node;
            else if (Node.genericid().nodeid() == 79) StartTimer = &Node;
        }
        MPP_CHECK(StartDecoded.accessories_size() == 4);
        MPP_CHECK(StartDecoded.graph().relatedids_size() == 1);
        MPP_CHECK(StartDecoded.graph().relatedids(0).id() == 1610612738);
        MPP_CHECK(StartSignal != nullptr && StartTimer != nullptr);
        const NodePin* SignalName = nullptr;
        const NodePin* SignalFlow = nullptr;
        for (const NodePin& Pin : StartSignal->pins())
        {
            if (Pin.i1().kind() == NodePin::Index::ClientExecNode) SignalName = &Pin;
            if (Pin.i1().kind() == NodePin::Index::OutFlow) SignalFlow = &Pin;
        }
        MPP_CHECK(SignalName != nullptr && SignalName->value().alreadysetval());
        MPP_CHECK(SignalName->value().class_() == VarBase::StringBase);
        MPP_CHECK(SignalName->has_compositepinindex() && SignalName->compositepinindex() == 5);
        MPP_CHECK(SignalName->clientexecnode().kind() == NodePin::Index::ClientSignal);
        MPP_CHECK(SignalName->clientexecnode().index() == 1);
        MPP_CHECK(SignalName->value().bstring().val() == "ChaosWaveStart");
        MPP_CHECK(SignalFlow != nullptr && SignalFlow->compositepinindex() == 4);
        MPP_CHECK(SignalFlow != nullptr && SignalFlow->connects_size() == 1);
        MPP_CHECK(SignalFlow->connects(0).id() == StartTimer->nodeindex());
        MPP_CHECK(SignalFlow->connects(0).connect().kind() == NodePin::Index::InFlow);
        MPP_CHECK(SignalFlow->connects(0).connect().index() == 0);
        const NodePin* StartTimerName = nullptr;
        const NodePin* StartTimerTarget = nullptr;
        for (const NodePin& Pin : StartTimer->pins())
        {
            if (Pin.i1().kind() == NodePin::Index::InParam && Pin.i1().index() == 1) StartTimerName = &Pin;
            if (Pin.i1().kind() == NodePin::Index::InParam && Pin.i1().index() == 0) StartTimerTarget = &Pin;
        }
        MPP_CHECK(StartTimerName != nullptr && StartTimerName->value().alreadysetval());
        MPP_CHECK(StartTimerName->value().bstring().val() == "ChaosWave");
        MPP_CHECK(StartTimerTarget != nullptr && StartTimerTarget->connects_size() == 1);
        MPP_CHECK(StartTimerTarget->connects(0).id() == StartSignal->nodeindex());
        MPP_CHECK(StartTimerTarget->connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(StartTimerTarget->connects(0).connect().index() == 0);

        const std::filesystem::path Output = Temporary.GetPath() / L"ProjectChaosWave.gia";
        const ProcessResult Compile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(Source.filename().native(), Output.filename().native(), L"TimerTriggered",
                L"Samples::Server::OnWaveTick", L"93203", L"93204"));
        MPP_CHECK(Compile.ExitCode == 0U);

        const Root Decoded = DecodeArtifact(ReadBytes(Output));
        const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
        MPP_CHECK(Graph.graphvalues_size() == 3);
        MPP_CHECK(Graph.nodes_size() == 19);
        bool SawPrefabList = false;
        bool SawSpawnPointList = false;
        bool SawUnitTagList = false;
        for (const auto& Variable : Graph.graphvalues())
        {
            SawPrefabList |= Variable.name() == "EnemyPrefabs" && Variable.type() == VarType::PrefabList;
            SawSpawnPointList |= Variable.name() == "SpawnPointGuids" && Variable.type() == VarType::GUIDList;
            SawUnitTagList |= Variable.name() == "WaveUnitTagIndexes" && Variable.type() == VarType::IntegerList;
        }
        MPP_CHECK(SawPrefabList && SawSpawnPointList && SawUnitTagList);

        const auto FindNodeByGenericId = [&](std::int32_t GenericId) -> const GraphNode*
        {
            for (const GraphNode& Node : Graph.nodes())
            {
                if (Node.genericid().nodeid() == GenericId)
                {
                    return &Node;
                }
            }
            return nullptr;
        };
        const GraphNode* TimerEvent = FindNodeByGenericId(83);
        const GraphNode* PrefabListRead = nullptr;
        const GraphNode* SpawnPointListRead = nullptr;
        const GraphNode* UnitTagListRead = nullptr;
        const GraphNode* PrefabListLength = FindNodeByGenericId(142);
        const GraphNode* SpawnPointListLength = nullptr;
        const GraphNode* PrefabSelection = nullptr;
        const GraphNode* SpawnPointSelection = nullptr;
        const GraphNode* QueryEntity = FindNodeByGenericId(75);
        const GraphNode* Transform = FindNodeByGenericId(99);
        const GraphNode* CreatePrefab = FindNodeByGenericId(252);
        const GraphNode* OuterBranch = nullptr;
        const GraphNode* InnerBranch = nullptr;
        std::size_t BranchCount = 0U;
        std::size_t RandomCount = 0U;
        std::vector<const GraphNode*> RandomNodes;
        std::vector<const GraphNode*> GreaterThanNodes;
        std::vector<const GraphNode*> SubtractionNodes;
        for (const GraphNode& Node : Graph.nodes())
        {
            const std::int32_t ConcreteId = Node.concreteid().nodeid();
            if (ConcreteId == 541) PrefabListRead = &Node;
            else if (ConcreteId == 343) SpawnPointListRead = &Node;
            else if (ConcreteId == 344) UnitTagListRead = &Node;
            else if (ConcreteId == 145) SpawnPointListLength = &Node;
            else if (ConcreteId == 559) PrefabSelection = &Node;
            else if (ConcreteId == 131) SpawnPointSelection = &Node;
            if (Node.genericid().nodeid() == 232) GreaterThanNodes.push_back(&Node);
            if (Node.genericid().nodeid() == 202) SubtractionNodes.push_back(&Node);
            else if (Node.genericid().nodeid() == 2)
            {
                if (BranchCount++ == 0U) OuterBranch = &Node;
                else InnerBranch = &Node;
            }
            if (ConcreteId == 257)
            {
                ++RandomCount;
                RandomNodes.push_back(&Node);
            }
        }
        MPP_CHECK(TimerEvent != nullptr && PrefabListRead != nullptr && SpawnPointListRead != nullptr &&
            UnitTagListRead != nullptr && PrefabListLength != nullptr && SpawnPointListLength != nullptr &&
            PrefabSelection != nullptr && SpawnPointSelection != nullptr && QueryEntity != nullptr &&
            Transform != nullptr && CreatePrefab != nullptr && OuterBranch != nullptr && InnerBranch != nullptr);
        MPP_CHECK(BranchCount == 2U && RandomCount == 2U);
        MPP_CHECK(GreaterThanNodes.size() == 2U && SubtractionNodes.size() == 2U);

        const auto FindPin = [](const GraphNode& Node, NodePin::Index::Kind Kind, std::int32_t Index) -> const NodePin*
        {
            for (const NodePin& Pin : Node.pins())
            {
                if (Pin.i1().kind() == Kind && Pin.i1().index() == Index)
                {
                    return &Pin;
                }
            }
            return nullptr;
        };
        const NodePin* TimerFlow = FindPin(*TimerEvent, NodePin::Index::OutFlow, 0);
        const NodePin* OuterCondition = FindPin(*OuterBranch, NodePin::Index::InParam, 0);
        const NodePin* OuterTrue = FindPin(*OuterBranch, NodePin::Index::OutFlow, 0);
        const NodePin* InnerFlow = FindPin(*InnerBranch, NodePin::Index::InFlow, 0);
        const NodePin* InnerTrue = FindPin(*InnerBranch, NodePin::Index::OutFlow, 0);
        const NodePin* CreateFlow = FindPin(*CreatePrefab, NodePin::Index::InFlow, 0);
        MPP_CHECK(TimerFlow != nullptr && OuterCondition != nullptr && OuterTrue != nullptr &&
            InnerFlow != nullptr && InnerTrue != nullptr && CreateFlow != nullptr);
        MPP_CHECK(TimerFlow->connects_size() == 1 && TimerFlow->connects(0).id() == OuterBranch->nodeindex());
        MPP_CHECK(OuterTrue->connects_size() == 1 && OuterTrue->connects(0).id() == InnerBranch->nodeindex());
        MPP_CHECK(InnerTrue->connects_size() == 1 && InnerTrue->connects(0).id() == CreatePrefab->nodeindex());

        const NodePin* QueryGuidInput = FindPin(*QueryEntity, NodePin::Index::InParam, 0);
        const NodePin* TransformEntityInput = FindPin(*Transform, NodePin::Index::InParam, 0);
        const NodePin* CreatePositionInput = FindPin(*CreatePrefab, NodePin::Index::InParam, 1);
        const NodePin* CreateRotationInput = FindPin(*CreatePrefab, NodePin::Index::InParam, 2);
        const NodePin* CreatePrefabInput = FindPin(*CreatePrefab, NodePin::Index::InParam, 0);
        const NodePin* CreateUnitTagsInput = FindPin(*CreatePrefab, NodePin::Index::InParam, 7);
        const NodePin* PrefabSelectionOutput = FindPin(*PrefabSelection, NodePin::Index::OutParam, 0);
        MPP_CHECK(QueryGuidInput != nullptr && TransformEntityInput != nullptr && CreatePositionInput != nullptr &&
            CreateRotationInput != nullptr && CreatePrefabInput != nullptr && CreateUnitTagsInput != nullptr &&
            PrefabSelectionOutput != nullptr);
        MPP_CHECK(QueryGuidInput->connects_size() == 1 &&
            QueryGuidInput->connects(0).id() == SpawnPointSelection->nodeindex());
        MPP_CHECK(TransformEntityInput->connects_size() == 1 &&
            TransformEntityInput->connects(0).id() == QueryEntity->nodeindex());
        MPP_CHECK(CreatePositionInput->connects_size() == 1 &&
            CreatePositionInput->connects(0).id() == Transform->nodeindex());
        MPP_CHECK(CreateRotationInput->connects_size() == 1 &&
            CreateRotationInput->connects(0).id() == Transform->nodeindex());
        MPP_CHECK(CreatePrefabInput->connects_size() == 1 &&
            CreatePrefabInput->connects(0).id() == PrefabSelection->nodeindex());
        MPP_CHECK(CreatePrefabInput->type() == VarType::Prefab);
        MPP_CHECK(CreatePrefabInput->connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(CreatePrefabInput->connects(0).connect().index() == 0);
        MPP_CHECK(CreatePrefabInput->connects(0).connect2().kind() == NodePin::Index::OutParam);
        MPP_CHECK(CreatePrefabInput->connects(0).connect2().index() == 0);
        MPP_CHECK(CreatePrefabInput->value().class_() == VarBase::ConcreteBase);
        MPP_CHECK(CreatePrefabInput->value().alreadysetval());
        MPP_CHECK(CreatePrefabInput->value().bconcretevalue().indexofconcrete() == 8);
        MPP_CHECK(PrefabSelectionOutput->value().class_() == VarBase::ConcreteBase);
        MPP_CHECK(PrefabSelectionOutput->value().bconcretevalue().indexofconcrete() == 8);
        MPP_CHECK(PrefabSelectionOutput->type() == VarType::Prefab);
        MPP_CHECK(CreateUnitTagsInput->connects_size() == 1 &&
            CreateUnitTagsInput->connects(0).id() == UnitTagListRead->nodeindex());

        const std::array<const GraphNode*, 2> ListSelections{PrefabSelection, SpawnPointSelection};
        for (std::size_t Index = 0U; Index < RandomNodes.size(); ++Index)
        {
            const GraphNode& Random = *RandomNodes[Index];
            const NodePin* LowerBound = FindPin(Random, NodePin::Index::InParam, 0);
            const NodePin* UpperBound = FindPin(Random, NodePin::Index::InParam, 1);
            const NodePin* RandomResult = FindPin(Random, NodePin::Index::OutParam, 0);
            MPP_CHECK(LowerBound != nullptr && LowerBound->value().alreadysetval());
            MPP_CHECK(LowerBound->value().bint().val() == 0);
            MPP_CHECK(UpperBound != nullptr && UpperBound->connects_size() == 1);
            MPP_CHECK(RandomResult != nullptr);

            const GraphNode* MatchingSubtraction = nullptr;
            for (const GraphNode* Candidate : SubtractionNodes)
            {
                if (Candidate->nodeindex() + 1 == Random.nodeindex()) MatchingSubtraction = Candidate;
            }
            MPP_CHECK(MatchingSubtraction != nullptr);
            MPP_CHECK(UpperBound->connects(0).id() == MatchingSubtraction->nodeindex());
            MPP_CHECK(UpperBound->connects(0).connect().kind() == NodePin::Index::OutParam);
            MPP_CHECK(UpperBound->connects(0).connect().index() == 0);

            const NodePin* ListIndex = FindPin(*ListSelections[Index], NodePin::Index::InParam, 1);
            MPP_CHECK(ListIndex != nullptr && ListIndex->connects_size() == 1);
            MPP_CHECK(ListIndex->connects(0).id() == Random.nodeindex());
            MPP_CHECK(ListIndex->connects(0).connect().kind() == NodePin::Index::OutParam);
            MPP_CHECK(ListIndex->connects(0).connect().index() == 0);
        }
        MPP_CHECK(PrefabListRead->pins(0).value().bstring().val() == "EnemyPrefabs");
        MPP_CHECK(SpawnPointListRead->pins(0).value().bstring().val() == "SpawnPointGuids");
        MPP_CHECK(UnitTagListRead->pins(0).value().bstring().val() == "WaveUnitTagIndexes");
        MPP_CHECK(PrefabListRead->pins(1).value().class_() == VarBase::ConcreteBase);
        MPP_CHECK(PrefabListRead->pins(1).value().bconcretevalue().indexofconcrete() == 17);
        MPP_CHECK(PrefabSelection->pins(0).value().class_() == VarBase::ConcreteBase);
        MPP_CHECK(PrefabSelection->pins(0).value().bconcretevalue().indexofconcrete() == 8);
        for (const GraphNode* Node : GreaterThanNodes)
        {
            const NodePin* ZeroInput = FindPin(*Node, NodePin::Index::InParam, 1);
            MPP_CHECK(ZeroInput != nullptr && ZeroInput->value().alreadysetval());
            MPP_CHECK(ZeroInput->value().class_() == VarBase::ConcreteBase);
            MPP_CHECK(ZeroInput->value().bconcretevalue().indexofconcrete() == 0);
            MPP_CHECK(ZeroInput->type() == VarType::Integer);
            MPP_CHECK(ZeroInput->value().bconcretevalue().value().bint().val() == 0);
        }
        for (const GraphNode* Node : SubtractionNodes)
        {
            const NodePin* OneInput = FindPin(*Node, NodePin::Index::InParam, 1);
            MPP_CHECK(OneInput != nullptr && OneInput->value().alreadysetval());
            MPP_CHECK(OneInput->value().class_() == VarBase::ConcreteBase);
            MPP_CHECK(OneInput->value().bconcretevalue().indexofconcrete() == 0);
            MPP_CHECK(OneInput->type() == VarType::Integer);
            MPP_CHECK(OneInput->value().bconcretevalue().value().bint().val() == 1);
        }
    }

    void TestServerCountedLoopSample(
        const std::filesystem::path& Executable,
        const std::filesystem::path& LoopSample)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path SampleSource = Temporary.GetPath() / L"CountedLoop.cpp";
        std::filesystem::copy_file(LoopSample, SampleSource);
        const ProcessResult Check = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(SampleSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnLoopRequested", L"93121", L"93122", true));
        MPP_CHECK(Check.ExitCode == 0U);

        struct LoopCase final
        {
            std::int32_t Start;
            std::int32_t ExclusiveEnd;
            std::int32_t ExpectedInclusiveEnd;
        };
        constexpr std::array<LoopCase, 3U> Cases{{{0, 0, -1}, {0, 1, 0}, {2, 5, 4}}};
        for (std::size_t CaseIndex = 0U; CaseIndex < Cases.size(); ++CaseIndex)
        {
            const LoopCase& Case = Cases[CaseIndex];
            const std::string SourceText =
                "#include <MiliastraPlusPlusAuthoring.h>\n"
                "namespace Samples::Server { void OnLoop() {\n"
                "  for (int Index = " + std::to_string(Case.Start) + "; Index < " +
                std::to_string(Case.ExclusiveEnd) + "; ++Index) {\n"
                "    MiliastraPlusPlus::Authoring::PrintString(\"tick\");\n"
                "  }\n"
                "  MiliastraPlusPlus::Authoring::PrintString(\"done\");\n"
                "} }\n";
            const std::filesystem::path Source = Temporary.GetPath() / L"counted.cpp";
            WriteText(Source, SourceText);
            const std::filesystem::path Output = Temporary.GetPath() /
                (L"counted-" + std::to_wstring(CaseIndex) + L".gia");
            const ProcessResult Compile = RunCompiler(
                Executable,
                Temporary.GetPath(),
                MakeServerCompileArguments(Source.filename().native(), Output.filename().native(), L"EntityCreated",
                    L"Samples::Server::OnLoop", L"93130" + std::to_wstring(CaseIndex),
                    L"93140" + std::to_wstring(CaseIndex)));
            MPP_CHECK(Compile.ExitCode == 0U);
            const Root Decoded = DecodeArtifact(ReadBytes(Output));
            const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
            MPP_CHECK(Graph.nodes_size() == 4);
            const GraphNode* EventNode = nullptr;
            const GraphNode* LoopNode = nullptr;
            const GraphNode* TickNode = nullptr;
            const GraphNode* DoneNode = nullptr;
            for (const GraphNode& Node : Graph.nodes())
            {
                if (Node.genericid().nodeid() == 71) EventNode = &Node;
                else if (Node.genericid().nodeid() == 5) LoopNode = &Node;
                else if (Node.genericid().nodeid() == 1 && Node.pins_size() == 3)
                {
                    const std::string& Text = Node.pins(2).value().bstring().val();
                    if (Text == "tick") TickNode = &Node;
                    else if (Text == "done") DoneNode = &Node;
                }
            }
            MPP_CHECK(EventNode != nullptr && LoopNode != nullptr && TickNode != nullptr && DoneNode != nullptr);
            MPP_CHECK(EventNode->pins(0).connects_size() == 1);
            MPP_CHECK(EventNode->pins(0).connects(0).id() == LoopNode->nodeindex());
            MPP_CHECK(LoopNode->pins_size() == 7);
            MPP_CHECK(LoopNode->pins(4).i1().kind() == NodePin::Index::InParam);
            MPP_CHECK(LoopNode->pins(4).i1().index() == 0);
            MPP_CHECK(LoopNode->pins(4).value().bint().val() == Case.Start);
            MPP_CHECK(LoopNode->pins(5).i1().kind() == NodePin::Index::InParam);
            MPP_CHECK(LoopNode->pins(5).i1().index() == 1);
            MPP_CHECK(LoopNode->pins(5).value().bint().val() == Case.ExpectedInclusiveEnd);
            MPP_CHECK(LoopNode->pins(2).connects_size() == 1);
            MPP_CHECK(LoopNode->pins(2).connects(0).id() == TickNode->nodeindex());
            MPP_CHECK(LoopNode->pins(3).connects_size() == 1);
            MPP_CHECK(LoopNode->pins(3).connects(0).id() == DoneNode->nodeindex());
        }

        const std::filesystem::path IndexSource = Temporary.GetPath() / L"loop index.cpp";
        WriteText(IndexSource,
            "#include <MiliastraPlusPlusAuthoring.h>\n"
            "namespace Samples::Server\n"
            "{\n"
            "    void OnLoopIndex()\n"
            "    {\n"
            "        int LastIndex = MiliastraPlusPlus::Authoring::ReadPersistentInteger(\"LastIndex\", 0);\n"
            "        for (int Index = 2; Index < 5; ++Index)\n"
            "        {\n"
            "            MiliastraPlusPlus::Authoring::WritePersistentInteger(\"LastIndex\", Index);\n"
            "        }\n"
            "        MiliastraPlusPlus::Authoring::PrintString(\"loop finished\");\n"
            "    }\n"
            "}\n");
        const std::filesystem::path IndexOutput = Temporary.GetPath() / L"loop index.gia";
        const ProcessResult IndexCompile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(IndexSource.filename().native(), IndexOutput.filename().native(),
                L"EntityCreated", L"Samples::Server::OnLoopIndex", L"93151", L"93152"));
        MPP_CHECK(IndexCompile.ExitCode == 0U);
        const Root IndexDecoded = DecodeArtifact(ReadBytes(IndexOutput));
        const NodeGraph& IndexGraph = IndexDecoded.graph().graph().inner().graph();
        MPP_CHECK(IndexGraph.graphvalues_size() == 1);
        MPP_CHECK(IndexGraph.graphvalues(0).name() == "LastIndex");
        MPP_CHECK(IndexGraph.graphvalues(0).values().bint().val() == 0);
        const GraphNode* IndexLoop = nullptr;
        const GraphNode* IndexWrite = nullptr;
        const GraphNode* IndexRead = nullptr;
        for (const GraphNode& Node : IndexGraph.nodes())
        {
            if (Node.genericid().nodeid() == 5) IndexLoop = &Node;
            else if (Node.genericid().nodeid() == 323) IndexWrite = &Node;
            else if (Node.genericid().nodeid() == 337) IndexRead = &Node;
        }
        MPP_CHECK(IndexLoop != nullptr && IndexWrite != nullptr && IndexRead != nullptr);
        MPP_CHECK(IndexLoop->pins(4).value().bint().val() == 2);
        MPP_CHECK(IndexLoop->pins(5).value().bint().val() == 4);
        MPP_CHECK(IndexLoop->pins(2).connects_size() == 1);
        MPP_CHECK(IndexLoop->pins(2).connects(0).id() == IndexWrite->nodeindex());
        MPP_CHECK(IndexWrite->pins(3).connects_size() == 1);
        MPP_CHECK(IndexWrite->pins(3).connects(0).id() == IndexLoop->nodeindex());
        MPP_CHECK(IndexWrite->pins(3).connects(0).connect().kind() == NodePin::Index::OutParam);
        MPP_CHECK(IndexWrite->pins(3).connects(0).connect().index() == 0);

        const auto CheckLoopTransfer = [&](std::string_view TransferStatement, bool IsBreak, std::uint32_t Identifier)
        {
            const std::string SourceText =
                "#include <MiliastraPlusPlusAuthoring.h>\n"
                "namespace Samples::Server { void OnTransferLoop() {\n"
                "  for (int Index = 0; Index < 4; ++Index) {\n"
                "    MiliastraPlusPlus::Authoring::PrintString(\"tick\");\n"
                "    " + std::string(TransferStatement) + "\n"
                "  }\n"
                "  MiliastraPlusPlus::Authoring::PrintString(\"done\");\n"
                "} }\n";
            const std::filesystem::path Source = Temporary.GetPath() / L"loop-transfer.cpp";
            WriteText(Source, SourceText);
            const std::filesystem::path Output = Temporary.GetPath() /
                (IsBreak ? L"loop-break.gia" : L"loop-continue.gia");
            const ProcessResult Compile = RunCompiler(
                Executable,
                Temporary.GetPath(),
                MakeServerCompileArguments(Source.filename().native(), Output.filename().native(), L"EntityCreated",
                    L"Samples::Server::OnTransferLoop", L"93160" + std::to_wstring(Identifier),
                    L"93170" + std::to_wstring(Identifier)));
            MPP_CHECK(Compile.ExitCode == 0U);

            const Root Decoded = DecodeArtifact(ReadBytes(Output));
            const NodeGraph& Graph = Decoded.graph().graph().inner().graph();
            MPP_CHECK(Graph.nodes_size() == (IsBreak ? 5 : 4));
            const GraphNode* EventNode = nullptr;
            const GraphNode* LoopNode = nullptr;
            const GraphNode* TickNode = nullptr;
            const GraphNode* DoneNode = nullptr;
            const GraphNode* BreakNode = nullptr;
            for (const GraphNode& Node : Graph.nodes())
            {
                if (Node.genericid().nodeid() == 71) EventNode = &Node;
                else if (Node.genericid().nodeid() == 5) LoopNode = &Node;
                else if (Node.genericid().nodeid() == 6) BreakNode = &Node;
                else if (Node.genericid().nodeid() == 1 && Node.pins_size() == 3)
                {
                    const std::string& Text = Node.pins(2).value().bstring().val();
                    if (Text == "tick") TickNode = &Node;
                    else if (Text == "done") DoneNode = &Node;
                }
            }
            MPP_CHECK(EventNode != nullptr && LoopNode != nullptr && TickNode != nullptr && DoneNode != nullptr);
            MPP_CHECK((BreakNode != nullptr) == IsBreak);

            const auto FindPin = [](const GraphNode& Node, NodePin::Index::Kind Kind, std::int32_t Index)
                -> const NodePin*
            {
                for (const NodePin& Pin : Node.pins())
                {
                    if (Pin.i1().kind() == Kind && Pin.i1().index() == Index)
                    {
                        return &Pin;
                    }
                }
                return nullptr;
            };
            const NodePin* EventOutput = FindPin(*EventNode, NodePin::Index::OutFlow, 0);
            const NodePin* LoopBody = FindPin(*LoopNode, NodePin::Index::OutFlow, 0);
            const NodePin* LoopExit = FindPin(*LoopNode, NodePin::Index::OutFlow, 1);
            const NodePin* TickInput = FindPin(*TickNode, NodePin::Index::InFlow, 0);
            const NodePin* TickOutput = FindPin(*TickNode, NodePin::Index::OutFlow, 0);
            const NodePin* DoneInput = FindPin(*DoneNode, NodePin::Index::InFlow, 0);
            MPP_CHECK(EventOutput != nullptr && LoopBody != nullptr && LoopExit != nullptr &&
                TickInput != nullptr && TickOutput != nullptr && DoneInput != nullptr);
            MPP_CHECK(EventOutput->connects_size() == 1 && EventOutput->connects(0).id() == LoopNode->nodeindex());
            MPP_CHECK(LoopBody->connects_size() == 1 && LoopBody->connects(0).id() == TickNode->nodeindex());
            MPP_CHECK(LoopExit->connects_size() == 1 && LoopExit->connects(0).id() == DoneNode->nodeindex());
            MPP_CHECK(TickInput->connects_size() == 0);
            MPP_CHECK(TickOutput->connects_size() == (IsBreak ? 1 : 0));
            if (IsBreak)
            {
                const NodePin* BreakInput = FindPin(*BreakNode, NodePin::Index::InFlow, 0);
                const NodePin* BreakOutput = FindPin(*BreakNode, NodePin::Index::OutFlow, 0);
                const NodePin* LoopBreak = FindPin(*LoopNode, NodePin::Index::InFlow, 1);
                MPP_CHECK(BreakInput != nullptr && BreakOutput != nullptr && LoopBreak != nullptr);
                MPP_CHECK(TickOutput->connects(0).id() == BreakNode->nodeindex());
                MPP_CHECK(BreakOutput->connects_size() == 1 && BreakOutput->connects(0).id() == LoopNode->nodeindex());
                MPP_CHECK(BreakOutput->connects(0).connect().kind() == NodePin::Index::InFlow);
                MPP_CHECK(BreakOutput->connects(0).connect().index() == 1);
                MPP_CHECK(BreakOutput->connects(0).connect2().index() == 1);
                MPP_CHECK(LoopBreak->connects_size() == 0);
            }
            else
            {
                MPP_CHECK(FindPin(*LoopNode, NodePin::Index::InFlow, 2) == nullptr);
            }
        };
        CheckLoopTransfer("break;", true, 1U);
        CheckLoopTransfer("continue;", false, 2U);

        const std::filesystem::path UnsupportedSource = Temporary.GetPath() / L"unsupported loop.cpp";
        WriteText(UnsupportedSource,
            "namespace Samples::Server { void OnUnsupportedLoop() {\n"
            "  for (int Index = 0; Index < 4; Index += 2) {\n"
            "    MiliastraPlusPlus::Authoring::PrintString(\"tick\");\n"
            "  }\n"
            "} }\n");
        const ProcessResult Unsupported = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(UnsupportedSource.filename().native(), {}, L"EntityCreated",
                L"Samples::Server::OnUnsupportedLoop", L"93150", L"93151", true));
        MPP_CHECK(Unsupported.ExitCode == 3U);
        MPP_CHECK(Unsupported.StandardError.find("requires one initialized signed integer") != std::string::npos);
        MPP_CHECK(Unsupported.StandardError.find("unsupported loop.cpp:2:") != std::string::npos);
    }

    void TestMultiplePersistentIntegerVariables(const std::filesystem::path& Executable)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path Source = Temporary.GetPath() / L"multiple persistent values.cpp";
        WriteText(Source,
            "namespace Samples::Server\n"
            "{\n"
            "    void OnCreated()\n"
            "    {\n"
            "        MiliastraPlusPlus::Authoring::IncrementPersistentInteger(\"WaveCount\", 0);\n"
            "        MiliastraPlusPlus::Authoring::IncrementPersistentInteger(\"EliteCount\", 2, 4);\n"
            "    }\n"
            "}\n");

        const std::filesystem::path Output = Temporary.GetPath() / L"multiple persistent values.gia";
        const ProcessResult Compile = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeServerCompileArguments(
                Source.filename().native(), Output.filename().native(),
                L"EntityCreated", L"Samples::Server::OnCreated", L"93109", L"93110"));
        MPP_CHECK(Compile.ExitCode == 0U);

        const Root RootValue = DecodeArtifact(ReadBytes(Output));
        const GraphUnit& Unit = RootValue.graph();
        const NodeGraph& Graph = Unit.graph().inner().graph();
        MPP_CHECK(Graph.graphvalues_size() == 2);
        MPP_CHECK(Graph.nodes_size() == 7);

        const ::GraphVariable& WaveCount = Graph.graphvalues(0);
        const ::GraphVariable& EliteCount = Graph.graphvalues(1);
        MPP_CHECK(WaveCount.name() == "WaveCount");
        MPP_CHECK(WaveCount.type() == VarType::Integer);
        MPP_CHECK(WaveCount.values().bint().val() == 0);
        MPP_CHECK(EliteCount.name() == "EliteCount");
        MPP_CHECK(EliteCount.type() == VarType::Integer);
        MPP_CHECK(EliteCount.values().bint().val() == 2);

        std::size_t GetCount = 0U;
        std::size_t AddCount = 0U;
        std::size_t SetCount = 0U;
        for (const GraphNode& Node : Graph.nodes())
        {
            GetCount += Node.genericid().nodeid() == 337 ? 1U : 0U;
            AddCount += Node.genericid().nodeid() == 200 ? 1U : 0U;
            SetCount += Node.genericid().nodeid() == 323 ? 1U : 0U;
        }
        MPP_CHECK(GetCount == 2U);
        MPP_CHECK(AddCount == 2U);
        MPP_CHECK(SetCount == 2U);
        std::vector<std::int32_t> IncrementAmounts;
        for (const GraphNode& Node : Graph.nodes())
        {
            if (Node.genericid().nodeid() != 200) continue;
            MPP_CHECK(Node.pins_size() == 3);
            MPP_CHECK(Node.pins(1).i1().kind() == NodePin::Index::InParam);
            MPP_CHECK(Node.pins(1).i1().index() == 1);
            MPP_CHECK(Node.pins(1).type() == VarType::Integer);
            MPP_CHECK(Node.pins(1).value().class_() == VarBase::ConcreteBase);
            MPP_CHECK(Node.pins(1).value().alreadysetval());
            MPP_CHECK(Node.pins(1).value().bconcretevalue().indexofconcrete() == 0);
            MPP_CHECK(Node.pins(1).value().bconcretevalue().value().itemtype().classbase() == VarBase::ItemType::Server);
            MPP_CHECK(Node.pins(1).value().bconcretevalue().value().itemtype().type_server().type() == VarType::Integer);
            IncrementAmounts.push_back(Node.pins(1).value().bconcretevalue().value().bint().val());
        }
        std::sort(IncrementAmounts.begin(), IncrementAmounts.end());
        MPP_CHECK((IncrementAmounts == std::vector<std::int32_t>{1, 4}));
    }

    void TestFailuresAndWriterPolicies(const std::filesystem::path& Executable)
    {
        TemporaryDirectory Temporary;
        const std::filesystem::path Source = Temporary.GetPath() / L"unsupported source.cpp";
        const std::filesystem::path Output = Temporary.GetPath() / L"should not exist.gia";
        const std::string UnsupportedSource =
            "namespace Samples::Client\n"
            "{\n"
            "    bool Unsupported()\n"
            "    {\n"
            "        bool Value = false;\n"
            "        Value = true;\n"
            "        return Value;\n"
            "    }\n"
            "}\n";
        WriteText(Source, UnsupportedSource);

        const std::vector<std::wstring> Arguments = MakeCompileArguments(
            Source.filename().native(), Output.filename().native(),
            L"Samples::Client::Unsupported", L"93011", L"93012");
        const ProcessResult FirstFailure = RunCompiler(Executable, Temporary.GetPath(), Arguments);
        const ProcessResult RepeatedFailure = RunCompiler(Executable, Temporary.GetPath(), Arguments);
        MPP_CHECK(FirstFailure.ExitCode == 3U && RepeatedFailure.ExitCode == 3U);
        MPP_CHECK(FirstFailure.StandardError == RepeatedFailure.StandardError);
        MPP_CHECK(FirstFailure.StandardError.find("unsupported source.cpp:6:") != std::string::npos);
        MPP_CHECK(!std::filesystem::exists(Output));

        const std::filesystem::path HeaderErrorSource = Temporary.GetPath() / L"header diagnostic source.cpp";
        const std::filesystem::path HeaderErrorHeader = Temporary.GetPath() / L"header diagnostic.h";
        const std::filesystem::path HeaderErrorOutput = Temporary.GetPath() / L"header diagnostic.gia";
        WriteText(HeaderErrorHeader,
            "#pragma once\n"
            "namespace Samples::Client { bool HeaderValue() { return MissingHeaderSymbol; } }\n");
        WriteText(HeaderErrorSource,
            "#include \"header diagnostic.h\"\n"
            "namespace Samples::Client { bool HeaderEntry() { return HeaderValue(); } }\n");
        const ProcessResult HeaderErrorRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(HeaderErrorSource.filename().native(), HeaderErrorOutput.filename().native(),
                L"Samples::Client::HeaderEntry", L"93051", L"93052"));
        MPP_CHECK(HeaderErrorRun.ExitCode == 3U);
        MPP_CHECK(HeaderErrorRun.StandardError.find(PathToUtf8(HeaderErrorHeader) + ":2:") != std::string::npos);
        MPP_CHECK(HeaderErrorRun.StandardError.find("MissingHeaderSymbol") != std::string::npos);
        MPP_CHECK(!std::filesystem::exists(HeaderErrorOutput));

        ExpectSourceFailure(
            Executable, Temporary.GetPath(), L"runtime query operator.cpp",
            "namespace Samples::Client\n"
            "{\n"
            "    bool RuntimeQueryWithNot()\n"
            "    {\n"
            "        return MiliastraPlusPlus::Authoring::IsCursorActive() && true;\n"
            "    }\n"
            "}\n",
            L"Samples::Client::RuntimeQueryWithNot", L"runtime query operator.gia", L"93031", L"93032",
            "A runtime query cannot be used with an operator in this slice.", 5U);

        ExpectSourceFailure(
            Executable, Temporary.GetPath(), L"missing entry.cpp",
            "namespace Samples::Client\n"
            "{\n"
            "    bool Available() { return true; }\n"
            "}\n",
            L"Samples::Client::Missing", L"missing entry.gia", L"93033", L"93034",
            "No function declaration matches the requested entry name.");

        ExpectSourceFailure(
            Executable, Temporary.GetPath(), L"ambiguous entry.cpp",
            "namespace Samples::Client\n"
            "{\n"
            "    bool Overloaded() { return true; }\n"
            "    bool Overloaded(int Value) { return Value != 0; }\n"
            "}\n",
            L"Samples::Client::Overloaded", L"ambiguous entry.gia", L"93035", L"93036",
            "The requested entry name is ambiguous;");

        ExpectSourceFailure(
            Executable, Temporary.GetPath(), L"unknown authoring operation.cpp",
            "namespace Samples::Client\n"
            "{\n"
            "    bool FakeOperation()\n"
            "    {\n"
            "        return MiliastraPlusPlus::Authoring::IsCursorFlying();\n"
            "    }\n"
            "}\n",
            L"Samples::Client::FakeOperation", L"unknown authoring operation.gia", L"93037", L"93038",
            "IsCursorFlying", 5U);

        ExpectSourceFailure(
            Executable, Temporary.GetPath(), L"wrong return type.cpp",
            "namespace Samples::Client\n"
            "{\n"
            "    int WrongReturn()\n"
            "    {\n"
            "        return 1;\n"
            "    }\n"
            "}\n",
            L"Samples::Client::WrongReturn", L"wrong return type.gia", L"93039", L"93040",
            "The selected entry must be a non-template free function with no parameters and a bool return type.", 3U);

        ExpectSourceFailure(
            Executable, Temporary.GetPath(), L"uninitialized local.cpp",
            "namespace Samples::Client\n"
            "{\n"
            "    bool Uninitialized()\n"
            "    {\n"
            "        bool Value;\n"
            "        return Value;\n"
            "    }\n"
            "}\n",
            L"Samples::Client::Uninitialized", L"uninitialized local.gia", L"93041", L"93042",
            "A local bool must have a supported initializer before it can be used.", 5U, 14U);

        ExpectSourceFailure(
            Executable, Temporary.GetPath(), L"thread local bool.cpp",
            "namespace Samples::Client\n"
            "{\n"
            "    bool ThreadLocal()\n"
            "    {\n"
            "        thread_local bool Value = MiliastraPlusPlus::Authoring::IsCursorActive();\n"
            "        return Value;\n"
            "    }\n"
            "}\n",
            L"Samples::Client::ThreadLocal", L"thread local bool.gia", L"93045", L"93046",
            "Only automatic local bool variables are supported in this slice.", 5U);

        ExpectSourceFailure(
            Executable, Temporary.GetPath(), L"static local bool.cpp",
            "namespace Samples::Client\n"
            "{\n"
            "    bool StaticLocal()\n"
            "    {\n"
            "        static bool Value = true;\n"
            "        return Value;\n"
            "    }\n"
            "}\n",
            L"Samples::Client::StaticLocal", L"static local bool.gia", L"93047", L"93048",
            "Only automatic local bool variables are supported in this slice.", 5U);

        const std::filesystem::path UnsupportedTargetSource = Temporary.GetPath() / L"unsupported target.cpp";
        WriteText(UnsupportedTargetSource,
            "namespace Samples::Client { bool Supported() { return true; } }\n");
        const std::filesystem::path UnsupportedTargetOutput = Temporary.GetPath() / L"unsupported target.gia";
        std::vector<std::wstring> UnsupportedTargetArguments = MakeCompileArguments(
            UnsupportedTargetSource.filename().native(), UnsupportedTargetOutput.filename().native(),
            L"Samples::Client::Supported", L"93043", L"93044");
        UnsupportedTargetArguments[5U] = L"server-entity";
        const ProcessResult UnsupportedTargetRun = RunCompiler(
            Executable, Temporary.GetPath(), UnsupportedTargetArguments);
        MPP_CHECK(UnsupportedTargetRun.ExitCode == 2U);
        MPP_CHECK(UnsupportedTargetRun.StandardOutput.find("--target client-bool-filter") != std::string::npos);
        MPP_CHECK(!std::filesystem::exists(UnsupportedTargetOutput));

        const std::filesystem::path LiteralSource = Temporary.GetPath() / L"literal.cpp";
        WriteText(LiteralSource,
            "namespace Samples::Client { bool Literal() { bool Value = true; return Value; } }\n");

        const std::filesystem::path QualifiedLocalsSource = Temporary.GetPath() / L"qualified locals.cpp";
        WriteText(QualifiedLocalsSource,
            "namespace Samples::Client\n"
            "{\n"
            "    bool QualifiedLocals()\n"
            "    {\n"
            "        bool Mutable = true;\n"
            "        const bool Constant = true;\n"
            "        constexpr bool ConstantExpression = true;\n"
            "        return Mutable && Constant && ConstantExpression;\n"
            "    }\n"
            "}\n");
        const std::filesystem::path QualifiedLocalsOutput = Temporary.GetPath() / L"qualified locals.gia";
        const ProcessResult QualifiedLocalsRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(QualifiedLocalsSource.filename().native(), QualifiedLocalsOutput.filename().native(),
                L"Samples::Client::QualifiedLocals", L"93049", L"93050"));
        MPP_CHECK(QualifiedLocalsRun.ExitCode == 0U);
        MPP_CHECK(std::filesystem::exists(QualifiedLocalsOutput));

        const std::filesystem::path ExistingOutput = Temporary.GetPath() / L"existing.gia";
        const ProcessResult InitialWrite = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), ExistingOutput.filename().native(),
                L"Samples::Client::Literal", L"93021", L"93022"));
        MPP_CHECK(InitialWrite.ExitCode == 0U);
        const std::vector<char> OriginalBytes = ReadBytes(ExistingOutput);
        const ProcessResult RefusedOverwrite = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), ExistingOutput.filename().native(),
                L"Samples::Client::Literal", L"93021", L"93022"));
        MPP_CHECK(RefusedOverwrite.ExitCode == 4U);
        MPP_CHECK(ReadBytes(ExistingOutput) == OriginalBytes);

        const std::filesystem::path ExistingJsonOutput = Temporary.GetPath() / L"existing.json";
        const ProcessResult InitialJsonWrite = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), ExistingJsonOutput.filename().native(),
                L"Samples::Client::Literal", L"93021", L"93022", false, false, true));
        MPP_CHECK(InitialJsonWrite.ExitCode == 0U);
        const std::vector<char> OriginalJsonBytes = ReadBytes(ExistingJsonOutput);
        const ProcessResult RefusedJsonOverwrite = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), ExistingJsonOutput.filename().native(),
                L"Samples::Client::Literal", L"93021", L"93022", false, false, true));
        MPP_CHECK(RefusedJsonOverwrite.ExitCode == 4U);
        MPP_CHECK(ReadBytes(ExistingJsonOutput) == OriginalJsonBytes);

        const std::filesystem::path AliasArgumentsOutput = LiteralSource;
        const ProcessResult RefusedSourceAlias = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), AliasArgumentsOutput.filename().native(),
                L"Samples::Client::Literal", L"93021", L"93022", true));
        MPP_CHECK(RefusedSourceAlias.ExitCode == 4U);
        MPP_CHECK(ReadText(LiteralSource).find("bool Literal()") != std::string::npos);

        const std::filesystem::path MissingParentOutput = Temporary.GetPath() / L"new parent" / L"created.gia";
        const ProcessResult MissingParentRefusal = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), L"new parent\\created.gia",
                L"Samples::Client::Literal", L"93021", L"93022"));
        MPP_CHECK(MissingParentRefusal.ExitCode == 4U);
        MPP_CHECK(!std::filesystem::exists(MissingParentOutput.parent_path()));

        const ProcessResult CreateParentRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), L"new parent\\created.gia",
                L"Samples::Client::Literal", L"93021", L"93022", false, true));
        MPP_CHECK(CreateParentRun.ExitCode == 0U);
        MPP_CHECK(std::filesystem::exists(MissingParentOutput));

        const std::filesystem::path MissingJsonParentOutput = Temporary.GetPath() / L"new json parent" / L"created.json";
        const ProcessResult MissingJsonParentRefusal = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), L"new json parent\\created.json",
                L"Samples::Client::Literal", L"93021", L"93022", false, false, true));
        MPP_CHECK(MissingJsonParentRefusal.ExitCode == 4U);
        MPP_CHECK(!std::filesystem::exists(MissingJsonParentOutput.parent_path()));

        const ProcessResult CreateJsonParentRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), L"new json parent\\created.json",
                L"Samples::Client::Literal", L"93021", L"93022", false, true, true));
        MPP_CHECK(CreateJsonParentRun.ExitCode == 0U);
        MPP_CHECK(GraphIRJson::Json::parse(ReadText(MissingJsonParentOutput), nullptr, false).is_object());

        const ProcessResult HelpRun = RunCompiler(Executable, Temporary.GetPath(), {L"--help"});
        MPP_CHECK(HelpRun.ExitCode == 0U);
        MPP_CHECK(HelpRun.StandardOutput.find("--emit graph-json") != std::string::npos);
        MPP_CHECK(HelpRun.StandardOutput.find("increment amount defaults to 1") != std::string::npos);
        MPP_CHECK(HelpRun.StandardOutput.find("counted loops") != std::string::npos);
        MPP_CHECK(HelpRun.StandardOutput.find("wave prefab/spawn-point helper") != std::string::npos);
        MPP_CHECK(HelpRun.StandardOutput.find("Event payload pins remain available") != std::string::npos);
        std::vector<std::wstring> UnsupportedEmitArguments = MakeCompileArguments(
            LiteralSource.filename().native(), L"unsupported.json",
            L"Samples::Client::Literal", L"93021", L"93022", false, false, true);
        UnsupportedEmitArguments.back() = L"unsupported-format";
        const ProcessResult UnsupportedEmitRun = RunCompiler(
            Executable, Temporary.GetPath(), UnsupportedEmitArguments);
        MPP_CHECK(UnsupportedEmitRun.ExitCode == 2U);
        MPP_CHECK(!std::filesystem::exists(Temporary.GetPath() / L"unsupported.json"));

        const std::filesystem::path WrongExtensionParent = Temporary.GetPath() / L"extension must not create";
        const ProcessResult WrongExtensionRun = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(LiteralSource.filename().native(), L"extension must not create\\output.json",
                L"Samples::Client::Literal", L"93021", L"93022", false, true));
        MPP_CHECK(WrongExtensionRun.ExitCode == 4U);
        MPP_CHECK(WrongExtensionRun.StandardError.find("output path") != std::string::npos);
        MPP_CHECK(!std::filesystem::exists(WrongExtensionParent));

        const std::filesystem::path WrongJsonExtensionParent = Temporary.GetPath() / L"graph json extension must not create";
        const ProcessResult WrongJsonExtensionRun = RunCompiler(
            Executable,
            Temporary.GetPath(),
            MakeCompileArguments(
                LiteralSource.filename().native(),
                L"graph json extension must not create\\output.gia",
                L"Samples::Client::Literal",
                L"93021",
                L"93022",
                false,
                true,
                true));
        MPP_CHECK(WrongJsonExtensionRun.ExitCode == 4U);
        MPP_CHECK(WrongJsonExtensionRun.StandardError.find("output path") != std::string::npos);
        MPP_CHECK(!std::filesystem::exists(WrongJsonExtensionParent));

        const std::filesystem::path IncludedOutputInput = Temporary.GetPath() / L"included output.gia";
        const std::string IncludedInputBytes =
            "#pragma once\n";
        WriteText(IncludedOutputInput, IncludedInputBytes);
        const std::filesystem::path IncludingSource = Temporary.GetPath() / L"including source.cpp";
        WriteText(IncludingSource,
            "#include \"included output.gia\"\n"
            "namespace Samples::Client { bool IncludeEntry() { return true; } }\n");
        const ProcessResult RefusedIncludedInput = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(IncludingSource.filename().native(), IncludedOutputInput.filename().native(),
                L"Samples::Client::IncludeEntry", L"93053", L"93054", true));
        MPP_CHECK(RefusedIncludedInput.ExitCode == 4U);
        MPP_CHECK(RefusedIncludedInput.StandardError.find("output path") != std::string::npos);
        MPP_CHECK(ReadText(IncludedOutputInput) == IncludedInputBytes);

        const std::filesystem::path IncludedHeader = Temporary.GetPath() / L"included alias.h";
        const std::filesystem::path IncludedAlias = Temporary.GetPath() / L"included alias.gia";
        WriteText(IncludedHeader, "#pragma once\n");
        MPP_CHECK(CreateHardLinkW(IncludedAlias.c_str(), IncludedHeader.c_str(), nullptr) != FALSE);
        const std::filesystem::path AliasedIncludingSource = Temporary.GetPath() / L"including alias source.cpp";
        WriteText(AliasedIncludingSource,
            "#include \"included alias.h\"\n"
            "namespace Samples::Client { bool AliasEntry() { return true; } }\n");
        const ProcessResult RefusedIncludedAlias = RunCompiler(
            Executable, Temporary.GetPath(),
            MakeCompileArguments(AliasedIncludingSource.filename().native(), IncludedAlias.filename().native(),
                L"Samples::Client::AliasEntry", L"93055", L"93056", true));
        MPP_CHECK(RefusedIncludedAlias.ExitCode == 4U);
        MPP_CHECK(RefusedIncludedAlias.StandardError.find("output path") != std::string::npos);
        MPP_CHECK(ReadText(IncludedHeader) == "#pragma once\n");

        const ProcessResult UsageRun = RunCompiler(Executable, Temporary.GetPath(), {L"compile"});
        MPP_CHECK(UsageRun.ExitCode == 2U);
    }
}

int main(int ArgumentCount, char** Arguments)
{
    MPP_CHECK(ArgumentCount == 10);
    const std::filesystem::path Executable = std::filesystem::absolute(std::filesystem::u8path(Arguments[1]));
    const std::filesystem::path LiteralSample = std::filesystem::absolute(std::filesystem::u8path(Arguments[2]));
    const std::filesystem::path CursorSample = std::filesystem::absolute(std::filesystem::u8path(Arguments[3]));
    const std::filesystem::path ServerSample = std::filesystem::absolute(std::filesystem::u8path(Arguments[4]));
    const std::filesystem::path ServerBranchSample = std::filesystem::absolute(std::filesystem::u8path(Arguments[5]));
    const std::filesystem::path ServerLoopSample = std::filesystem::absolute(std::filesystem::u8path(Arguments[6]));
    const std::filesystem::path ServerSignalSample = std::filesystem::absolute(std::filesystem::u8path(Arguments[7]));
    const std::filesystem::path ServerTimerSample = std::filesystem::absolute(std::filesystem::u8path(Arguments[8]));
    const std::filesystem::path ServerWaveSample = std::filesystem::absolute(std::filesystem::u8path(Arguments[9]));
    TestLiteralAndConnectedSamples(Executable, LiteralSample, CursorSample);
    TestServerEntityCreatedSample(Executable, ServerSample);
    TestServerLocalIntegerState(Executable);
    TestServerBranchReturns(Executable);
    TestServerPersistentIntegerBranchSample(Executable, ServerBranchSample);
    TestServerCountedLoopSample(Executable, ServerLoopSample);
    TestServerMonitorSignalSample(Executable, ServerSignalSample);
    TestServerRepeatingTimerSample(Executable, ServerTimerSample);
    TestProjectChaosWaveSample(Executable, ServerWaveSample);
    TestMultiplePersistentIntegerVariables(Executable);
    TestFailuresAndWriterPolicies(Executable);
    return 0;
}
