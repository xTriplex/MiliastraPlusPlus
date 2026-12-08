#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#    define NOMINMAX
#endif

#include "MiliastraPlusPlusCompilerFrontend.h"

#include <Windows.h>

#include "MiliastraPlusPlusAuthoring.h"

#include <clang/AST/ASTConsumer.h>
#include <clang/AST/Decl.h>
#include <clang/AST/DeclCXX.h>
#include <clang/AST/Expr.h>
#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/Basic/Diagnostic.h>
#include <clang/Basic/SourceManager.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/FrontendAction.h>
#include <clang/Lex/PPCallbacks.h>
#include <clang/Lex/Preprocessor.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/ADT/SmallString.h>
#include <llvm/ADT/StringRef.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#ifndef MILIASTRA_CLANG_RESOURCE_MAJOR
#    error MILIASTRA_CLANG_RESOURCE_MAJOR must match the configured Clang SDK.
#endif

namespace
{
    constexpr std::size_t MaximumSourceBytes = 16U * 1024U * 1024U;
    constexpr std::size_t MaximumEntryNameBytes = 4096U;
    constexpr std::size_t MaximumVirtualFileNameBytes = 32768U;

    struct InvocationState final
    {
        const MiliastraCompilerFrontendRequestV7& Request;
        bool SawClangError = false;
        bool HasBooleanReturnValue = false;
        bool HasServerOperation = false;
        std::uint32_t Status = MILIASTRA_COMPILER_FRONTEND_STATUS_SUCCESS;

        void Emit(
            std::uint32_t Severity,
            std::uint32_t Code,
            std::string_view Message,
            const clang::SourceManager* SourceManager = nullptr,
            clang::SourceLocation Location = {}) const
        {
            if (Request.DiagnosticCallback == nullptr)
            {
                return;
            }

            std::uint32_t Line = 0U;
            std::uint32_t Column = 0U;
            std::string FileNameUtf8;
            if (SourceManager != nullptr && Location.isValid())
            {
                const clang::SourceLocation ExpansionLocation = SourceManager->getExpansionLoc(Location);
                const clang::PresumedLoc Presumed = SourceManager->getPresumedLoc(ExpansionLocation);
                if (Presumed.isValid())
                {
                    Line = Presumed.getLine();
                    Column = Presumed.getColumn();
                    FileNameUtf8 = Presumed.getFilename();
                }
            }

            const MiliastraCompilerFrontendDiagnosticV7 Diagnostic{
                .StructSize = sizeof(MiliastraCompilerFrontendDiagnosticV7),
                .Severity = Severity,
                .Code = Code,
                .Line = Line,
                .Column = Column,
                .FileNameUtf8 = FileNameUtf8.empty() ? nullptr : FileNameUtf8.data(),
                .FileNameLength = FileNameUtf8.size(),
                .MessageUtf8 = Message.data(),
                .MessageLength = Message.size()
            };
            Request.DiagnosticCallback(Request.UserData, &Diagnostic);
        }

        void RecordInputFile(llvm::StringRef FileName) const
        {
            if (Request.InputFileCallback == nullptr || FileName.empty())
            {
                return;
            }
            Request.InputFileCallback(Request.UserData, FileName.data(), FileName.size());
        }

        void EmitLoweringOperation(
            std::uint32_t Kind,
            std::uint32_t BooleanKind,
            bool BooleanLiteral,
            std::int32_t IntegerValue,
            std::int32_t IncrementAmount,
            std::string_view Text,
            const clang::SourceManager& SourceManager,
            clang::SourceLocation Location,
            std::string_view SecondText = {},
            std::int32_t LocalIdentifier = 0) const
        {
            if (Request.LoweringCallback == nullptr)
            {
                return;
            }

            std::uint32_t Line = 0U;
            std::uint32_t Column = 0U;
            std::string FileNameUtf8;
            if (Location.isValid())
            {
                const clang::SourceLocation ExpansionLocation = SourceManager.getExpansionLoc(Location);
                const clang::PresumedLoc Presumed = SourceManager.getPresumedLoc(ExpansionLocation);
                if (Presumed.isValid())
                {
                    Line = Presumed.getLine();
                    Column = Presumed.getColumn();
                    FileNameUtf8 = Presumed.getFilename();
                }
            }

            const MiliastraCompilerFrontendLoweringOperationV7 Value{
                .StructSize = sizeof(MiliastraCompilerFrontendLoweringOperationV7),
                .Kind = Kind,
                .BooleanKind = BooleanKind,
                .BooleanLiteral = static_cast<std::uint8_t>(BooleanLiteral),
                .Reserved = 0U,
                .IntegerValue = IntegerValue,
                .IncrementAmount = IncrementAmount,
                .LocalIdentifier = LocalIdentifier,
                .Line = Line,
                .Column = Column,
                .FileNameUtf8 = FileNameUtf8.empty() ? nullptr : FileNameUtf8.data(),
                .FileNameLength = FileNameUtf8.size(),
                .TextUtf8 = Text.empty() ? nullptr : Text.data(),
                .TextLength = Text.size(),
                .SecondTextUtf8 = SecondText.empty() ? nullptr : SecondText.data(),
                .SecondTextLength = SecondText.size()
            };
            Request.LoweringCallback(Request.UserData, &Value);
        }

        bool Fail(
            std::uint32_t FailureStatus,
            std::uint32_t DiagnosticCode,
            std::string_view Message,
            const clang::SourceManager* SourceManager = nullptr,
            clang::SourceLocation Location = {})
        {
            if (Status == MILIASTRA_COMPILER_FRONTEND_STATUS_SUCCESS)
            {
                Status = FailureStatus;
            }
            Emit(MILIASTRA_COMPILER_FRONTEND_SEVERITY_ERROR, DiagnosticCode, Message, SourceManager, Location);
            return false;
        }
    };

    struct BooleanValue final
    {
        std::uint32_t Kind = MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL;
        bool Literal = false;
        clang::SourceLocation Location;
    };

    [[nodiscard]] bool IsBooleanType(clang::QualType Type)
    {
        return !Type.isNull() && !Type.isVolatileQualified() &&
            Type.getCanonicalType().getUnqualifiedType()->isBooleanType();
    }

    class ClangDiagnosticConsumer final : public clang::DiagnosticConsumer
    {
    public:
        explicit ClangDiagnosticConsumer(InvocationState& State)
            : m_State(State)
        {
        }

        void HandleDiagnostic(clang::DiagnosticsEngine::Level Level, const clang::Diagnostic& Info) override
        {
            clang::DiagnosticConsumer::HandleDiagnostic(Level, Info);

            std::uint32_t Severity = MILIASTRA_COMPILER_FRONTEND_SEVERITY_NOTE;
            if (Level == clang::DiagnosticsEngine::Warning || Level == clang::DiagnosticsEngine::Remark)
            {
                Severity = MILIASTRA_COMPILER_FRONTEND_SEVERITY_WARNING;
            }
            else if (Level == clang::DiagnosticsEngine::Error || Level == clang::DiagnosticsEngine::Fatal)
            {
                Severity = MILIASTRA_COMPILER_FRONTEND_SEVERITY_ERROR;
                m_State.SawClangError = true;
            }
            else if (Level == clang::DiagnosticsEngine::Ignored)
            {
                return;
            }

            llvm::SmallString<256> Message;
            Info.FormatDiagnostic(Message);
            const clang::SourceManager* SourceManager = Info.hasSourceManager() ? &Info.getSourceManager() : nullptr;
            m_State.Emit(
                Severity,
                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_CLANG,
                std::string_view(Message.data(), Message.size()),
                SourceManager,
                Info.getLocation());
        }

    private:
        InvocationState& m_State;
    };

    class EntryDeclarationVisitor final : public clang::RecursiveASTVisitor<EntryDeclarationVisitor>
    {
    public:
        EntryDeclarationVisitor(std::string_view EntryName, std::vector<const clang::FunctionDecl*>& Candidates)
            : m_EntryName(EntryName)
            , m_Candidates(Candidates)
        {
        }

        bool VisitFunctionDecl(clang::FunctionDecl* Declaration)
        {
            if (Declaration->getQualifiedNameAsString() != m_EntryName)
            {
                return true;
            }

            const clang::FunctionDecl* Canonical = Declaration->getCanonicalDecl();
            if (std::find(m_Candidates.begin(), m_Candidates.end(), Canonical) == m_Candidates.end())
            {
                m_Candidates.push_back(Canonical);
            }
            return true;
        }

    private:
        std::string_view m_EntryName;
        std::vector<const clang::FunctionDecl*>& m_Candidates;
    };

    class CursorActiveOperationVisitor final : public clang::RecursiveASTVisitor<CursorActiveOperationVisitor>
    {
    public:
        bool VisitFunctionDecl(clang::FunctionDecl* Function)
        {
            if (Function->getQualifiedNameAsString() != "MiliastraPlusPlus::Authoring::IsCursorActive" ||
                llvm::isa<clang::CXXMethodDecl>(Function) ||
                Function->getTemplatedKind() != clang::FunctionDecl::TK_NonTemplate ||
                Function->getNumParams() != 0U || !IsBooleanType(Function->getReturnType()))
            {
                return true;
            }

            const clang::FunctionDecl* Canonical = Function->getCanonicalDecl();
            if (std::find(m_Candidates.begin(), m_Candidates.end(), Canonical) == m_Candidates.end())
            {
                m_Candidates.push_back(Canonical);
            }
            return true;
        }

        [[nodiscard]] const std::vector<const clang::FunctionDecl*>& GetCandidates() const noexcept
        {
            return m_Candidates;
        }

    private:
        std::vector<const clang::FunctionDecl*> m_Candidates;
    };

    class PrintStringOperationVisitor final : public clang::RecursiveASTVisitor<PrintStringOperationVisitor>
    {
    public:
        bool VisitFunctionDecl(clang::FunctionDecl* Function)
        {
            if (Function->getQualifiedNameAsString() != "MiliastraPlusPlus::Authoring::PrintString" ||
                llvm::isa<clang::CXXMethodDecl>(Function) ||
                Function->getTemplatedKind() != clang::FunctionDecl::TK_NonTemplate ||
                Function->getNumParams() != 1U || !Function->getReturnType()->isVoidType())
            {
                return true;
            }

            const clang::QualType ParameterType = Function->getParamDecl(0U)->getType();
            if (ParameterType->isPointerType() && ParameterType->getPointeeType().isConstQualified() &&
                ParameterType->getPointeeType()->isCharType())
            {
                const clang::FunctionDecl* Canonical = Function->getCanonicalDecl();
                if (std::find(m_Candidates.begin(), m_Candidates.end(), Canonical) == m_Candidates.end())
                {
                    m_Candidates.push_back(Canonical);
                }
            }
            return true;
        }

        [[nodiscard]] const std::vector<const clang::FunctionDecl*>& GetCandidates() const noexcept
        {
            return m_Candidates;
        }

    private:
        std::vector<const clang::FunctionDecl*> m_Candidates;
    };

