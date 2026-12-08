#define NOMINMAX
#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <limits>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "MiliastraPlusPlusGiaArtifactWriter.h"

namespace MiliastraPlusPlus
{
    namespace
    {
        constexpr std::size_t MaximumTemporaryNameAttempts = 128U;
        std::atomic_uint64_t TemporaryNameCounter = 0U;

        enum class PathObjectKind
        {
            Missing,
            Directory,
            RegularFile,
            Unsupported
        };

        struct PathInspection final
        {
            PathObjectKind Kind = PathObjectKind::Unsupported;
            DWORD Error = ERROR_SUCCESS;
        };

        class ScopedHandle final
        {
        public:
            explicit ScopedHandle(HANDLE Handle = INVALID_HANDLE_VALUE) noexcept
                : m_Handle(Handle)
            {
            }

            ScopedHandle(const ScopedHandle&) = delete;
            ScopedHandle& operator=(const ScopedHandle&) = delete;

            ScopedHandle(ScopedHandle&& Other) noexcept
                : m_Handle(std::exchange(Other.m_Handle, INVALID_HANDLE_VALUE))
            {
            }

            ScopedHandle& operator=(ScopedHandle&& Other) noexcept
            {
                if (this != &Other)
                {
                    static_cast<void>(Close());
                    m_Handle = std::exchange(Other.m_Handle, INVALID_HANDLE_VALUE);
                }

                return *this;
            }

            ~ScopedHandle()
            {
                static_cast<void>(Close());
            }

            [[nodiscard]] HANDLE Get() const noexcept
            {
                return m_Handle;
            }

            [[nodiscard]] bool IsValid() const noexcept
            {
                return m_Handle != INVALID_HANDLE_VALUE && m_Handle != nullptr;
            }

            [[nodiscard]] bool Close() noexcept
            {
                if (!IsValid())
                {
                    return true;
                }

                const HANDLE Handle = std::exchange(m_Handle, INVALID_HANDLE_VALUE);
                return CloseHandle(Handle) != FALSE;
            }

        private:
            HANDLE m_Handle;
        };

#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
        struct TestFailure final
        {
            GiaArtifactWriterTestAccess::FailureStage Stage = GiaArtifactWriterTestAccess::FailureStage::None;
            std::size_t PrefixBytes = 0U;
        };

        std::mutex TestStateMutex;
        TestFailure PendingFailure;
        bool PendingCleanupFailure = false;
        std::vector<std::filesystem::path> ObservedTemporaryPaths;

        [[nodiscard]] bool ConsumeFailure(GiaArtifactWriterTestAccess::FailureStage Stage, std::size_t* PrefixBytes = nullptr)
        {
            std::lock_guard Lock(TestStateMutex);
            if (PendingFailure.Stage != Stage)
            {
                return false;
            }

            if (PrefixBytes != nullptr)
            {
                *PrefixBytes = PendingFailure.PrefixBytes;
            }

            PendingFailure = {};
            return true;
        }

        [[nodiscard]] bool ConsumeCleanupFailure()
        {
            std::lock_guard Lock(TestStateMutex);
            const bool ShouldFail = PendingCleanupFailure;
            PendingCleanupFailure = false;
            return ShouldFail;
        }

        void ObserveTemporaryPath(const std::filesystem::path& Path)
        {
            std::lock_guard Lock(TestStateMutex);
            ObservedTemporaryPaths.push_back(Path);
        }
#endif

        [[nodiscard]] std::string ToUtf8(std::wstring_view Value)
        {
            if (Value.empty())
            {
                return {};
            }

            const int RequiredSize = WideCharToMultiByte(
                CP_UTF8,
                WC_ERR_INVALID_CHARS,
                Value.data(),
                static_cast<int>(Value.size()),
                nullptr,
                0,
                nullptr,
                nullptr);
            if (RequiredSize <= 0)
            {
                return "<unavailable>";
            }

            std::string Result(static_cast<std::size_t>(RequiredSize), '\0');
            const int WrittenSize = WideCharToMultiByte(
                CP_UTF8,
                WC_ERR_INVALID_CHARS,
                Value.data(),
                static_cast<int>(Value.size()),
                Result.data(),
                RequiredSize,
                nullptr,
                nullptr);
            if (WrittenSize != RequiredSize)
            {
                return "<unavailable>";
            }

            return Result;
        }

