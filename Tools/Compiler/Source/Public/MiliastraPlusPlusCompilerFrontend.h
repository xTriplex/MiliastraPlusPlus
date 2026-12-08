#pragma once

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#    if defined(MILIASTRA_COMPILER_FRONTEND_EXPORTS)
#        define MILIASTRA_COMPILER_FRONTEND_API __declspec(dllexport)
#    else
#        define MILIASTRA_COMPILER_FRONTEND_API __declspec(dllimport)
#    endif
#    define MILIASTRA_COMPILER_FRONTEND_CALL __cdecl
#else
#    define MILIASTRA_COMPILER_FRONTEND_API
#    define MILIASTRA_COMPILER_FRONTEND_CALL
#endif

#if defined(__cplusplus)
#    define MILIASTRA_COMPILER_FRONTEND_NOEXCEPT noexcept
extern "C"
{
#else
#    define MILIASTRA_COMPILER_FRONTEND_NOEXCEPT
#endif

#define MILIASTRA_COMPILER_FRONTEND_API_VERSION_V7 7U

/* V7 adds an explicit local identifier for counted-loop value outputs. Deploy both binaries together. */

#define MILIASTRA_COMPILER_FRONTEND_STATUS_SUCCESS 0U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_INVALID_REQUEST 1U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_INVALID_TRANSLATION_UNIT 2U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_ENTRY_NOT_FOUND 3U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_AMBIGUOUS_ENTRY 4U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY 5U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT 6U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION 7U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_UNINITIALIZED_LOCAL 8U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_RESOURCE_UNAVAILABLE 9U
#define MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE 10U

#define MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL 1U
#define MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_CURSOR_ACTIVE 2U
#define MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_NOT_CURSOR_ACTIVE 3U

#define MILIASTRA_COMPILER_FRONTEND_TARGET_CLIENT_BOOL_FILTER 1U
#define MILIASTRA_COMPILER_FRONTEND_TARGET_SERVER_ENTITY 2U

#define MILIASTRA_COMPILER_FRONTEND_LOWERING_BOOLEAN_VALUE 1U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_PRINT_STRING 2U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_INCREMENT_PERSISTENT_INTEGER 3U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_BEGIN_INTEGER_GREATER_BRANCH 4U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_BRANCH_ELSE 5U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_END_BRANCH 6U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_BEGIN_COUNTED_LOOP 7U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_END_COUNTED_LOOP 8U
#define MILIASTRA_COMPILER_FRONTEND_LOOP_TRANSFER_NONE 0
#define MILIASTRA_COMPILER_FRONTEND_LOOP_TRANSFER_BREAK 1
#define MILIASTRA_COMPILER_FRONTEND_LOOP_TRANSFER_CONTINUE 2
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_START_REPEATING_TIMER 9U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_SPAWN_RANDOM_PREFAB_FROM_LISTS 10U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_DECLARE_LOCAL_INTEGER 11U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_ALIAS_LOCAL_INTEGER 12U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_ADD_LOCAL_INTEGER 13U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_WRITE_LOCAL_INTEGER 14U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_BRANCH_RETURN 15U
#define MILIASTRA_COMPILER_FRONTEND_LOWERING_HANDLER_RETURN 16U

#define MILIASTRA_COMPILER_FRONTEND_SEVERITY_NOTE 1U
#define MILIASTRA_COMPILER_FRONTEND_SEVERITY_WARNING 2U
#define MILIASTRA_COMPILER_FRONTEND_SEVERITY_ERROR 3U

#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_CLANG 1U
#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INVALID_REQUEST 2U
#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_ENTRY_NOT_FOUND 3U
#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_AMBIGUOUS_ENTRY 4U
#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY 5U
#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT 6U
#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION 7U
#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNINITIALIZED_LOCAL 8U
#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_RESOURCE_UNAVAILABLE 9U
#define MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INTERNAL_FAILURE 10U

typedef struct MiliastraCompilerFrontendDiagnosticV7
{
    uint32_t StructSize;
    uint32_t Severity;
    uint32_t Code;
    uint32_t Line;
    uint32_t Column;
    const char* FileNameUtf8;
    size_t FileNameLength;
    const char* MessageUtf8;
    size_t MessageLength;
} MiliastraCompilerFrontendDiagnosticV7;

typedef void (MILIASTRA_COMPILER_FRONTEND_CALL* MiliastraCompilerFrontendDiagnosticCallbackV7)(
    void* UserData,
    const MiliastraCompilerFrontendDiagnosticV7* Diagnostic);

typedef void (MILIASTRA_COMPILER_FRONTEND_CALL* MiliastraCompilerFrontendInputFileCallbackV2)(
    void* UserData,
    const char* FileNameUtf8,
    size_t FileNameLength);

typedef struct MiliastraCompilerFrontendLoweringOperationV7
{
    uint32_t StructSize;
    uint32_t Kind;
    uint32_t BooleanKind;
    uint8_t BooleanLiteral;
    uint8_t Reserved;
    int32_t IntegerValue;
    int32_t IncrementAmount;
    int32_t LocalIdentifier;
    uint32_t Line;
    uint32_t Column;
    const char* FileNameUtf8;
    size_t FileNameLength;
    const char* TextUtf8;
    size_t TextLength;
    const char* SecondTextUtf8;
    size_t SecondTextLength;
} MiliastraCompilerFrontendLoweringOperationV7;

typedef void (MILIASTRA_COMPILER_FRONTEND_CALL* MiliastraCompilerFrontendLoweringCallbackV7)(
    void* UserData,
    const MiliastraCompilerFrontendLoweringOperationV7* Operation);

typedef struct MiliastraCompilerFrontendRequestV7
{
    uint32_t StructSize;
    uint32_t ApiVersion;
    const char* SourceUtf8;
    size_t SourceLength;
    const char* EntryNameUtf8;
    size_t EntryNameLength;
    uint32_t TargetProfile;
    const char* EventNameUtf8;
    size_t EventNameLength;
    const char* SignalNameUtf8;
    size_t SignalNameLength;
    const char* VirtualFileNameUtf8;
    size_t VirtualFileNameLength;
    const char* SourceIncludeDirectoryUtf8;
    size_t SourceIncludeDirectoryLength;
    MiliastraCompilerFrontendDiagnosticCallbackV7 DiagnosticCallback;
    MiliastraCompilerFrontendInputFileCallbackV2 InputFileCallback;
    MiliastraCompilerFrontendLoweringCallbackV7 LoweringCallback;
    void* UserData;
} MiliastraCompilerFrontendRequestV7;

typedef struct MiliastraCompilerFrontendResultV7
{
    uint32_t StructSize;
    uint32_t Status;
} MiliastraCompilerFrontendResultV7;

MILIASTRA_COMPILER_FRONTEND_API uint32_t MILIASTRA_COMPILER_FRONTEND_CALL
MiliastraCompilerFrontend_GetApiVersion(void) MILIASTRA_COMPILER_FRONTEND_NOEXCEPT;

MILIASTRA_COMPILER_FRONTEND_API uint32_t MILIASTRA_COMPILER_FRONTEND_CALL
MiliastraCompilerFrontend_CompileV7(
    const MiliastraCompilerFrontendRequestV7* Request,
    MiliastraCompilerFrontendResultV7* Result) MILIASTRA_COMPILER_FRONTEND_NOEXCEPT;

#if defined(__cplusplus)
}
#endif

#undef MILIASTRA_COMPILER_FRONTEND_NOEXCEPT