    class PersistentIntegerOperationVisitor final
        : public clang::RecursiveASTVisitor<PersistentIntegerOperationVisitor>
    {
    public:
        bool VisitFunctionDecl(clang::FunctionDecl* Function)
        {
            if (Function->getQualifiedNameAsString() !=
                    "MiliastraPlusPlus::Authoring::IncrementPersistentInteger" ||
                llvm::isa<clang::CXXMethodDecl>(Function) ||
                Function->getTemplatedKind() != clang::FunctionDecl::TK_NonTemplate ||
                Function->getNumParams() != 3U || !Function->getReturnType()->isVoidType())
            {
                return true;
            }

            const clang::QualType NameType = Function->getParamDecl(0U)->getType();
            const clang::QualType InitialValueType = Function->getParamDecl(1U)->getType();
            const clang::QualType AmountType = Function->getParamDecl(2U)->getType();
            if (!NameType->isPointerType() || !NameType->getPointeeType().isConstQualified() ||
                !NameType->getPointeeType()->isCharType() ||
                !InitialValueType->isSpecificBuiltinType(clang::BuiltinType::Int) ||
                !AmountType->isSpecificBuiltinType(clang::BuiltinType::Int) ||
                Function->getParamDecl(2U)->hasDefaultArg() == false)
            {
                return true;
            }

            const clang::FunctionDecl* Canonical = Function->getCanonicalDecl();
            if (std::find(m_Candidates.begin(), m_Candidates.end(), Canonical) == m_Candidates.end())
            {
                m_Candidates.push_back(Canonical);
            }
            return true;
        }

        [[nodiscard]] const std::vector<const clang::FunctionDecl*>& GetCandidates() const noexcept
        {
            return m_Candidates;
        }

    private:
        std::vector<const clang::FunctionDecl*> m_Candidates;
    };

    class ReadPersistentIntegerOperationVisitor final
        : public clang::RecursiveASTVisitor<ReadPersistentIntegerOperationVisitor>
    {
    public:
        bool VisitFunctionDecl(clang::FunctionDecl* Function)
        {
            if (Function->getQualifiedNameAsString() !=
                    "MiliastraPlusPlus::Authoring::ReadPersistentInteger" ||
                llvm::isa<clang::CXXMethodDecl>(Function) ||
                Function->getTemplatedKind() != clang::FunctionDecl::TK_NonTemplate ||
                Function->getNumParams() != 2U ||
                !Function->getReturnType()->isSpecificBuiltinType(clang::BuiltinType::Int))
            {
                return true;
            }

            const clang::QualType NameType = Function->getParamDecl(0U)->getType();
            const clang::QualType InitialValueType = Function->getParamDecl(1U)->getType();
            if (!NameType->isPointerType() || !NameType->getPointeeType().isConstQualified() ||
                !NameType->getPointeeType()->isCharType() ||
                !InitialValueType->isSpecificBuiltinType(clang::BuiltinType::Int))
            {
                return true;
            }

            const clang::FunctionDecl* Canonical = Function->getCanonicalDecl();
            if (std::find(m_Candidates.begin(), m_Candidates.end(), Canonical) == m_Candidates.end())
            {
                m_Candidates.push_back(Canonical);
            }
            return true;
        }

        [[nodiscard]] const std::vector<const clang::FunctionDecl*>& GetCandidates() const noexcept
        {
            return m_Candidates;
        }

    private:
        std::vector<const clang::FunctionDecl*> m_Candidates;
    };

    class WritePersistentIntegerOperationVisitor final
        : public clang::RecursiveASTVisitor<WritePersistentIntegerOperationVisitor>
    {
    public:
        bool VisitFunctionDecl(clang::FunctionDecl* Function)
        {
            if (Function->getQualifiedNameAsString() !=
                    "MiliastraPlusPlus::Authoring::WritePersistentInteger" ||
                llvm::isa<clang::CXXMethodDecl>(Function) ||
                Function->getTemplatedKind() != clang::FunctionDecl::TK_NonTemplate ||
                Function->getNumParams() != 2U || !Function->getReturnType()->isVoidType())
            {
                return true;
            }

            const clang::QualType NameType = Function->getParamDecl(0U)->getType();
            const clang::QualType ValueType = Function->getParamDecl(1U)->getType();
            if (!NameType->isPointerType() || !NameType->getPointeeType().isConstQualified() ||
                !NameType->getPointeeType()->isCharType() ||
                !ValueType->isSpecificBuiltinType(clang::BuiltinType::Int))
            {
                return true;
            }

            const clang::FunctionDecl* Canonical = Function->getCanonicalDecl();
            if (std::find(m_Candidates.begin(), m_Candidates.end(), Canonical) == m_Candidates.end())
            {
                m_Candidates.push_back(Canonical);
            }
            return true;
        }

        [[nodiscard]] const std::vector<const clang::FunctionDecl*>& GetCandidates() const noexcept
        {
            return m_Candidates;
        }

    private:
        std::vector<const clang::FunctionDecl*> m_Candidates;
    };

    class StartRepeatingTimerOperationVisitor final
        : public clang::RecursiveASTVisitor<StartRepeatingTimerOperationVisitor>
    {
    public:
        bool VisitFunctionDecl(clang::FunctionDecl* Function)
        {
            if (Function->getQualifiedNameAsString() !=
                    "MiliastraPlusPlus::Authoring::StartRepeatingTimer" ||
                llvm::isa<clang::CXXMethodDecl>(Function) ||
                Function->getTemplatedKind() != clang::FunctionDecl::TK_NonTemplate ||
                Function->getNumParams() != 1U || !Function->getReturnType()->isVoidType())
            {
                return true;
            }

            const clang::QualType NameType = Function->getParamDecl(0U)->getType();
            if (!NameType->isPointerType() || !NameType->getPointeeType().isConstQualified() ||
                !NameType->getPointeeType()->isCharType())
            {
                return true;
            }

            const clang::FunctionDecl* Canonical = Function->getCanonicalDecl();
            if (std::find(m_Candidates.begin(), m_Candidates.end(), Canonical) == m_Candidates.end())
            {
                m_Candidates.push_back(Canonical);
            }
            return true;
        }

        [[nodiscard]] const std::vector<const clang::FunctionDecl*>& GetCandidates() const noexcept
        {
            return m_Candidates;
        }

    private:
        std::vector<const clang::FunctionDecl*> m_Candidates;
    };

    class SpawnRandomPrefabOperationVisitor final
        : public clang::RecursiveASTVisitor<SpawnRandomPrefabOperationVisitor>
    {
    public:
        bool VisitFunctionDecl(clang::FunctionDecl* Function)
        {
            if (Function->getQualifiedNameAsString() !=
                    "MiliastraPlusPlus::Authoring::SpawnRandomPrefabFromLists" ||
                llvm::isa<clang::CXXMethodDecl>(Function) ||
                Function->getTemplatedKind() != clang::FunctionDecl::TK_NonTemplate ||
                Function->getNumParams() != 2U || !Function->getReturnType()->isVoidType())
            {
                return true;
            }

            for (unsigned int Index = 0U; Index < 2U; ++Index)
            {
                const clang::QualType ParameterType = Function->getParamDecl(Index)->getType();
                if (!ParameterType->isPointerType() || !ParameterType->getPointeeType().isConstQualified() ||
                    !ParameterType->getPointeeType()->isCharType())
                {
                    return true;
                }
            }

            const clang::FunctionDecl* Canonical = Function->getCanonicalDecl();
            if (std::find(m_Candidates.begin(), m_Candidates.end(), Canonical) == m_Candidates.end())
            {
                m_Candidates.push_back(Canonical);
            }
            return true;
        }

        [[nodiscard]] const std::vector<const clang::FunctionDecl*>& GetCandidates() const noexcept
        {
            return m_Candidates;
        }

    private:
        std::vector<const clang::FunctionDecl*> m_Candidates;
    };

    class BooleanExpressionEvaluator final
    {
    public:
        BooleanExpressionEvaluator(
            InvocationState& State,
            const clang::ASTContext& Context,
            const std::unordered_map<const clang::VarDecl*, BooleanValue>& Locals,
            const clang::FunctionDecl* CursorActiveFunction)
            : m_State(State)
            , m_Context(Context)
            , m_Locals(Locals)
            , m_CursorActiveFunction(CursorActiveFunction)
        {
        }

        [[nodiscard]] bool Evaluate(const clang::Expr* Expression, BooleanValue& Value)
        {
            if (Expression == nullptr)
            {
                return m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                    "The supported source subset requires a boolean expression.",
                    &m_Context.getSourceManager());
            }

            Expression = Expression->IgnoreParens();
            while (const auto* Constant = llvm::dyn_cast<clang::ConstantExpr>(Expression))
            {
                Expression = Constant->getSubExpr()->IgnoreParens();
            }

            if (const auto* Cast = llvm::dyn_cast<clang::ImplicitCastExpr>(Expression))
            {
                const clang::CastKind Kind = Cast->getCastKind();
                if ((Kind != clang::CK_LValueToRValue && Kind != clang::CK_NoOp) ||
                    !IsBooleanType(Cast->getType()) ||
                    !IsBooleanType(Cast->getSubExpr()->getType()))
                {
                    return Unsupported(Cast, "Only identity-preserving boolean conversions are supported in this slice.");
                }
                return Evaluate(Cast->getSubExpr(), Value);
            }

            if (const auto* BooleanLiteral = llvm::dyn_cast<clang::CXXBoolLiteralExpr>(Expression))
            {
                Value = BooleanValue{
                    .Kind = MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL,
                    .Literal = BooleanLiteral->getValue(),
                    .Location = BooleanLiteral->getExprLoc()
                };
                return true;
            }

            if (const auto* Reference = llvm::dyn_cast<clang::DeclRefExpr>(Expression))
            {
                const auto* Variable = llvm::dyn_cast<clang::VarDecl>(Reference->getDecl());
                if (Variable == nullptr || !IsBooleanType(Variable->getType()))
                {
                    return Unsupported(Reference, "Only references to initialized local boolean variables are supported.");
                }

                const auto Found = m_Locals.find(Variable->getCanonicalDecl());
                if (Found == m_Locals.end())
                {
                    if (Variable->isLocalVarDecl())
                    {
                        return m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNINITIALIZED_LOCAL,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNINITIALIZED_LOCAL,
                            "The local boolean is not initialized by a supported constant expression.",
                            &m_Context.getSourceManager(),
                            Reference->getLocation());
                    }
                    return Unsupported(Reference, "Only initialized local boolean variables are supported.");
                }

                Value = Found->second;
                return true;
            }

            if (const auto* Call = llvm::dyn_cast<clang::CallExpr>(Expression))
            {
                const clang::FunctionDecl* Callee = Call->getDirectCallee();
                if (m_CursorActiveFunction != nullptr && Callee != nullptr &&
                    Callee->getCanonicalDecl() == m_CursorActiveFunction->getCanonicalDecl() &&
                    Call->getNumArgs() == 0U && IsBooleanType(Call->getType()))
                {
                    Value = BooleanValue{
                        .Kind = MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_CURSOR_ACTIVE,
                        .Literal = false,
                        .Location = Call->getExprLoc()
                    };
                    return true;
                }
                return Unsupported(Call, "Only registered Miliastra authoring operations are supported in this slice.");
            }