        [[nodiscard]] std::wstring ToExtendedPath(const std::filesystem::path& Path)
        {
            const std::wstring NativePath = Path.native();
            if (NativePath.starts_with(L"\\\\"))
            {
                return L"\\\\?\\UNC\\" + NativePath.substr(2U);
            }

            return L"\\\\?\\" + NativePath;
        }

        [[nodiscard]] Diagnostic MakeDiagnostic(
            DiagnosticCode Code,
            std::string_view Operation,
            const std::filesystem::path& Path,
            DWORD Error)
        {
            std::string Message = "ArtifactWriter: ";
            Message.append(Operation);
            Message.append(" failed for ");
            Message.append(ToUtf8(Path.native()));
            Message.append("; Win32 error ");
            Message.append(std::to_string(static_cast<unsigned long>(Error)));
            return Diagnostic{
                .Severity = DiagnosticSeverity::Error,
                .Code = Code,
                .Message = std::move(Message)
            };
        }

        [[nodiscard]] DiagnosticCollection MakeFailure(
            DiagnosticCode Code,
            std::string_view Operation,
            const std::filesystem::path& Path,
            DWORD Error)
        {
            return DiagnosticCollection{MakeDiagnostic(Code, Operation, Path, Error)};
        }

        [[nodiscard]] bool IsMissingError(DWORD Error) noexcept
        {
            return Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND;
        }

