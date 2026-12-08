#include "MiliastraPlusPlusCompiler.h"
#include "MiliastraPlusPlusCompilerService.h"

#include <cstdint>
#include <type_traits>

namespace
{
    using LegacyCompiler = MiliastraPlusPlus::Compiler;
    using SourceCompilerService = MiliastraPlusPlus::SourceCompilation::CompilerService;
    using LegacyCompileToJson = decltype(&LegacyCompiler::CompileToJSON);
    using SourceCompileClientFilter = decltype(&SourceCompilerService::CompileClientFilter);

    static_assert(std::is_class_v<LegacyCompiler>);
    static_assert(std::is_class_v<SourceCompilerService>);
    static_assert(std::is_pointer_v<LegacyCompileToJson>);
    static_assert(std::is_pointer_v<SourceCompileClientFilter>);
    static_assert(static_cast<std::uint32_t>(MiliastraPlusPlus::SourceCompilation::BooleanValueKind::Literal) == 1U);
}