            if (const auto* Unary = llvm::dyn_cast<clang::UnaryOperator>(Expression))
            {
                if (Unary->getOpcode() != clang::UO_LNot || !IsBooleanType(Unary->getSubExpr()->getType()))
                {
                    return Unsupported(Unary, "Only the built-in logical-not operator is supported in this slice.");
                }

                BooleanValue Operand;
                if (!Evaluate(Unary->getSubExpr(), Operand))
                {
                    return false;
                }
                if (Operand.Kind != MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL)
                {
                    if (Operand.Kind == MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_CURSOR_ACTIVE)
                    {
                        Value = BooleanValue{
                            .Kind = MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_NOT_CURSOR_ACTIVE,
                            .Literal = false,
                            .Location = Unary->getOperatorLoc()
                        };
                        return true;
                    }
                    return Unsupported(Unary, "This runtime boolean operator is not supported in this slice.");
                }
                Value = BooleanValue{
                    .Kind = MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL,
                    .Literal = !Operand.Literal,
                    .Location = Unary->getOperatorLoc()
                };
                return true;
            }

            if (const auto* Binary = llvm::dyn_cast<clang::BinaryOperator>(Expression))
            {
                if (!IsBooleanType(Binary->getLHS()->getType()) || !IsBooleanType(Binary->getRHS()->getType()))
                {
                    return Unsupported(Binary, "Boolean expressions may only combine boolean operands in this slice.");
                }

                BooleanValue Left;
                if (!Evaluate(Binary->getLHS(), Left))
                {
                    return false;
                }
                if (Left.Kind != MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL)
                {
                    return Unsupported(Binary, "A runtime query cannot be used with an operator in this slice.");
                }

                switch (Binary->getOpcode())
                {
                    case clang::BO_LAnd:
                        if (!Left.Literal)
                        {
                            Value = BooleanValue{.Kind = MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL, .Literal = false};
                            return true;
                        }
                        if (!Evaluate(Binary->getRHS(), Value))
                        {
                            return false;
                        }
                        if (Value.Kind != MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL)
                        {
                            return Unsupported(Binary, "A runtime query cannot be used with an operator in this slice.");
                        }
                        return true;

                    case clang::BO_LOr:
                        if (Left.Literal)
                        {
                            Value = BooleanValue{.Kind = MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL, .Literal = true};
                            return true;
                        }
                        if (!Evaluate(Binary->getRHS(), Value))
                        {
                            return false;
                        }
                        if (Value.Kind != MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL)
                        {
                            return Unsupported(Binary, "A runtime query cannot be used with an operator in this slice.");
                        }
                        return true;

                    case clang::BO_EQ:
                    case clang::BO_NE:
                    {
                        BooleanValue Right;
                        if (!Evaluate(Binary->getRHS(), Right))
                        {
                            return false;
                        }
                        if (Right.Kind != MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL)
                        {
                            return Unsupported(Binary, "A runtime query cannot be used with an operator in this slice.");
                        }
                        Value = BooleanValue{
                            .Kind = MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL,
                            .Literal = Binary->getOpcode() == clang::BO_EQ
                                ? Left.Literal == Right.Literal
                                : Left.Literal != Right.Literal
                        };
                        return true;
                    }

                    default:
                        return Unsupported(Binary, "Only built-in boolean &&, ||, ==, and != operators are supported.");
                }
            }

            if (const auto* Conditional = llvm::dyn_cast<clang::ConditionalOperator>(Expression))
            {
                if (!IsBooleanType(Conditional->getCond()->getType()) ||
                    !IsBooleanType(Conditional->getTrueExpr()->getType()) ||
                    !IsBooleanType(Conditional->getFalseExpr()->getType()))
                {
                    return Unsupported(Conditional, "The conditional operator requires boolean operands in this slice.");
                }

                BooleanValue Condition;
                if (!Evaluate(Conditional->getCond(), Condition))
                {
                    return false;
                }
                if (Condition.Kind != MILIASTRA_COMPILER_FRONTEND_BOOLEAN_KIND_LITERAL)
                {
                    return Unsupported(Conditional, "A runtime query cannot control a conditional expression in this slice.");
                }
                return Evaluate(Condition.Literal ? Conditional->getTrueExpr() : Conditional->getFalseExpr(), Value);
            }