        [[nodiscard]] PathInspection InspectPath(const std::filesystem::path& Path)
        {
            const std::wstring NativePath = ToExtendedPath(Path);
            ScopedHandle Handle(CreateFileW(
                NativePath.c_str(),
                FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                nullptr));
            if (!Handle.IsValid())
            {
                const DWORD Error = GetLastError();
                if (Error == ERROR_ACCESS_DENIED)
                {
                    const DWORD Attributes = GetFileAttributesW(NativePath.c_str());
                    if (Attributes != INVALID_FILE_ATTRIBUTES)
                    {
                        if ((Attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0U)
                        {
                            return PathInspection{PathObjectKind::Unsupported, ERROR_NOT_SUPPORTED};
                        }

                        if ((Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0U)
                        {
                            return PathInspection{PathObjectKind::Directory, ERROR_SUCCESS};
                        }

                        return PathInspection{PathObjectKind::RegularFile, ERROR_SUCCESS};
                    }
                }

                return PathInspection{IsMissingError(Error) ? PathObjectKind::Missing : PathObjectKind::Unsupported, Error};
            }

            FILE_ATTRIBUTE_TAG_INFO AttributeInfo{};
            if (GetFileInformationByHandleEx(Handle.Get(), FileAttributeTagInfo, &AttributeInfo, sizeof(AttributeInfo)) == FALSE)
            {
                return PathInspection{PathObjectKind::Unsupported, GetLastError()};
            }

            if ((AttributeInfo.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0U || GetFileType(Handle.Get()) != FILE_TYPE_DISK)
            {
                return PathInspection{PathObjectKind::Unsupported, ERROR_NOT_SUPPORTED};
            }

            if ((AttributeInfo.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0U)
            {
                return PathInspection{PathObjectKind::Directory, ERROR_SUCCESS};
            }

            return PathInspection{PathObjectKind::RegularFile, ERROR_SUCCESS};
        }

        [[nodiscard]] bool IsValidRequest(const ArtifactWriteRequest& Request)
        {
            switch (Request.GetExistingDestinationPolicy())
            {
            case ArtifactExistingDestinationPolicy::FailIfExists:
            case ArtifactExistingDestinationPolicy::CreateOrReplace:
                break;
            default:
                return false;
            }

            switch (Request.GetParentDirectoryPolicy())
            {
            case ArtifactParentDirectoryPolicy::RequireExisting:
            case ArtifactParentDirectoryPolicy::CreateMissing:
                break;
            default:
                return false;
            }

            const std::filesystem::path& Destination = Request.GetDestination();
            if (Destination.empty() || !Destination.is_absolute() || Destination.has_root_name() == false || Destination.has_root_directory() == false)
            {
                return false;
            }

            const std::wstring NativePath = Destination.native();
            if (NativePath.find(L'\0') != std::wstring::npos ||
                NativePath.starts_with(L"\\\\?\\") ||
                NativePath.starts_with(L"\\\\.\\") ||
                NativePath.starts_with(L"\\??\\") ||
                Destination.filename().empty())
            {
                return false;
            }

            if (Destination.filename().native().find(L':') != std::wstring::npos)
            {
                return false;
            }

            for (const std::filesystem::path& Component : Destination.relative_path())
            {
                if (Component.native().find(L':') != std::wstring::npos)
                {
                    return false;
                }
            }

            return true;
        }

        [[nodiscard]] std::expected<std::filesystem::path, DiagnosticCollection> NormalizeDestination(
            const ArtifactWriteRequest& Request)
        {
            if (!IsValidRequest(Request))
            {
                return std::unexpected(MakeFailure(
                    DiagnosticCode::InvalidGiaArtifactWriteRequest,
                    "validate destination",
                    Request.GetDestination(),
                    ERROR_INVALID_NAME));
            }

            const std::filesystem::path Destination = Request.GetDestination().lexically_normal();
            if (Destination.empty() || Destination == Destination.root_path() || Destination.filename().empty())
            {
                return std::unexpected(MakeFailure(
                    DiagnosticCode::InvalidGiaArtifactWriteRequest,
                    "validate destination",
                    Request.GetDestination(),
                    ERROR_INVALID_NAME));
            }

            return Destination;
        }

        [[nodiscard]] DiagnosticCollection ValidateOrCreateParent(
            const std::filesystem::path& Parent,
            ArtifactParentDirectoryPolicy Policy)
        {
            const std::filesystem::path Root = Parent.root_path();
            if (Root.empty())
            {
                return MakeFailure(DiagnosticCode::GiaArtifactParentDirectoryFailure, "inspect parent directory", Parent, ERROR_INVALID_NAME);
            }

            std::filesystem::path Current = Root;
            const auto ValidateComponent = [&](const std::filesystem::path& Component) -> DiagnosticCollection
            {
                const PathInspection Inspection = InspectPath(Component);
                if (Inspection.Kind == PathObjectKind::Directory)
                {
                    return {};
                }

                if (Inspection.Kind == PathObjectKind::Missing && Policy == ArtifactParentDirectoryPolicy::CreateMissing)
                {
                    const std::wstring NativePath = ToExtendedPath(Component);
                    if (CreateDirectoryW(NativePath.c_str(), nullptr) != FALSE)
                    {
                        const PathInspection CreatedInspection = InspectPath(Component);
                        if (CreatedInspection.Kind == PathObjectKind::Directory)
                        {
                            return {};
                        }

                        return MakeFailure(
                            DiagnosticCode::GiaArtifactParentDirectoryFailure,
                            "verify created parent directory",
                            Component,
                            CreatedInspection.Error == ERROR_SUCCESS ? ERROR_NOT_SUPPORTED : CreatedInspection.Error);
                    }

                    const DWORD CreateError = GetLastError();
                    if (CreateError == ERROR_ALREADY_EXISTS || CreateError == ERROR_FILE_EXISTS)
                    {
                        const PathInspection ExistingInspection = InspectPath(Component);
                        if (ExistingInspection.Kind == PathObjectKind::Directory)
                        {
                            return {};
                        }
                    }

                    return MakeFailure(
                        DiagnosticCode::GiaArtifactParentDirectoryFailure,
                        "create parent directory",
                        Component,
                        CreateError);
                }

                const DWORD Error = Inspection.Error == ERROR_SUCCESS ? ERROR_DIRECTORY : Inspection.Error;
                return MakeFailure(DiagnosticCode::GiaArtifactParentDirectoryFailure, "inspect parent directory", Component, Error);
            };

            DiagnosticCollection RootResult = ValidateComponent(Current);
            if (!RootResult.empty())
            {
                return RootResult;
            }

            for (const std::filesystem::path& Component : Parent.relative_path())
            {
                Current /= Component;
                DiagnosticCollection ComponentResult = ValidateComponent(Current);
                if (!ComponentResult.empty())
                {
                    return ComponentResult;
                }
            }

            return {};
        }

        [[nodiscard]] std::expected<std::pair<std::filesystem::path, ScopedHandle>, DiagnosticCollection> CreateTemporaryFile(
            const std::filesystem::path& Parent)
        {
#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
            if (ConsumeFailure(GiaArtifactWriterTestAccess::FailureStage::TemporaryCreate))
            {
                return std::unexpected(MakeFailure(
                    DiagnosticCode::GiaArtifactTemporaryFileFailure,
                    "create temporary file",
                    Parent,
                    ERROR_ACCESS_DENIED));
            }
#endif

            for (std::size_t Attempt = 0U; Attempt < MaximumTemporaryNameAttempts; ++Attempt)
            {
                const std::uint64_t Counter = TemporaryNameCounter.fetch_add(1U, std::memory_order_relaxed);
                const std::wstring Name = L".mpp-gia-" +
                    std::to_wstring(GetCurrentProcessId()) + L"-" +
                    std::to_wstring(GetCurrentThreadId()) + L"-" +
                    std::to_wstring(Counter) + L".tmp";
                const std::filesystem::path Candidate = Parent / Name;
                const std::wstring NativePath = ToExtendedPath(Candidate);
#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
                if (ConsumeFailure(GiaArtifactWriterTestAccess::FailureStage::TemporaryNameCollision))
                {
                    ScopedHandle Collision(CreateFileW(
                        NativePath.c_str(),
                        GENERIC_WRITE,
                        0U,
                        nullptr,
                        CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL,
                        nullptr));
                    if (!Collision.IsValid())
                    {
                        const DWORD Error = GetLastError();
                        return std::unexpected(MakeFailure(
                            DiagnosticCode::GiaArtifactTemporaryFileFailure,
                            "prepare temporary-name collision test",
                            Candidate,
                            Error));
                    }

                    ObserveTemporaryPath(Candidate);
                }
#endif
                ScopedHandle Handle(CreateFileW(
                    NativePath.c_str(),
                    GENERIC_WRITE,
                    0U,
                    nullptr,
                    CREATE_NEW,
                    FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_WRITE_THROUGH,
                    nullptr));
                if (Handle.IsValid())
                {
#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
                    ObserveTemporaryPath(Candidate);
#endif
                    return std::pair<std::filesystem::path, ScopedHandle>(Candidate, std::move(Handle));
                }

                const DWORD Error = GetLastError();
                if (Error == ERROR_FILE_EXISTS || Error == ERROR_ALREADY_EXISTS)
                {
                    continue;
                }

                return std::unexpected(MakeFailure(
                    DiagnosticCode::GiaArtifactTemporaryFileFailure,
                    "create temporary file",
                    Candidate,
                    Error));
            }

            return std::unexpected(MakeFailure(
                DiagnosticCode::GiaArtifactTemporaryFileFailure,
                "allocate temporary file name",
                Parent,
                ERROR_FILE_EXISTS));
        }

        [[nodiscard]] bool WriteAll(HANDLE Handle, std::span<const std::byte> Bytes, DWORD& Error)
        {
            std::size_t Offset = 0U;
            while (Offset < Bytes.size())
            {
                const std::size_t Remaining = Bytes.size() - Offset;
                const DWORD ChunkSize = static_cast<DWORD>(std::min<std::size_t>(Remaining, std::numeric_limits<DWORD>::max()));
                DWORD Written = 0U;
                if (WriteFile(Handle, Bytes.data() + Offset, ChunkSize, &Written, nullptr) == FALSE)
                {
                    Error = GetLastError();
                    return false;
                }

                if (Written == 0U || Written > ChunkSize)
                {
                    Error = ERROR_WRITE_FAULT;
                    return false;
                }

                Offset += static_cast<std::size_t>(Written);
            }

            return true;
        }

        [[nodiscard]] bool WriteArtifact(HANDLE Handle, std::span<const std::byte> Bytes, DWORD& Error)
        {
#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
            std::size_t PrefixBytes = 0U;
            if (ConsumeFailure(GiaArtifactWriterTestAccess::FailureStage::TemporaryWriteAfterPrefix, &PrefixBytes))
            {
                const std::size_t PrefixSize = std::min(PrefixBytes, Bytes.size());
                if (!WriteAll(Handle, Bytes.first(PrefixSize), Error))
                {
                    return false;
                }

                Error = ERROR_WRITE_FAULT;
                return false;
            }
#endif

            return WriteAll(Handle, Bytes, Error);
        }

        [[nodiscard]] bool CleanupTemporary(
            const std::filesystem::path& TemporaryPath,
            DiagnosticCollection& Diagnostics)
        {
#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
            if (ConsumeFailure(GiaArtifactWriterTestAccess::FailureStage::Cleanup) || ConsumeCleanupFailure())
            {
                Diagnostics.push_back(MakeDiagnostic(
                    DiagnosticCode::GiaArtifactCleanupFailure,
                    "delete temporary file",
                    TemporaryPath,
                    ERROR_ACCESS_DENIED));
                return false;
            }
#endif

            const std::wstring NativePath = ToExtendedPath(TemporaryPath);
            if (DeleteFileW(NativePath.c_str()) != FALSE)
            {
                return true;
            }

            const DWORD Error = GetLastError();
            Diagnostics.push_back(MakeDiagnostic(
                DiagnosticCode::GiaArtifactCleanupFailure,
                "delete temporary file",
                TemporaryPath,
                Error));
            return false;
        }
    }

    std::expected<void, DiagnosticCollection> GiaArtifactWriter::Write(
        const GiaEncodedGia& Artifact,
        const GiaArtifactWriteRequest& Request)
    {
        return ArtifactWriter::WriteBytes(Artifact.GetBytes(), Request);
    }

    std::expected<void, DiagnosticCollection> ArtifactWriter::WriteText(
        std::string_view Text,
        const ArtifactWriteRequest& Request)
    {
        return WriteBytes(
            std::span<const std::byte>(reinterpret_cast<const std::byte*>(Text.data()), Text.size()),
            Request);
    }

    std::expected<void, DiagnosticCollection> ArtifactWriter::WriteBytes(
        std::span<const std::byte> Bytes,
        const ArtifactWriteRequest& Request)
    {
        const auto NormalizedDestination = NormalizeDestination(Request);
        if (!NormalizedDestination.has_value())
        {
            return std::unexpected(NormalizedDestination.error());
        }

        const std::filesystem::path& Destination = *NormalizedDestination;
        const std::filesystem::path Parent = Destination.parent_path();
        DiagnosticCollection ParentDiagnostics = ValidateOrCreateParent(Parent, Request.GetParentDirectoryPolicy());
        if (!ParentDiagnostics.empty())
        {
            return std::unexpected(std::move(ParentDiagnostics));
        }

        const PathInspection DestinationInspection = InspectPath(Destination);
        if (DestinationInspection.Kind == PathObjectKind::Directory || DestinationInspection.Kind == PathObjectKind::Unsupported)
        {
            return std::unexpected(MakeFailure(
                DiagnosticCode::GiaArtifactDestinationTypeUnsupported,
                "inspect destination",
                Destination,
                DestinationInspection.Error == ERROR_SUCCESS ? ERROR_NOT_SUPPORTED : DestinationInspection.Error));
        }

        if (DestinationInspection.Kind == PathObjectKind::RegularFile &&
            Request.GetExistingDestinationPolicy() == ArtifactExistingDestinationPolicy::FailIfExists)
        {
            return std::unexpected(MakeFailure(
                DiagnosticCode::GiaArtifactDestinationConflict,
                "publish destination",
                Destination,
                ERROR_FILE_EXISTS));
        }

        auto TemporaryResult = CreateTemporaryFile(Parent);
        if (!TemporaryResult.has_value())
        {
            return std::unexpected(TemporaryResult.error());
        }

        std::filesystem::path TemporaryPath = std::move(TemporaryResult->first);
        ScopedHandle TemporaryHandle = std::move(TemporaryResult->second);
        DWORD OperationError = ERROR_SUCCESS;
        if (!WriteArtifact(TemporaryHandle.Get(), Bytes, OperationError))
        {
            static_cast<void>(TemporaryHandle.Close());
            DiagnosticCollection Diagnostics = MakeFailure(
                DiagnosticCode::GiaArtifactTemporaryWriteFailure,
                "write temporary file",
                TemporaryPath,
                OperationError);
            static_cast<void>(CleanupTemporary(TemporaryPath, Diagnostics));
            return std::unexpected(std::move(Diagnostics));
        }

#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
        const bool InjectFlushFailure = ConsumeFailure(GiaArtifactWriterTestAccess::FailureStage::TemporaryFlush);
#else
        constexpr bool InjectFlushFailure = false;
#endif
        if (InjectFlushFailure || FlushFileBuffers(TemporaryHandle.Get()) == FALSE)
        {
            const DWORD Error = InjectFlushFailure ? ERROR_WRITE_FAULT : GetLastError();
            static_cast<void>(TemporaryHandle.Close());
            DiagnosticCollection Diagnostics = MakeFailure(
                DiagnosticCode::GiaArtifactTemporaryFinalizeFailure,
                "flush temporary file",
                TemporaryPath,
                Error);
            static_cast<void>(CleanupTemporary(TemporaryPath, Diagnostics));
            return std::unexpected(std::move(Diagnostics));
        }

        const bool Closed = TemporaryHandle.Close();
#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
        const bool InjectCloseFailure = ConsumeFailure(GiaArtifactWriterTestAccess::FailureStage::TemporaryClose);
#else
        constexpr bool InjectCloseFailure = false;
#endif
        if (!Closed || InjectCloseFailure)
        {
            const DWORD Error = InjectCloseFailure ? ERROR_INVALID_HANDLE : GetLastError();
            DiagnosticCollection Diagnostics = MakeFailure(
                DiagnosticCode::GiaArtifactTemporaryFinalizeFailure,
                "close temporary file",
                TemporaryPath,
                Error);
            static_cast<void>(CleanupTemporary(TemporaryPath, Diagnostics));
            return std::unexpected(std::move(Diagnostics));
        }

#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
        const bool InjectPublishFailure = ConsumeFailure(GiaArtifactWriterTestAccess::FailureStage::Publish);
#else
        constexpr bool InjectPublishFailure = false;
#endif
        DWORD PublishError = ERROR_SUCCESS;
        bool Published = false;
        if (!InjectPublishFailure)
        {
            const DWORD Flags = MOVEFILE_WRITE_THROUGH |
                (Request.GetExistingDestinationPolicy() == ArtifactExistingDestinationPolicy::CreateOrReplace
                    ? MOVEFILE_REPLACE_EXISTING : 0U);
            const std::wstring NativeTemporaryPath = ToExtendedPath(TemporaryPath);
            const std::wstring NativeDestinationPath = ToExtendedPath(Destination);
            Published = MoveFileExW(NativeTemporaryPath.c_str(), NativeDestinationPath.c_str(), Flags) != FALSE;
            if (!Published)
            {
                PublishError = GetLastError();
            }
        }
        else
        {
            PublishError = ERROR_WRITE_FAULT;
        }

        if (!Published)
        {
            const bool NoReplaceConflict = Request.GetExistingDestinationPolicy() == ArtifactExistingDestinationPolicy::FailIfExists &&
                (PublishError == ERROR_ALREADY_EXISTS || PublishError == ERROR_FILE_EXISTS);
            DiagnosticCollection Diagnostics = MakeFailure(
                NoReplaceConflict ? DiagnosticCode::GiaArtifactDestinationConflict : DiagnosticCode::GiaArtifactPublishFailure,
                "publish destination",
                Destination,
                PublishError);
            static_cast<void>(CleanupTemporary(TemporaryPath, Diagnostics));
            return std::unexpected(std::move(Diagnostics));
        }

        return {};
    }

#if defined(MILIASTRA_PHASE7_TEST_ACCESS)
    namespace GiaArtifactWriterTestAccess
    {
        void ConfigureFailure(FailureStage Stage, std::size_t PrefixBytes, bool FailCleanup)
        {
            std::lock_guard Lock(TestStateMutex);
            PendingFailure = TestFailure{Stage, PrefixBytes};
            PendingCleanupFailure = FailCleanup;
        }

        std::vector<std::filesystem::path> GetObservedTemporaryPaths()
        {
            std::lock_guard Lock(TestStateMutex);
            return ObservedTemporaryPaths;
        }

        void Reset()
        {
            std::lock_guard Lock(TestStateMutex);
            PendingFailure = {};
            PendingCleanupFailure = false;
            ObservedTemporaryPaths.clear();
        }
    }
#endif
}