            return Unsupported(Expression, "Only boolean literals, initialized local booleans, and built-in boolean operators are supported.");
        }

    private:
        [[nodiscard]] bool Unsupported(const clang::Expr* Expression, std::string_view Message)
        {
            return m_State.Fail(
                MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                Message,
                &m_Context.getSourceManager(),
                Expression->getExprLoc());
        }

        InvocationState& m_State;
        const clang::ASTContext& m_Context;
        const std::unordered_map<const clang::VarDecl*, BooleanValue>& m_Locals;
        const clang::FunctionDecl* m_CursorActiveFunction;
    };

    class SourceGraphAstConsumer final : public clang::ASTConsumer
    {
    public:
        explicit SourceGraphAstConsumer(InvocationState& State)
            : m_State(State)
        {
        }

        void HandleTranslationUnit(clang::ASTContext& Context) override
        {
            if (m_State.SawClangError)
            {
                return;
            }

            if (m_State.Request.TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_SERVER_ENTITY)
            {
                HandleServerEntity(Context);
                return;
            }

            CursorActiveOperationVisitor OperationVisitor;
            OperationVisitor.TraverseDecl(Context.getTranslationUnitDecl());
            if (OperationVisitor.GetCandidates().size() != 1U)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INTERNAL_FAILURE,
                    "The registered cursor query declaration was not available from the authoring SDK.",
                    &Context.getSourceManager());
                return;
            }
            const clang::FunctionDecl* CursorActiveFunction = OperationVisitor.GetCandidates().front();
            if (const clang::FunctionDecl* Definition = CursorActiveFunction->getDefinition(); Definition != nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "Registered authoring operations cannot be defined by source files.",
                    &Context.getSourceManager(),
                    Definition->getLocation());
                return;
            }

            std::string EntryName(m_State.Request.EntryNameUtf8, m_State.Request.EntryNameLength);
            if (EntryName.starts_with("::"))
            {
                EntryName.erase(0U, 2U);
            }

            std::vector<const clang::FunctionDecl*> Candidates;
            EntryDeclarationVisitor Visitor(EntryName, Candidates);
            Visitor.TraverseDecl(Context.getTranslationUnitDecl());

            if (Candidates.empty())
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_ENTRY_NOT_FOUND,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_ENTRY_NOT_FOUND,
                    "No function declaration matches the requested entry name.",
                    &Context.getSourceManager());
                return;
            }
            if (Candidates.size() != 1U)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_AMBIGUOUS_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_AMBIGUOUS_ENTRY,
                    "The requested entry name is ambiguous; select one unambiguous free function.",
                    &Context.getSourceManager());
                return;
            }

            const clang::FunctionDecl* Function = Candidates.front()->getDefinition();
            if (Function == nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_ENTRY_NOT_FOUND,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_ENTRY_NOT_FOUND,
                    "The requested function declaration has no definition in this translation unit.",
                    &Context.getSourceManager(),
                    Candidates.front()->getLocation());
                return;
            }

            if (llvm::isa<clang::CXXMethodDecl>(Function) ||
                Function->getTemplatedKind() != clang::FunctionDecl::TK_NonTemplate ||
                Function->isVariadic() ||
                Function->getNumParams() != 0U ||
                !IsBooleanType(Function->getReturnType()))
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "The selected entry must be a non-template free function with no parameters and a bool return type.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }

            const auto* Body = llvm::dyn_cast<clang::CompoundStmt>(Function->getBody());
            if (Body == nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                    "The selected entry must have a compound function body.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }

            std::vector<const clang::Stmt*> Statements;
            Statements.reserve(Body->size());
            for (const clang::Stmt* Statement : Body->body())
            {
                Statements.push_back(Statement);
            }

            if (Statements.empty())
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                    "The selected entry must end with a return statement.",
                    &Context.getSourceManager(),
                    Body->getBeginLoc());
                return;
            }

            const auto* Return = llvm::dyn_cast<clang::ReturnStmt>(Statements.back());
            if (Return == nullptr || Return->getRetValue() == nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                    "The selected entry must end with a value-returning return statement.",
                    &Context.getSourceManager(),
                    Statements.back()->getBeginLoc());
                return;
            }

            std::unordered_map<const clang::VarDecl*, BooleanValue> LocalBooleanValues;
            for (std::size_t Index = 0U; Index + 1U < Statements.size(); ++Index)
            {
                const auto* DeclarationStatement = llvm::dyn_cast<clang::DeclStmt>(Statements[Index]);
                if (DeclarationStatement == nullptr)
                {
                    m_State.Fail(
                        MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                        MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                        "Only initialized local bool declarations may precede the final return in this slice.",
                        &Context.getSourceManager(),
                        Statements[Index]->getBeginLoc());
                    return;
                }

                for (const clang::Decl* Declaration : DeclarationStatement->decls())
                {
                    const auto* Variable = llvm::dyn_cast<clang::VarDecl>(Declaration);
                    if (Variable == nullptr || !Variable->isLocalVarDecl() ||
                        Variable->getStorageDuration() != clang::SD_Automatic || !IsBooleanType(Variable->getType()))
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                            "Only automatic local bool variables are supported in this slice.",
                            &Context.getSourceManager(),
                            Declaration->getLocation());
                        return;
                    }
                    if (!Variable->hasInit())
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNINITIALIZED_LOCAL,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNINITIALIZED_LOCAL,
                            "A local bool must have a supported initializer before it can be used.",
                            &Context.getSourceManager(),
                            Variable->getLocation());
                        return;
                    }

                    BooleanExpressionEvaluator Evaluator(m_State, Context, LocalBooleanValues, CursorActiveFunction);
                    BooleanValue Value;
                    if (!Evaluator.Evaluate(Variable->getInit(), Value))
                    {
                        return;
                    }
                    LocalBooleanValues.emplace(Variable->getCanonicalDecl(), Value);
                }
            }

            BooleanExpressionEvaluator Evaluator(m_State, Context, LocalBooleanValues, CursorActiveFunction);
            BooleanValue Value;
            if (!Evaluator.Evaluate(Return->getRetValue(), Value))
            {
                return;
            }

            const clang::SourceLocation Location = Value.Location.isValid()
                ? Value.Location
                : Return->getRetValue()->getExprLoc();
            m_State.EmitLoweringOperation(
                MILIASTRA_COMPILER_FRONTEND_LOWERING_BOOLEAN_VALUE,
                Value.Kind,
                Value.Literal,
                0,
                0,
                {},
                Context.getSourceManager(),
                Location);
            m_State.HasBooleanReturnValue = true;
        }

    private:
        void HandleServerEntity(clang::ASTContext& Context)
        {
            std::string EventName(m_State.Request.EventNameUtf8, m_State.Request.EventNameLength);
            std::string EntryName(m_State.Request.EntryNameUtf8, m_State.Request.EntryNameLength);
            if (EntryName.starts_with("::"))
            {
                EntryName.erase(0U, 2U);
            }

            std::vector<const clang::FunctionDecl*> Candidates;
            EntryDeclarationVisitor Visitor(EntryName, Candidates);
            Visitor.TraverseDecl(Context.getTranslationUnitDecl());
            if (Candidates.empty())
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_ENTRY_NOT_FOUND,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_ENTRY_NOT_FOUND,
                    "No function declaration matches the bound Server event handler.",
                    &Context.getSourceManager());
                return;
            }
            if (Candidates.size() != 1U)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_AMBIGUOUS_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_AMBIGUOUS_ENTRY,
                    "The Server event handler binding is ambiguous; select one free function.",
                    &Context.getSourceManager(),
                    Candidates.front()->getLocation());
                return;
            }

            const clang::FunctionDecl* Function = Candidates.front()->getDefinition();
            if (Function == nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_ENTRY_NOT_FOUND,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_ENTRY_NOT_FOUND,
                    "The bound Server event handler has no definition in this translation unit.",
                    &Context.getSourceManager(),
                    Candidates.front()->getLocation());
                return;
            }
            if (EventName != "EntityCreated" && EventName != "MonitorSignal" && EventName != "TimerTriggered")
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "The Server Entity / Beyond source slice supports EntityCreated, MonitorSignal, and TimerTriggered bindings.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }
            if (llvm::isa<clang::CXXMethodDecl>(Function) ||
                Function->getTemplatedKind() != clang::FunctionDecl::TK_NonTemplate || Function->isVariadic() ||
                Function->getNumParams() != 0U || !Function->getReturnType()->isVoidType())
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "A Server event handler must be a non-template free function with signature void(); event payloads remain unused in this source slice.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }

            PrintStringOperationVisitor OperationVisitor;
            OperationVisitor.TraverseDecl(Context.getTranslationUnitDecl());
            if (OperationVisitor.GetCandidates().size() != 1U)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INTERNAL_FAILURE,
                    "The registered PrintString operation declaration was not available from the authoring SDK.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }
            const clang::FunctionDecl* PrintStringFunction = OperationVisitor.GetCandidates().front();
            if (PrintStringFunction->getDefinition() != nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "Registered authoring operations cannot be defined by source files.",
                    &Context.getSourceManager(),
                    PrintStringFunction->getDefinition()->getLocation());
                return;
            }

            PersistentIntegerOperationVisitor IntegerOperationVisitor;
            IntegerOperationVisitor.TraverseDecl(Context.getTranslationUnitDecl());
            if (IntegerOperationVisitor.GetCandidates().size() != 1U)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INTERNAL_FAILURE,
                    "The registered persistent integer operation declaration was not available from the authoring SDK.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }
            const clang::FunctionDecl* IncrementIntegerFunction = IntegerOperationVisitor.GetCandidates().front();
            if (IncrementIntegerFunction->getDefinition() != nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "Registered authoring operations cannot be defined by source files.",
                    &Context.getSourceManager(),
                    IncrementIntegerFunction->getDefinition()->getLocation());
                return;
            }

            ReadPersistentIntegerOperationVisitor ReadIntegerVisitor;
            ReadIntegerVisitor.TraverseDecl(Context.getTranslationUnitDecl());
            if (ReadIntegerVisitor.GetCandidates().size() != 1U)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INTERNAL_FAILURE,
                    "The registered persistent integer read declaration was not available from the authoring SDK.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }
            const clang::FunctionDecl* ReadIntegerFunction = ReadIntegerVisitor.GetCandidates().front();
            if (ReadIntegerFunction->getDefinition() != nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "Registered authoring operations cannot be defined by source files.",
                    &Context.getSourceManager(),
                    ReadIntegerFunction->getDefinition()->getLocation());
                return;
            }

            WritePersistentIntegerOperationVisitor WriteIntegerVisitor;
            WriteIntegerVisitor.TraverseDecl(Context.getTranslationUnitDecl());
            if (WriteIntegerVisitor.GetCandidates().size() != 1U)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INTERNAL_FAILURE,
                    "The registered persistent integer write declaration was not available from the authoring SDK.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }
            const clang::FunctionDecl* WriteIntegerFunction = WriteIntegerVisitor.GetCandidates().front();
            if (WriteIntegerFunction->getDefinition() != nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "Registered authoring operations cannot be defined by source files.",
                    &Context.getSourceManager(),
                    WriteIntegerFunction->getDefinition()->getLocation());
                return;
            }

            StartRepeatingTimerOperationVisitor TimerVisitor;
            TimerVisitor.TraverseDecl(Context.getTranslationUnitDecl());
            if (TimerVisitor.GetCandidates().size() != 1U)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INTERNAL_FAILURE,
                    "The registered StartRepeatingTimer operation declaration was not available from the authoring SDK.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }
            const clang::FunctionDecl* StartTimerFunction = TimerVisitor.GetCandidates().front();
            if (StartTimerFunction->getDefinition() != nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "Registered authoring operations cannot be defined by source files.",
                    &Context.getSourceManager(),
                    StartTimerFunction->getDefinition()->getLocation());
                return;
            }

            SpawnRandomPrefabOperationVisitor SpawnVisitor;
            SpawnVisitor.TraverseDecl(Context.getTranslationUnitDecl());
            if (SpawnVisitor.GetCandidates().size() != 1U)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INTERNAL_FAILURE,
                    "The registered SpawnRandomPrefabFromLists declaration was not available from the authoring SDK.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }
            const clang::FunctionDecl* SpawnRandomPrefabFunction = SpawnVisitor.GetCandidates().front();
            if (SpawnRandomPrefabFunction->getDefinition() != nullptr)
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_ENTRY,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_ENTRY,
                    "Registered authoring operations cannot be defined by source files.",
                    &Context.getSourceManager(),
                    SpawnRandomPrefabFunction->getDefinition()->getLocation());
                return;
            }

            const auto* Body = llvm::dyn_cast<clang::CompoundStmt>(Function->getBody());
            if (Body == nullptr || Body->body_empty())
            {
                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                    "An EntityCreated handler must contain at least one supported authoring operation.",
                    &Context.getSourceManager(),
                    Function->getLocation());
                return;
            }

            std::unordered_map<const clang::VarDecl*, std::int32_t> LocalIntegerIdentifiers;
            std::int32_t NextLocalIntegerIdentifier = 1;
            const auto GetLocalIntegerIdentifier = [&](const clang::Expr* Expression) -> std::optional<std::int32_t>
            {
                const auto* Reference = llvm::dyn_cast_or_null<clang::DeclRefExpr>(
                    Expression == nullptr ? nullptr : Expression->IgnoreParenImpCasts());
                const auto* Variable = Reference == nullptr ? nullptr : llvm::dyn_cast<clang::VarDecl>(Reference->getDecl());
                if (Variable == nullptr)
                {
                    return std::nullopt;
                }
                const auto Found = LocalIntegerIdentifiers.find(Variable->getCanonicalDecl());
                return Found == LocalIntegerIdentifiers.end() ? std::nullopt : std::optional<std::int32_t>(Found->second);
            };

            std::vector<const clang::Stmt*> Statements;
            std::function<void(const clang::Stmt*)> AppendScopedStatements = [&](const clang::Stmt* Statement)
            {
                if (const auto* Compound = llvm::dyn_cast_or_null<clang::CompoundStmt>(Statement))
                {
                    for (const clang::Stmt* Child : Compound->body())
                    {
                        AppendScopedStatements(Child);
                    }
                    return;
                }
                Statements.push_back(Statement);
            };
            for (const clang::Stmt* Statement : Body->body())
            {
                AppendScopedStatements(Statement);
            }

            for (const clang::Stmt* Statement : Statements)
            {
                if (const auto* Return = llvm::dyn_cast<clang::ReturnStmt>(Statement))
                {
                    if (Return->getRetValue() != nullptr || Statement != Statements.back())
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                            "A Server handler may use only a final return statement without a value.",
                            &Context.getSourceManager(),
                            Return->getBeginLoc());
                        return;
                    }
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_HANDLER_RETURN,
                        0U,
                        false,
                        0,
                        0,
                        {},
                        Context.getSourceManager(),
                        Return->getBeginLoc());
                    m_State.HasServerOperation = true;
                    continue;
                }

                if (const auto* Declaration = llvm::dyn_cast<clang::DeclStmt>(Statement))
                {
                    const auto* Variable = Declaration->isSingleDecl()
                        ? llvm::dyn_cast<clang::VarDecl>(Declaration->getSingleDecl()) : nullptr;
                    if (Variable == nullptr || Variable->getStorageDuration() != clang::SD_Automatic ||
                        !Variable->getType()->isSpecificBuiltinType(clang::BuiltinType::Int) ||
                        Variable->getType().isVolatileQualified() || Variable->getInit() == nullptr ||
                        NextLocalIntegerIdentifier <= 0)
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                            "Server local integers must be initialized automatic signed int variables.",
                            &Context.getSourceManager(),
                            Variable == nullptr ? Statement->getBeginLoc() : Variable->getLocation());
                        return;
                    }

                    const clang::Expr* Initializer = Variable->getInit()->IgnoreParenImpCasts();
                    const std::int32_t Identifier = NextLocalIntegerIdentifier++;
                    const std::string Name = Variable->getNameAsString();
                    if (const auto* Literal = llvm::dyn_cast<clang::IntegerLiteral>(Initializer))
                    {
                        if (!Literal->getType()->isSignedIntegerType() ||
                            Literal->getValue().getBitWidth() > 32U)
                        {
                            m_State.Fail(
                                MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                                "Server local integer initializers must fit the signed 32-bit range.",
                                &Context.getSourceManager(),
                                Literal->getExprLoc());
                            return;
                        }
                        const std::int64_t Value = Literal->getValue().getSExtValue();
                        m_State.EmitLoweringOperation(
                            MILIASTRA_COMPILER_FRONTEND_LOWERING_DECLARE_LOCAL_INTEGER,
                            0U,
                            false,
                            Identifier,
                            static_cast<std::int32_t>(Value),
                            Name,
                            Context.getSourceManager(),
                            Variable->getLocation());
                    }
                    else if (const auto SourceIdentifier = GetLocalIntegerIdentifier(Initializer))
                    {
                        m_State.EmitLoweringOperation(
                            MILIASTRA_COMPILER_FRONTEND_LOWERING_ALIAS_LOCAL_INTEGER,
                            0U,
                            false,
                            Identifier,
                            *SourceIdentifier,
                            Name,
                            Context.getSourceManager(),
                            Variable->getLocation());
                    }
                    else if (const auto* ReadCall = llvm::dyn_cast<clang::CallExpr>(Initializer))
                    {
                        const clang::FunctionDecl* ReadCallee = ReadCall->getDirectCallee();
                        const auto* PersistentName = ReadCall->getNumArgs() == 2U
                            ? llvm::dyn_cast<clang::StringLiteral>(ReadCall->getArg(0U)->IgnoreParenImpCasts()) : nullptr;
                        const auto* DefaultValue = ReadCall->getNumArgs() == 2U
                            ? llvm::dyn_cast<clang::IntegerLiteral>(ReadCall->getArg(1U)->IgnoreParenImpCasts()) : nullptr;
                        if (ReadCallee == nullptr || ReadCallee->getCanonicalDecl() != ReadIntegerFunction->getCanonicalDecl() ||
                            PersistentName == nullptr || PersistentName->getBytes().empty() || PersistentName->getBytes().contains('\0') ||
                            DefaultValue == nullptr || !DefaultValue->getType()->isSignedIntegerType() ||
                            DefaultValue->getValue().getBitWidth() > 32U)
                        {
                            m_State.Fail(
                                MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                                "A Server local initializer must be a signed int literal, another initialized local, or ReadPersistentInteger(name, signedIntLiteral).",
                                &Context.getSourceManager(),
                                Initializer->getExprLoc());
                            return;
                        }
                        const std::int64_t Value = DefaultValue->getValue().getSExtValue();
                        if (Value < std::numeric_limits<std::int32_t>::min() || Value > std::numeric_limits<std::int32_t>::max())
                        {
                            m_State.Fail(
                                MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                                "The persistent integer default must fit the signed 32-bit range.",
                                &Context.getSourceManager(),
                                DefaultValue->getExprLoc());
                            return;
                        }
                        const llvm::StringRef PersistentText = PersistentName->getBytes();
                        m_State.EmitLoweringOperation(
                            MILIASTRA_COMPILER_FRONTEND_LOWERING_DECLARE_LOCAL_INTEGER,
                            0U,
                            true,
                            Identifier,
                            static_cast<std::int32_t>(Value),
                            Name,
                            Context.getSourceManager(),
                            Variable->getLocation(),
                            std::string_view(PersistentText.data(), PersistentText.size()));
                    }
                    else
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "A Server local initializer must be a signed int literal, another initialized local, or ReadPersistentInteger(name, signedIntLiteral).",
                            &Context.getSourceManager(),
                            Initializer->getExprLoc());
                        return;
                    }
                    LocalIntegerIdentifiers.emplace(Variable->getCanonicalDecl(), Identifier);
                    m_State.HasServerOperation = true;
                    continue;
                }

                if (const auto* Assignment = llvm::dyn_cast<clang::BinaryOperator>(Statement))
                {
                    if (Assignment->getOpcode() == clang::BO_Assign || Assignment->getOpcode() == clang::BO_AddAssign)
                    {
                        const auto TargetIdentifier = GetLocalIntegerIdentifier(Assignment->getLHS());
                        const clang::Expr* ValueExpression = Assignment->getRHS()->IgnoreParenImpCasts();
                        const auto* Addition = Assignment->getOpcode() == clang::BO_Assign
                            ? llvm::dyn_cast<clang::BinaryOperator>(ValueExpression) : nullptr;
                        const clang::Expr* AmountExpression = Assignment->getOpcode() == clang::BO_AddAssign
                            ? ValueExpression : Addition != nullptr && Addition->getOpcode() == clang::BO_Add &&
                                GetLocalIntegerIdentifier(Addition->getLHS()) == TargetIdentifier
                                    ? Addition->getRHS()->IgnoreParenImpCasts() : nullptr;
                        if (AmountExpression == nullptr && Addition != nullptr && Addition->getOpcode() == clang::BO_Add &&
                            GetLocalIntegerIdentifier(Addition->getRHS()) == TargetIdentifier)
                        {
                            AmountExpression = Addition->getLHS()->IgnoreParenImpCasts();
                        }
                        const auto* AmountLiteral = llvm::dyn_cast_or_null<clang::IntegerLiteral>(AmountExpression);
                        if (!TargetIdentifier.has_value() || AmountLiteral == nullptr ||
                            !AmountLiteral->getType()->isSignedIntegerType())
                        {
                            m_State.Fail(
                                MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                                "Server integer assignment currently supports local += signedIntLiteral or local = local + signedIntLiteral.",
                                &Context.getSourceManager(),
                                Assignment->getOperatorLoc());
                            return;
                        }
                        const std::int64_t Amount = AmountLiteral->getValue().getSExtValue();
                        if (Amount < std::numeric_limits<std::int32_t>::min() || Amount > std::numeric_limits<std::int32_t>::max())
                        {
                            m_State.Fail(
                                MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                                "The Server local integer update must fit the signed 32-bit range.",
                                &Context.getSourceManager(),
                                AmountLiteral->getExprLoc());
                            return;
                        }
                        m_State.EmitLoweringOperation(
                            MILIASTRA_COMPILER_FRONTEND_LOWERING_ADD_LOCAL_INTEGER,
                            0U,
                            false,
                            *TargetIdentifier,
                            static_cast<std::int32_t>(Amount),
                            {},
                            Context.getSourceManager(),
                            Assignment->getExprLoc());
                        m_State.HasServerOperation = true;
                        continue;
                    }
                }

                if (const auto* Loop = llvm::dyn_cast<clang::ForStmt>(Statement))
                {
                    const auto* Initialization = llvm::dyn_cast_or_null<clang::DeclStmt>(Loop->getInit());
                    const clang::VarDecl* InductionVariable = nullptr;
                    if (Initialization != nullptr && Initialization->isSingleDecl())
                    {
                        InductionVariable = llvm::dyn_cast<clang::VarDecl>(Initialization->getSingleDecl());
                    }
                    const auto* InitialValue = InductionVariable == nullptr
                        ? nullptr
                        : llvm::dyn_cast_or_null<clang::IntegerLiteral>(
                            InductionVariable->getInit() == nullptr ? nullptr :
                                InductionVariable->getInit()->IgnoreParenImpCasts());
                    const auto* Comparison = llvm::dyn_cast_or_null<clang::BinaryOperator>(
                        Loop->getCond() == nullptr ? nullptr : Loop->getCond()->IgnoreParenImpCasts());
                    const auto* ComparisonVariable = Comparison == nullptr
                        ? nullptr
                        : llvm::dyn_cast<clang::DeclRefExpr>(Comparison->getLHS()->IgnoreParenImpCasts());
                    const auto* Bound = Comparison == nullptr
                        ? nullptr
                        : llvm::dyn_cast<clang::IntegerLiteral>(Comparison->getRHS()->IgnoreParenImpCasts());
                    const auto* Increment = llvm::dyn_cast_or_null<clang::UnaryOperator>(
                        Loop->getInc() == nullptr ? nullptr : Loop->getInc()->IgnoreParenImpCasts());
                    const auto* IncrementVariable = Increment == nullptr
                        ? nullptr
                        : llvm::dyn_cast<clang::DeclRefExpr>(Increment->getSubExpr()->IgnoreParenImpCasts());
                    const auto* LoopBody = llvm::dyn_cast<clang::CompoundStmt>(Loop->getBody());
                    const clang::Stmt* TransferStatement = nullptr;
                    const clang::Stmt* BodyStatement = nullptr;
                    if (LoopBody != nullptr && LoopBody->size() == 1U)
                    {
                        BodyStatement = *LoopBody->body_begin();
                        if (llvm::isa<clang::BreakStmt>(BodyStatement) || llvm::isa<clang::ContinueStmt>(BodyStatement))
                        {
                            TransferStatement = BodyStatement;
                            BodyStatement = nullptr;
                        }
                    }
                    else if (LoopBody != nullptr && LoopBody->size() == 2U)
                    {
                        const auto BodyIterator = LoopBody->body_begin();
                        BodyStatement = *BodyIterator;
                        TransferStatement = *std::next(BodyIterator);
                    }
                    const bool HasBreak = llvm::isa_and_nonnull<clang::BreakStmt>(TransferStatement);
                    const bool HasContinue = llvm::isa_and_nonnull<clang::ContinueStmt>(TransferStatement);
                    const auto* BodyExpression = llvm::dyn_cast_or_null<clang::Expr>(BodyStatement);
                    const auto* BodyCall = BodyExpression == nullptr
                        ? nullptr
                        : llvm::dyn_cast<clang::CallExpr>(BodyExpression->IgnoreParenImpCasts());
                    const clang::FunctionDecl* BodyCallee = BodyCall == nullptr ? nullptr : BodyCall->getDirectCallee();
                    const auto* Message = BodyCall != nullptr && BodyCall->getNumArgs() == 1U
                        ? llvm::dyn_cast<clang::StringLiteral>(BodyCall->getArg(0U)->IgnoreParenImpCasts())
                        : nullptr;
                    const auto* PersistentName = BodyCall != nullptr && BodyCall->getNumArgs() == 2U
                        ? llvm::dyn_cast<clang::StringLiteral>(BodyCall->getArg(0U)->IgnoreParenImpCasts())
                        : nullptr;
                    const auto* LoopValueReference = BodyCall != nullptr && BodyCall->getNumArgs() == 2U
                        ? llvm::dyn_cast<clang::DeclRefExpr>(BodyCall->getArg(1U)->IgnoreParenImpCasts())
                        : nullptr;
                    const bool IsPrintAction = BodyCallee != nullptr &&
                        BodyCallee->getCanonicalDecl() == PrintStringFunction->getCanonicalDecl() &&
                        Message != nullptr && !Message->getBytes().contains('\0');
                    const bool IsPersistentIndexWrite = BodyCallee != nullptr &&
                        BodyCallee->getCanonicalDecl() == WriteIntegerFunction->getCanonicalDecl() &&
                        PersistentName != nullptr && !PersistentName->getBytes().empty() &&
                        !PersistentName->getBytes().contains('\0') && LoopValueReference != nullptr &&
                        LoopValueReference->getDecl() == InductionVariable;
                    if (Initialization == nullptr || InductionVariable == nullptr || InitialValue == nullptr ||
                        !InductionVariable->getType()->isSignedIntegerType() ||
                        InductionVariable->getType()->isBooleanType() || InitialValue->getValue().getBitWidth() > 32U ||
                        Comparison == nullptr || Comparison->getOpcode() != clang::BO_LT ||
                        ComparisonVariable == nullptr || ComparisonVariable->getDecl() != InductionVariable ||
                        Bound == nullptr || Bound->getValue().getBitWidth() > 32U ||
                        Increment == nullptr ||
                        (Increment->getOpcode() != clang::UO_PreInc && Increment->getOpcode() != clang::UO_PostInc) ||
                        IncrementVariable == nullptr || IncrementVariable->getDecl() != InductionVariable ||
                        (BodyCall == nullptr && TransferStatement == nullptr) ||
                        (BodyCall != nullptr && !IsPrintAction && !IsPersistentIndexWrite) ||
                        (TransferStatement != nullptr && !HasBreak && !HasContinue))
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                            "This Server counted loop requires one initialized signed integer, i < literal, ++i or i++, and one PrintString call or WritePersistentInteger(name, i), with an optional final break or continue.",
                            &Context.getSourceManager(),
                            Loop->getForLoc());
                        return;
                    }

                    const std::int64_t Start = InitialValue->getValue().getSExtValue();
                    const std::int64_t ExclusiveBound = Bound->getValue().getSExtValue();
                    if (Start < 0 || Start > std::numeric_limits<std::int32_t>::max() ||
                        ExclusiveBound < 0 || ExclusiveBound > std::numeric_limits<std::int32_t>::max())
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "Server counted loop bounds must be nonnegative signed 32-bit literals.",
                            &Context.getSourceManager(),
                            Loop->getForLoc());
                        return;
                    }

                    const std::int32_t InclusiveEnd = static_cast<std::int32_t>(ExclusiveBound - 1);
                    const std::optional<std::int32_t> LoopValueIdentifier = IsPersistentIndexWrite
                        ? std::optional<std::int32_t>(NextLocalIntegerIdentifier++) : std::nullopt;
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_BEGIN_COUNTED_LOOP,
                        0U,
                        false,
                        static_cast<std::int32_t>(Start),
                        InclusiveEnd,
                        {},
                        Context.getSourceManager(),
                        Loop->getForLoc(),
                        {},
                        LoopValueIdentifier.value_or(0));
                    if (IsPrintAction)
                    {
                        const llvm::StringRef LoopMessage = Message->getBytes();
                        m_State.EmitLoweringOperation(
                            MILIASTRA_COMPILER_FRONTEND_LOWERING_PRINT_STRING,
                            0U,
                            false,
                            0,
                            0,
                            std::string_view(LoopMessage.data(), LoopMessage.size()),
                            Context.getSourceManager(),
                            BodyCall->getExprLoc());
                    }
                    else if (IsPersistentIndexWrite)
                    {
                        const llvm::StringRef VariableName = PersistentName->getBytes();
                        m_State.EmitLoweringOperation(
                            MILIASTRA_COMPILER_FRONTEND_LOWERING_WRITE_LOCAL_INTEGER,
                            0U,
                            false,
                            *LoopValueIdentifier,
                            0,
                            std::string_view(VariableName.data(), VariableName.size()),
                            Context.getSourceManager(),
                            BodyCall->getExprLoc());
                    }
                    const std::int32_t Transfer = HasBreak
                        ? MILIASTRA_COMPILER_FRONTEND_LOOP_TRANSFER_BREAK
                        : HasContinue
                            ? MILIASTRA_COMPILER_FRONTEND_LOOP_TRANSFER_CONTINUE
                            : MILIASTRA_COMPILER_FRONTEND_LOOP_TRANSFER_NONE;
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_END_COUNTED_LOOP,
                        0U,
                        false,
                        Transfer,
                        0,
                        {},
                        Context.getSourceManager(),
                        TransferStatement == nullptr ? Loop->getEndLoc() : TransferStatement->getBeginLoc());
                    m_State.HasServerOperation = true;
                    continue;
                }

                if (const auto* Branch = llvm::dyn_cast<clang::IfStmt>(Statement))
                {
                    const clang::CallExpr* ContinuationCall = nullptr;
                    if (Statement != Statements.back())
                    {
                        const auto BranchIterator = std::find(Statements.begin(), Statements.end(), Statement);
                        const auto NextIterator = BranchIterator == Statements.end() ? BranchIterator : std::next(BranchIterator);
                        const auto* TrailingReturn = NextIterator == Statements.end()
                            ? nullptr : llvm::dyn_cast<clang::ReturnStmt>(*NextIterator);
                        if (TrailingReturn != nullptr && TrailingReturn->getRetValue() == nullptr &&
                            std::next(NextIterator) == Statements.end())
                        {
                        }
                        else
                        {
                            const auto* ContinuationExpression = NextIterator == Statements.end()
                                ? nullptr : llvm::dyn_cast<clang::Expr>(*NextIterator);
                            ContinuationCall = ContinuationExpression == nullptr
                                ? nullptr
                                : llvm::dyn_cast<clang::CallExpr>(ContinuationExpression->IgnoreParenImpCasts());
                            const clang::FunctionDecl* ContinuationCallee = ContinuationCall == nullptr
                                ? nullptr : ContinuationCall->getDirectCallee();
                            const clang::Expr* ContinuationArgument = ContinuationCall != nullptr && ContinuationCall->getNumArgs() == 1U
                                ? ContinuationCall->getArg(0U)->IgnoreParenImpCasts() : nullptr;
                            const auto* ContinuationMessage = llvm::dyn_cast_or_null<clang::StringLiteral>(ContinuationArgument);
                            if (NextIterator == Statements.end() || std::next(NextIterator) != Statements.end() ||
                                ContinuationCallee == nullptr || ContinuationCallee->getCanonicalDecl() != PrintStringFunction->getCanonicalDecl() ||
                                ContinuationMessage == nullptr || ContinuationMessage->getBytes().contains('\0'))
                            {
                                m_State.Fail(
                                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                                    "A persistent integer branch may be followed by one PrintString call or a final return in this handler slice.",
                                    &Context.getSourceManager(),
                                    Branch->getIfLoc());
                                return;
                            }
                        }
                    }

                    const auto* Comparison = llvm::dyn_cast<clang::BinaryOperator>(
                        Branch->getCond()->IgnoreParenImpCasts());
                    const clang::Expr* ComparisonValue = Comparison == nullptr
                        ? nullptr : Comparison->getLHS()->IgnoreParenImpCasts();
                    const auto LocalIdentifier = GetLocalIntegerIdentifier(ComparisonValue);
                    const auto* ReadCall = Comparison == nullptr
                        ? nullptr
                        : LocalIdentifier.has_value() ? nullptr : llvm::dyn_cast<clang::CallExpr>(ComparisonValue);
                    const clang::FunctionDecl* ReadCallee = ReadCall == nullptr ? nullptr : ReadCall->getDirectCallee();
                    const auto* Name = ReadCall != nullptr && ReadCall->getNumArgs() == 2U
                        ? llvm::dyn_cast<clang::StringLiteral>(ReadCall->getArg(0U)->IgnoreParenImpCasts())
                        : nullptr;
                    const auto* InitialValue = ReadCall != nullptr && ReadCall->getNumArgs() == 2U
                        ? llvm::dyn_cast<clang::IntegerLiteral>(ReadCall->getArg(1U)->IgnoreParenImpCasts())
                        : nullptr;
                    const auto* Threshold = Comparison == nullptr
                        ? nullptr
                        : llvm::dyn_cast<clang::IntegerLiteral>(Comparison->getRHS()->IgnoreParenImpCasts());
                    const bool IsPersistentRead = ReadCall != nullptr && ReadCallee != nullptr &&
                        ReadCallee->getCanonicalDecl() == ReadIntegerFunction->getCanonicalDecl() &&
                        Name != nullptr && !Name->getBytes().empty() && !Name->getBytes().contains('\0') &&
                        InitialValue != nullptr && InitialValue->getType()->isSignedIntegerType() &&
                        InitialValue->getValue().getBitWidth() <= 32U;
                    if (Comparison == nullptr || Comparison->getOpcode() != clang::BO_GT ||
                        (!LocalIdentifier.has_value() && !IsPersistentRead) || Threshold == nullptr ||
                        !Threshold->getType()->isSignedIntegerType() || Threshold->getValue().getBitWidth() > 32U)
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "This Server branch requires an initialized local or ReadPersistentInteger(\"name\", signedIntLiteral) compared with a signed int literal.",
                            &Context.getSourceManager(),
                            Branch->getCond()->getExprLoc());
                        return;
                    }

                    struct BranchArm final
                    {
                        const clang::CallExpr* Call = nullptr;
                        const clang::ReturnStmt* Return = nullptr;
                    };
                    auto GetArm = [](const clang::Stmt* Arm) -> BranchArm
                    {
                        const auto* Compound = llvm::dyn_cast_or_null<clang::CompoundStmt>(Arm);
                        const clang::Stmt* Body = nullptr;
                        if (Compound != nullptr)
                        {
                            if (Compound->size() != 1U)
                            {
                                return {};
                            }
                            Body = *Compound->body_begin();
                        }
                        else
                        {
                            Body = Arm;
                        }
                        if (const auto* Return = llvm::dyn_cast_or_null<clang::ReturnStmt>(Body))
                        {
                            return Return->getRetValue() == nullptr ? BranchArm{.Return = Return} : BranchArm{};
                        }
                        const auto* Expression = llvm::dyn_cast_or_null<clang::Expr>(Body);
                        return BranchArm{.Call = Expression == nullptr
                            ? nullptr
                            : llvm::dyn_cast<clang::CallExpr>(Expression->IgnoreParenImpCasts())};
                    };
                    const BranchArm TrueArm = GetArm(Branch->getThen());
                    const BranchArm FalseArm = GetArm(Branch->getElse());
                    const clang::CallExpr* TrueCall = TrueArm.Call;
                    const clang::CallExpr* FalseCall = FalseArm.Call;
                    const auto* TrueCallee = TrueCall == nullptr ? nullptr : TrueCall->getDirectCallee();
                    const auto* FalseCallee = FalseCall == nullptr ? nullptr : FalseCall->getDirectCallee();
                    const auto* TrueMessage = TrueCall != nullptr && TrueCall->getNumArgs() == 1U
                        ? llvm::dyn_cast<clang::StringLiteral>(TrueCall->getArg(0U)->IgnoreParenImpCasts())
                        : nullptr;
                    const auto* FalseMessage = FalseCall != nullptr && FalseCall->getNumArgs() == 1U
                        ? llvm::dyn_cast<clang::StringLiteral>(FalseCall->getArg(0U)->IgnoreParenImpCasts())
                        : nullptr;
                    const bool IsTruePrint = TrueCallee != nullptr &&
                        TrueCallee->getCanonicalDecl() == PrintStringFunction->getCanonicalDecl() &&
                        TrueMessage != nullptr && !TrueMessage->getBytes().contains('\0');
                    const bool IsFalsePrint = FalseCallee != nullptr &&
                        FalseCallee->getCanonicalDecl() == PrintStringFunction->getCanonicalDecl() &&
                        FalseMessage != nullptr && !FalseMessage->getBytes().contains('\0');
                    if ((TrueArm.Return == nullptr && !IsTruePrint) ||
                        (FalseArm.Return == nullptr && !IsFalsePrint) ||
                        (Branch->getElse() == nullptr))
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                            "Each Server branch arm must contain one PrintString call or a valueless return, and an else arm is required.",
                            &Context.getSourceManager(),
                            Branch->getIfLoc());
                        return;
                    }

                    if (ContinuationCall != nullptr && TrueArm.Return != nullptr && FalseArm.Return != nullptr)
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                            "A continuation after a branch is unreachable when both arms return.",
                            &Context.getSourceManager(),
                            ContinuationCall->getExprLoc());
                        return;
                    }

                    const std::int64_t SignedInitialValue = IsPersistentRead
                        ? InitialValue->getValue().getSExtValue() : 0;
                    const std::int64_t SignedThreshold = Threshold->getValue().getSExtValue();
                    if (SignedInitialValue < std::numeric_limits<std::int32_t>::min() ||
                        SignedInitialValue > std::numeric_limits<std::int32_t>::max() ||
                        SignedThreshold < std::numeric_limits<std::int32_t>::min() ||
                        SignedThreshold > std::numeric_limits<std::int32_t>::max())
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "The persistent integer branch values must fit the signed 32-bit Server range.",
                            &Context.getSourceManager(),
                            Branch->getCond()->getExprLoc());
                        return;
                    }

                    const clang::VarDecl* LocalVariable = nullptr;
                    if (LocalIdentifier.has_value())
                    {
                        const auto* Reference = llvm::dyn_cast<clang::DeclRefExpr>(ComparisonValue);
                        LocalVariable = Reference == nullptr ? nullptr : llvm::dyn_cast<clang::VarDecl>(Reference->getDecl());
                    }
                    const llvm::StringRef VariableName = IsPersistentRead
                        ? Name->getBytes() : llvm::StringRef(LocalVariable->getName());
                    const llvm::StringRef TrueText = TrueMessage == nullptr ? llvm::StringRef() : TrueMessage->getBytes();
                    const llvm::StringRef FalseText = FalseMessage == nullptr ? llvm::StringRef() : FalseMessage->getBytes();
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_BEGIN_INTEGER_GREATER_BRANCH,
                        0U,
                        false,
                        static_cast<std::int32_t>(SignedInitialValue),
                        static_cast<std::int32_t>(SignedThreshold),
                        std::string_view(VariableName.data(), VariableName.size()),
                        Context.getSourceManager(),
                        Branch->getIfLoc(),
                        {},
                        LocalIdentifier.value_or(0));
                    m_State.EmitLoweringOperation(
                        TrueArm.Return == nullptr
                            ? MILIASTRA_COMPILER_FRONTEND_LOWERING_PRINT_STRING
                            : MILIASTRA_COMPILER_FRONTEND_LOWERING_BRANCH_RETURN,
                        0U,
                        false,
                        0,
                        0,
                        std::string_view(TrueText.data(), TrueText.size()),
                        Context.getSourceManager(),
                        TrueArm.Return == nullptr ? TrueCall->getExprLoc() : TrueArm.Return->getBeginLoc());
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_BRANCH_ELSE,
                        0U,
                        false,
                        0,
                        0,
                        {},
                        Context.getSourceManager(),
                        Branch->getElseLoc());
                    m_State.EmitLoweringOperation(
                        FalseArm.Return == nullptr
                            ? MILIASTRA_COMPILER_FRONTEND_LOWERING_PRINT_STRING
                            : MILIASTRA_COMPILER_FRONTEND_LOWERING_BRANCH_RETURN,
                        0U,
                        false,
                        0,
                        0,
                        std::string_view(FalseText.data(), FalseText.size()),
                        Context.getSourceManager(),
                        FalseArm.Return == nullptr ? FalseCall->getExprLoc() : FalseArm.Return->getBeginLoc());
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_END_BRANCH,
                        0U,
                        false,
                        (ContinuationCall != nullptr ? (TrueArm.Return == nullptr ? 1 : 0) |
                            (FalseArm.Return == nullptr ? 2 : 0) : 0),
                        0,
                        {},
                        Context.getSourceManager(),
                        Branch->getEndLoc());
                    m_State.HasServerOperation = true;
                    continue;
                }

                const auto* Expression = llvm::dyn_cast<clang::Expr>(Statement);
                const auto* Call = Expression == nullptr
                    ? nullptr
                    : llvm::dyn_cast<clang::CallExpr>(Expression->IgnoreParenImpCasts());
                const clang::FunctionDecl* Callee = Call == nullptr ? nullptr : Call->getDirectCallee();
                if (Call == nullptr || Callee == nullptr)
                {
                    m_State.Fail(
                        MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                        MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                        "This Server handler statement is outside the supported authoring calls, initialized local integer operations, counted loop, and persistent integer branch forms.",
                        &Context.getSourceManager(),
                        Statement->getBeginLoc());
                    return;
                }

                if (Callee->getCanonicalDecl() == PrintStringFunction->getCanonicalDecl())
                {
                    const clang::Expr* Argument = Call->getNumArgs() == 1U
                        ? Call->getArg(0U)->IgnoreParenImpCasts() : nullptr;
                    const auto* String = llvm::dyn_cast_or_null<clang::StringLiteral>(Argument);
                    if (String == nullptr || String->getBytes().contains('\0'))
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "PrintString requires a string literal without embedded NUL bytes in this slice.",
                            &Context.getSourceManager(),
                            Call->getExprLoc());
                        return;
                    }

                    const llvm::StringRef Message = String->getBytes();
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_PRINT_STRING,
                        0U,
                        false,
                        0,
                        0,
                        std::string_view(Message.data(), Message.size()),
                        Context.getSourceManager(),
                        Call->getExprLoc());
                    m_State.HasServerOperation = true;
                    continue;
                }

                if (Callee->getCanonicalDecl() == StartTimerFunction->getCanonicalDecl())
                {
                    const auto* Name = Call->getNumArgs() == 1U
                        ? llvm::dyn_cast<clang::StringLiteral>(Call->getArg(0U)->IgnoreParenImpCasts())
                        : nullptr;
                    if (Name == nullptr || Name->getBytes().empty() || Name->getBytes().contains('\0'))
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "StartRepeatingTimer requires a nonempty string literal timer name.",
                            &Context.getSourceManager(),
                            Call->getExprLoc());
                        return;
                    }

                    const llvm::StringRef TimerName = Name->getBytes();
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_START_REPEATING_TIMER,
                        0U,
                        false,
                        0,
                        0,
                        std::string_view(TimerName.data(), TimerName.size()),
                        Context.getSourceManager(),
                        Call->getExprLoc());
                    m_State.HasServerOperation = true;
                    continue;
                }

                if (Callee->getCanonicalDecl() == SpawnRandomPrefabFunction->getCanonicalDecl())
                {
                    const auto* PrefabListName = Call->getNumArgs() == 2U
                        ? llvm::dyn_cast<clang::StringLiteral>(Call->getArg(0U)->IgnoreParenImpCasts())
                        : nullptr;
                    const auto* SpawnPointListName = Call->getNumArgs() == 2U
                        ? llvm::dyn_cast<clang::StringLiteral>(Call->getArg(1U)->IgnoreParenImpCasts())
                        : nullptr;
                    const auto IsValidListName = [](const clang::StringLiteral* Name)
                    {
                        if (Name == nullptr || Name->getBytes().empty() || Name->getBytes().contains('\0'))
                        {
                            return false;
                        }
                        return std::all_of(Name->getBytes().begin(), Name->getBytes().end(), [](unsigned char Character)
                        {
                            return (Character >= 'a' && Character <= 'z') ||
                                (Character >= 'A' && Character <= 'Z') ||
                                (Character >= '0' && Character <= '9') || Character == '_' || Character == ' ';
                        });
                    };
                    if (!IsValidListName(PrefabListName) || !IsValidListName(SpawnPointListName))
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "SpawnRandomPrefabFromLists requires two nonempty string literal graph-variable names.",
                            &Context.getSourceManager(),
                            Call->getExprLoc());
                        return;
                    }

                    const llvm::StringRef PrefabName = PrefabListName->getBytes();
                    const llvm::StringRef SpawnPointName = SpawnPointListName->getBytes();
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_SPAWN_RANDOM_PREFAB_FROM_LISTS,
                        0U,
                        false,
                        0,
                        0,
                        std::string_view(PrefabName.data(), PrefabName.size()),
                        Context.getSourceManager(),
                        Call->getExprLoc(),
                        std::string_view(SpawnPointName.data(), SpawnPointName.size()));
                    m_State.HasServerOperation = true;
                    continue;
                }

                if (Callee->getCanonicalDecl() == IncrementIntegerFunction->getCanonicalDecl())
                {
                    const auto* Name = Call->getNumArgs() == 3U
                        ? llvm::dyn_cast<clang::StringLiteral>(Call->getArg(0U)->IgnoreParenImpCasts()) : nullptr;
                    const auto* InitialValue = Call->getNumArgs() == 3U
                        ? llvm::dyn_cast<clang::IntegerLiteral>(Call->getArg(1U)->IgnoreParenImpCasts()) : nullptr;
                    if (Name == nullptr || Name->getBytes().empty() || Name->getBytes().contains('\0') ||
                        InitialValue == nullptr || !InitialValue->getType()->isSignedIntegerType() ||
                        InitialValue->getValue().getBitWidth() > 32U)
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "IncrementPersistentInteger requires a nonempty string literal name and a signed 32-bit integer literal default.",
                            &Context.getSourceManager(),
                            Call->getExprLoc());
                        return;
                    }

                    const clang::Expr* AmountExpression = Call->getArg(2U)->IgnoreParenImpCasts();
                    clang::Expr::EvalResult AmountResult;
                    if (!AmountExpression->getType()->isSignedIntegerType() ||
                        AmountExpression->EvaluateAsInt(AmountResult, Context) == false ||
                        AmountResult.Val.getInt().getBitWidth() > 64U)
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "IncrementPersistentInteger requires an optional signed 32-bit integer constant amount.",
                            &Context.getSourceManager(),
                            AmountExpression->getExprLoc());
                        return;
                    }
                    const std::int64_t SignedAmount = AmountResult.Val.getInt().getSExtValue();
                    if (SignedAmount < std::numeric_limits<std::int32_t>::min() ||
                        SignedAmount > std::numeric_limits<std::int32_t>::max())
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "The persistent integer increment amount is outside the signed 32-bit Server range.",
                            &Context.getSourceManager(),
                            AmountExpression->getExprLoc());
                        return;
                    }
                    const std::int64_t SignedInitialValue = InitialValue->getValue().getSExtValue();
                    if (SignedInitialValue < std::numeric_limits<std::int32_t>::min() ||
                        SignedInitialValue > std::numeric_limits<std::int32_t>::max())
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "The persistent integer default is outside the signed 32-bit Server range.",
                            &Context.getSourceManager(),
                            Call->getArg(1U)->getExprLoc());
                        return;
                    }
                    const llvm::StringRef VariableName = Name->getBytes();
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_INCREMENT_PERSISTENT_INTEGER,
                        0U,
                        false,
                        static_cast<std::int32_t>(SignedInitialValue),
                        static_cast<std::int32_t>(SignedAmount),
                        std::string_view(VariableName.data(), VariableName.size()),
                        Context.getSourceManager(),
                        Call->getExprLoc());
                    m_State.HasServerOperation = true;
                    continue;
                }

                if (Callee->getCanonicalDecl() == WriteIntegerFunction->getCanonicalDecl())
                {
                    const auto* Name = Call->getNumArgs() == 2U
                        ? llvm::dyn_cast<clang::StringLiteral>(Call->getArg(0U)->IgnoreParenImpCasts()) : nullptr;
                    const auto ValueIdentifier = Call->getNumArgs() == 2U
                        ? GetLocalIntegerIdentifier(Call->getArg(1U)) : std::nullopt;
                    if (Name == nullptr || Name->getBytes().empty() || Name->getBytes().contains('\0') ||
                        !ValueIdentifier.has_value())
                    {
                        m_State.Fail(
                            MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_EXPRESSION,
                            MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_EXPRESSION,
                            "WritePersistentInteger requires a nonempty persistent name and an initialized local integer.",
                            &Context.getSourceManager(),
                            Call->getExprLoc());
                        return;
                    }
                    const llvm::StringRef VariableName = Name->getBytes();
                    m_State.EmitLoweringOperation(
                        MILIASTRA_COMPILER_FRONTEND_LOWERING_WRITE_LOCAL_INTEGER,
                        0U,
                        false,
                        *ValueIdentifier,
                        0,
                        std::string_view(VariableName.data(), VariableName.size()),
                        Context.getSourceManager(),
                        Call->getExprLoc());
                    m_State.HasServerOperation = true;
                    continue;
                }

                m_State.Fail(
                    MILIASTRA_COMPILER_FRONTEND_STATUS_UNSUPPORTED_STATEMENT,
                    MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_UNSUPPORTED_STATEMENT,
                    "This Server handler statement is outside the supported authoring calls, initialized local integer operations, counted loop, and persistent integer branch forms.",
                    &Context.getSourceManager(),
                    Call->getExprLoc());
                return;
            }
        }

        InvocationState& m_State;
    };

    class InputFileTracker final : public clang::PPCallbacks
    {
    public:
        explicit InputFileTracker(InvocationState& State)
            : m_State(State)
        {
        }

        void InclusionDirective(
            clang::SourceLocation,
            const clang::Token&,
            llvm::StringRef,
            bool,
            clang::CharSourceRange,
            clang::OptionalFileEntryRef File,
            llvm::StringRef,
            llvm::StringRef,
            const clang::Module*,
            bool,
            clang::SrcMgr::CharacteristicKind) override
        {
            if (File.has_value())
            {
                m_State.RecordInputFile(File->getName());
            }
        }

    private:
        InvocationState& m_State;
    };

    class SourceGraphFrontendAction final : public clang::ASTFrontendAction
    {
    public:
        explicit SourceGraphFrontendAction(InvocationState& State)
            : m_State(State)
            , m_DiagnosticConsumer(State)
        {
        }

        bool BeginSourceFileAction(clang::CompilerInstance& Compiler) override
        {
            Compiler.getDiagnostics().setClient(&m_DiagnosticConsumer, false);
            return clang::ASTFrontendAction::BeginSourceFileAction(Compiler);
        }

        std::unique_ptr<clang::ASTConsumer> CreateASTConsumer(
            clang::CompilerInstance& Compiler,
            llvm::StringRef) override
        {
            Compiler.getPreprocessor().addPPCallbacks(std::make_unique<InputFileTracker>(m_State));
            return std::make_unique<SourceGraphAstConsumer>(m_State);
        }

    private:
        InvocationState& m_State;
        ClangDiagnosticConsumer m_DiagnosticConsumer;
    };

    [[nodiscard]] std::string PathToUtf8(const std::filesystem::path& Path)
    {
        const std::u8string Utf8Path = Path.u8string();
        return std::string(reinterpret_cast<const char*>(Utf8Path.data()), Utf8Path.size());
    }

    [[nodiscard]] std::filesystem::path GetResourceDirectory()
    {
        std::array<wchar_t, 32768U> ModulePath{};
        HMODULE Module = nullptr;
        if (!GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&MiliastraCompilerFrontend_GetApiVersion),
                &Module))
        {
            return {};
        }

        const DWORD PathLength = GetModuleFileNameW(Module, ModulePath.data(), static_cast<DWORD>(ModulePath.size()));
        if (PathLength == 0U || PathLength >= ModulePath.size())
        {
            return {};
        }

        return std::filesystem::path(std::wstring_view(ModulePath.data(), PathLength)).parent_path() /
            L"lib" / L"clang" / std::to_wstring(MILIASTRA_CLANG_RESOURCE_MAJOR);
    }

    [[nodiscard]] bool ContainsNullByte(const char* Data, std::size_t Length)
    {
        return std::find(Data, Data + Length, '\0') != Data + Length;
    }
}

extern "C" uint32_t MILIASTRA_COMPILER_FRONTEND_CALL MiliastraCompilerFrontend_GetApiVersion(void) noexcept
{
    return MILIASTRA_COMPILER_FRONTEND_API_VERSION_V7;
}

extern "C" uint32_t MILIASTRA_COMPILER_FRONTEND_CALL MiliastraCompilerFrontend_CompileV7(
    const MiliastraCompilerFrontendRequestV7* Request,
    MiliastraCompilerFrontendResultV7* Result) noexcept
{
    if (Result == nullptr || Result->StructSize < sizeof(MiliastraCompilerFrontendResultV7))
    {
        return MILIASTRA_COMPILER_FRONTEND_STATUS_INVALID_REQUEST;
    }

    *Result = MiliastraCompilerFrontendResultV7{
        .StructSize = sizeof(MiliastraCompilerFrontendResultV7),
        .Status = MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE
    };

    if (Request == nullptr || Request->StructSize < sizeof(MiliastraCompilerFrontendRequestV7) ||
        Request->ApiVersion != MILIASTRA_COMPILER_FRONTEND_API_VERSION_V7 ||
        (Request->TargetProfile != MILIASTRA_COMPILER_FRONTEND_TARGET_CLIENT_BOOL_FILTER &&
            Request->TargetProfile != MILIASTRA_COMPILER_FRONTEND_TARGET_SERVER_ENTITY) ||
        Request->SourceUtf8 == nullptr || Request->SourceLength == 0U || Request->SourceLength > MaximumSourceBytes ||
        Request->EntryNameUtf8 == nullptr || Request->EntryNameLength == 0U || Request->EntryNameLength > MaximumEntryNameBytes ||
        Request->VirtualFileNameUtf8 == nullptr || Request->VirtualFileNameLength == 0U ||
        Request->VirtualFileNameLength > MaximumVirtualFileNameBytes ||
        Request->SourceIncludeDirectoryUtf8 == nullptr || Request->SourceIncludeDirectoryLength == 0U ||
        Request->SourceIncludeDirectoryLength > MaximumVirtualFileNameBytes ||
        ContainsNullByte(Request->SourceUtf8, Request->SourceLength) ||
        ContainsNullByte(Request->EntryNameUtf8, Request->EntryNameLength) ||
        ContainsNullByte(Request->VirtualFileNameUtf8, Request->VirtualFileNameLength) ||
        ContainsNullByte(Request->SourceIncludeDirectoryUtf8, Request->SourceIncludeDirectoryLength) ||
        (Request->TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_SERVER_ENTITY &&
            (Request->EventNameUtf8 == nullptr || Request->EventNameLength == 0U ||
                Request->EventNameLength > MaximumEntryNameBytes || ContainsNullByte(Request->EventNameUtf8, Request->EventNameLength))) ||
        (Request->SignalNameLength > MaximumEntryNameBytes ||
            (Request->SignalNameLength > 0U && (Request->SignalNameUtf8 == nullptr || ContainsNullByte(Request->SignalNameUtf8, Request->SignalNameLength))) ||
            (Request->SignalNameLength == 0U && Request->SignalNameUtf8 != nullptr)) ||
        (Request->TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_CLIENT_BOOL_FILTER &&
            (Request->EventNameUtf8 != nullptr || Request->EventNameLength != 0U)) ||
        Request->LoweringCallback == nullptr)
    {
        Result->Status = MILIASTRA_COMPILER_FRONTEND_STATUS_INVALID_REQUEST;
        return Result->Status;
    }

    const std::string_view EventName(Request->EventNameUtf8 == nullptr ? "" : Request->EventNameUtf8, Request->EventNameLength);
    const bool RequiresSignalName = EventName == "MonitorSignal";
    if (RequiresSignalName != (Request->SignalNameLength > 0U))
    {
        Result->Status = MILIASTRA_COMPILER_FRONTEND_STATUS_INVALID_REQUEST;
        return Result->Status;
    }

    try
    {
        InvocationState State{*Request};
        State.RecordInputFile(llvm::StringRef(Request->VirtualFileNameUtf8, Request->VirtualFileNameLength));
        const std::filesystem::path ResourceDirectory = GetResourceDirectory();
        std::error_code FilesystemError;
        if (ResourceDirectory.empty() || !std::filesystem::is_directory(ResourceDirectory / L"include", FilesystemError))
        {
            State.Fail(
                MILIASTRA_COMPILER_FRONTEND_STATUS_RESOURCE_UNAVAILABLE,
                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_RESOURCE_UNAVAILABLE,
                "The bundled Clang resource headers were not found beside the compiler frontend.");
            Result->Status = State.Status;
            return Result->Status;
        }

        const std::string ResourceDirectoryUtf8 = PathToUtf8(ResourceDirectory);
        const std::string ResourceIncludeDirectoryUtf8 = PathToUtf8(ResourceDirectory / L"include");
        const std::filesystem::path AuthoringHeader = ResourceDirectory.parent_path().parent_path().parent_path() /
            L"include" / L"MiliastraPlusPlusAuthoring.h";
        FilesystemError.clear();
        if (!std::filesystem::is_regular_file(AuthoringHeader, FilesystemError))
        {
            State.Fail(
                MILIASTRA_COMPILER_FRONTEND_STATUS_RESOURCE_UNAVAILABLE,
                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_RESOURCE_UNAVAILABLE,
                "The bundled Miliastra authoring header was not found beside the compiler frontend.");
            Result->Status = State.Status;
            return Result->Status;
        }

        const std::string AuthoringIncludeDirectoryUtf8 = PathToUtf8(AuthoringHeader.parent_path());
        const std::string AuthoringHeaderUtf8 = PathToUtf8(AuthoringHeader);
        const std::vector<std::string> Arguments{
            "-std=c++23",
            "-finput-charset=UTF-8",
            "-target", "x86_64-pc-windows-msvc",
            "-nostdinc",
            "-resource-dir", ResourceDirectoryUtf8,
            "-isystem", ResourceIncludeDirectoryUtf8,
            "-I", std::string(Request->SourceIncludeDirectoryUtf8, Request->SourceIncludeDirectoryLength),
            "-I", AuthoringIncludeDirectoryUtf8,
            "-include", AuthoringHeaderUtf8
        };

        const llvm::StringRef Source(Request->SourceUtf8, Request->SourceLength);
        const llvm::StringRef VirtualFileName(Request->VirtualFileNameUtf8, Request->VirtualFileNameLength);
        const bool Parsed = clang::tooling::runToolOnCodeWithArgs(
            std::make_unique<SourceGraphFrontendAction>(State),
            Source,
            Arguments,
            VirtualFileName,
            "mppc");

        if (!Parsed || State.SawClangError)
        {
            if (State.Status == MILIASTRA_COMPILER_FRONTEND_STATUS_SUCCESS)
            {
                State.Status = MILIASTRA_COMPILER_FRONTEND_STATUS_INVALID_TRANSLATION_UNIT;
            }
        }
        else if (State.Status == MILIASTRA_COMPILER_FRONTEND_STATUS_SUCCESS &&
            ((Request->TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_CLIENT_BOOL_FILTER && !State.HasBooleanReturnValue) ||
                (Request->TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_SERVER_ENTITY && !State.HasServerOperation)))
        {
            State.Fail(
                MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE,
                MILIASTRA_COMPILER_FRONTEND_DIAGNOSTIC_INTERNAL_FAILURE,
                Request->TargetProfile == MILIASTRA_COMPILER_FRONTEND_TARGET_SERVER_ENTITY
                    ? "The source frontend completed without a supported Server authoring operation."
                    : "The source frontend completed without producing a boolean result.");
        }

        Result->Status = State.Status;
        return Result->Status;
    }
    catch (...)
    {
        Result->Status = MILIASTRA_COMPILER_FRONTEND_STATUS_INTERNAL_FAILURE;
        return Result->Status;
    }
}
