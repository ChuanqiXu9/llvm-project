//===--- LLVMMacros.h - Pure macro definitions from LLVM headers ----------===//
//
// Pure-macro companion header for the LLVM export-using module wrappers.
// C++20 named modules do not export preprocessor macros. Including this
// macro-only header introduces zero C++ declarations (no duplicate AST decls).
//
//===----------------------------------------------------------------------===//

#ifndef CLANG_MODULES_LLVM_MACROS_H
#define CLANG_MODULES_LLVM_MACROS_H

// Pure-macro C standard macros (zero libc++/glibc AST declarations!).
#include <float.h>
#include <limits.h>
#include <asm-generic/errno.h>

#ifndef assert
#ifdef NDEBUG
#define assert(expr) (static_cast<void>(0))
#else
#define assert(expr)                                                           \
  (static_cast<bool>(expr)                                                     \
       ? static_cast<void>(0)                                                  \
       : ::__assert_fail(#expr, __FILE__, __LINE__, __PRETTY_FUNCTION__))
#endif
#endif

#ifndef errno
#define errno (*::__errno_location())
#endif

#ifndef NULL
#define NULL __null
#endif
#ifndef offsetof
#define offsetof(t, d) __builtin_offsetof(t, d)
#endif

#ifndef va_start
#define va_start(ap, param) __builtin_va_start(ap, param)
#define va_end(ap) __builtin_va_end(ap)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_copy(dest, src) __builtin_va_copy(dest, src)
#endif

#define __CLANG_MOD_JOIN2(a, b) a##b
#define __CLANG_MOD_JOIN(a, b) __CLANG_MOD_JOIN2(a, b)

#ifndef INT8_MIN
#define INT8_MIN (-__INT8_MAX__ - 1)
#define INT8_MAX __INT8_MAX__
#define UINT8_MAX __UINT8_MAX__
#define INT16_MIN (-__INT16_MAX__ - 1)
#define INT16_MAX __INT16_MAX__
#define UINT16_MAX __UINT16_MAX__
#define INT32_MIN (-__INT32_MAX__ - 1)
#define INT32_MAX __INT32_MAX__
#define UINT32_MAX __UINT32_MAX__
#define INT64_MIN (-__INT64_MAX__ - 1)
#define INT64_MAX __INT64_MAX__
#define UINT64_MAX __UINT64_MAX__
#define INTPTR_MIN (-__INTPTR_MAX__ - 1)
#define INTPTR_MAX __INTPTR_MAX__
#define UINTPTR_MAX __UINTPTR_MAX__
#define PTRDIFF_MIN (-__PTRDIFF_MAX__ - 1)
#define PTRDIFF_MAX __PTRDIFF_MAX__
#define SIZE_MAX __SIZE_MAX__
#define INTMAX_MIN (-__INTMAX_MAX__ - 1)
#define INTMAX_MAX __INTMAX_MAX__
#define UINTMAX_MAX __UINTMAX_MAX__
#define INT8_C(v) __CLANG_MOD_JOIN(v, __INT8_C_SUFFIX__)
#define UINT8_C(v) __CLANG_MOD_JOIN(v, __UINT8_C_SUFFIX__)
#define INT16_C(v) __CLANG_MOD_JOIN(v, __INT16_C_SUFFIX__)
#define UINT16_C(v) __CLANG_MOD_JOIN(v, __UINT16_C_SUFFIX__)
#define INT32_C(v) __CLANG_MOD_JOIN(v, __INT32_C_SUFFIX__)
#define UINT32_C(v) __CLANG_MOD_JOIN(v, __UINT32_C_SUFFIX__)
#define INT64_C(v) __CLANG_MOD_JOIN(v, __INT64_C_SUFFIX__)
#define UINT64_C(v) __CLANG_MOD_JOIN(v, __UINT64_C_SUFFIX__)
#define INTMAX_C(v) __CLANG_MOD_JOIN(v, __INTMAX_C_SUFFIX__)
#define UINTMAX_C(v) __CLANG_MOD_JOIN(v, __UINTMAX_C_SUFFIX__)
#endif

#ifndef PRId64
#define PRId8 __INT8_FMTd__
#define PRIi8 __INT8_FMTi__
#define PRIo8 __UINT8_FMTo__
#define PRIu8 __UINT8_FMTu__
#define PRIx8 __UINT8_FMTx__
#define PRIX8 __UINT8_FMTX__
#define PRId16 __INT16_FMTd__
#define PRIi16 __INT16_FMTi__
#define PRIo16 __UINT16_FMTo__
#define PRIu16 __UINT16_FMTu__
#define PRIx16 __UINT16_FMTx__
#define PRIX16 __UINT16_FMTX__
#define PRId32 __INT32_FMTd__
#define PRIi32 __INT32_FMTi__
#define PRIo32 __UINT32_FMTo__
#define PRIu32 __UINT32_FMTu__
#define PRIx32 __UINT32_FMTx__
#define PRIX32 __UINT32_FMTX__
#define PRId64 __INT64_FMTd__
#define PRIi64 __INT64_FMTi__
#define PRIo64 __UINT64_FMTo__
#define PRIu64 __UINT64_FMTu__
#define PRIx64 __UINT64_FMTx__
#define PRIX64 __UINT64_FMTX__
#define PRIdPTR __INTPTR_FMTd__
#define PRIiPTR __INTPTR_FMTi__
#define PRIoPTR __UINTPTR_FMTo__
#define PRIuPTR __UINTPTR_FMTu__
#define PRIxPTR __UINTPTR_FMTx__
#define PRIXPTR __UINTPTR_FMTX__
#define PRIdMAX __INTMAX_FMTd__
#define PRIiMAX __INTMAX_FMTi__
#define PRIoMAX __UINTMAX_FMTo__
#define PRIuMAX __UINTMAX_FMTu__
#define PRIxMAX __UINTMAX_FMTx__
#define PRIXMAX __UINTMAX_FMTX__
#endif

#include "llvm/Config/llvm-config.h"
#include "LLVMCompilerMacros.h"
#include "clang/Support/Compiler.h"
#include "clang/Basic/Version.inc"
#include "clang/Basic/BuiltinMacros.h"
#include "clang/StaticAnalyzer/Core/PathSensitive/ProgramStateTraitMacros.h"

#ifndef CLANG_ANALYZER_API_VERSION_STRING
#define CLANG_ANALYZER_API_VERSION_STRING CLANG_VERSION_STRING
#endif

//===--- llvm/Support/ErrorHandling.h -------------------------------------===//
#ifndef llvm_unreachable
#ifndef NDEBUG
#define llvm_unreachable(msg)                                                  \
  ::llvm::llvm_unreachable_internal(msg, __FILE__, __LINE__)
#elif !defined(LLVM_BUILTIN_UNREACHABLE)
#define llvm_unreachable(msg) ::llvm::llvm_unreachable_internal()
#elif LLVM_UNREACHABLE_OPTIMIZE
#define llvm_unreachable(msg) LLVM_BUILTIN_UNREACHABLE
#else
#define llvm_unreachable(msg)                                                  \
  do {                                                                         \
    LLVM_BUILTIN_TRAP;                                                         \
    LLVM_BUILTIN_UNREACHABLE;                                                  \
  } while (false)
#endif
#endif

//===--- llvm/Support/Debug.h ---------------------------------------------===//
#ifndef DEBUG_WITH_TYPE
#ifndef NDEBUG
#define DEBUG_WITH_TYPE(TYPE, ...)                                             \
  do {                                                                         \
    if (::llvm::DebugFlag && ::llvm::isCurrentDebugType(TYPE, 1)) {            \
      __VA_ARGS__;                                                             \
    }                                                                          \
  } while (false)
#else
#define isCurrentDebugType(X) (false)
#define setCurrentDebugType(X) do { (void)(X); } while (false)
#define setCurrentDebugTypes(X, N) do { (void)(X); (void)(N); } while (false)
#define DEBUG_WITH_TYPE(TYPE, ...)                                             \
  do {                                                                         \
  } while (false)
#endif
#endif

#ifndef LLVM_DEBUG
#define LLVM_DEBUG(...) DEBUG_WITH_TYPE(DEBUG_TYPE, __VA_ARGS__)
#endif

//===--- llvm/ADT/Statistic.h ---------------------------------------------===//
#ifndef LLVM_ENABLE_STATS
#if !defined(NDEBUG) || LLVM_FORCE_ENABLE_STATS
#define LLVM_ENABLE_STATS 1
#else
#define LLVM_ENABLE_STATS 0
#endif
#endif

#ifndef STATISTIC
#if LLVM_ENABLE_STATS
#define STATISTIC(VARNAME, DESC)                                               \
  static ::llvm::Statistic VARNAME = {DEBUG_TYPE, #VARNAME, DESC}
#else
#define STATISTIC(VARNAME, DESC)                                               \
  static ::llvm::Statistic VARNAME [[maybe_unused]] = {DEBUG_TYPE, #VARNAME,   \
                                                       DESC}
#endif
#endif

#ifndef ALWAYS_ENABLED_STATISTIC
#define ALWAYS_ENABLED_STATISTIC(VARNAME, DESC)                                \
  static ::llvm::TrackingStatistic VARNAME = {DEBUG_TYPE, #VARNAME, DESC}
#endif

//===--- llvm/ADT/BitmaskEnum.h -------------------------------------------===//
#ifndef LLVM_MARK_AS_BITMASK_ENUM
#define LLVM_MARK_AS_BITMASK_ENUM(LargestValue)                                \
  LLVM_BITMASK_LARGEST_ENUMERATOR = LargestValue
#endif

#ifndef LLVM_DECLARE_ENUM_AS_BITMASK
#define LLVM_DECLARE_ENUM_AS_BITMASK(Enum, LargestValue)                       \
  template <> struct is_bitmask_enum<Enum> : std::true_type {};                \
  template <> struct largest_bitmask_enum_bit<Enum> {                          \
    static constexpr std::underlying_type_t<Enum> value = LargestValue;        \
  }
#endif

#ifndef LLVM_ENABLE_BITMASK_ENUMS_IN_NAMESPACE
#define LLVM_ENABLE_BITMASK_ENUMS_IN_NAMESPACE()                               \
  using ::llvm::BitmaskEnumDetail::operator~;                                  \
  using ::llvm::BitmaskEnumDetail::operator|;                                  \
  using ::llvm::BitmaskEnumDetail::operator&;                                  \
  using ::llvm::BitmaskEnumDetail::operator^;                                  \
  using ::llvm::BitmaskEnumDetail::operator<<;                                 \
  using ::llvm::BitmaskEnumDetail::operator>>;                                 \
  using ::llvm::BitmaskEnumDetail::operator|=;                                 \
  using ::llvm::BitmaskEnumDetail::operator&=;                                 \
  using ::llvm::BitmaskEnumDetail::operator^=;                                 \
  using ::llvm::BitmaskEnumDetail::operator<<=;                                \
  using ::llvm::BitmaskEnumDetail::operator>>=;                                \
  using ::llvm::BitmaskEnumDetail::operator!;                                  \
  using ::llvm::BitmaskEnumDetail::any
#endif

//===--- llvm/Support/YAMLTraits.h ----------------------------------------===//
#ifndef LLVM_YAML_IS_SEQUENCE_VECTOR_IMPL
#define LLVM_YAML_IS_SEQUENCE_VECTOR_IMPL(TYPE, FLOW)                          \
  namespace llvm {                                                             \
  namespace yaml {                                                             \
  static_assert(                                                               \
      !std::is_fundamental_v<TYPE> && !std::is_same_v<TYPE, std::string> &&    \
          !std::is_same_v<TYPE, llvm::StringRef>,                              \
      "only use LLVM_YAML_IS_SEQUENCE_VECTOR for types you control");          \
  template <> struct SequenceElementTraits<TYPE> {                             \
    static const bool flow = FLOW;                                             \
  };                                                                           \
  }                                                                            \
  }
#define LLVM_YAML_IS_SEQUENCE_VECTOR(type)                                     \
  LLVM_YAML_IS_SEQUENCE_VECTOR_IMPL(type, false)
#define LLVM_YAML_IS_FLOW_SEQUENCE_VECTOR(type)                                \
  LLVM_YAML_IS_SEQUENCE_VECTOR_IMPL(type, true)
#define LLVM_YAML_DECLARE_MAPPING_TRAITS(Type)                                 \
  namespace llvm {                                                             \
  namespace yaml {                                                             \
  template <> struct LLVM_ABI MappingTraits<Type> {                            \
    static void mapping(IO &IO, Type &Obj);                                    \
  };                                                                           \
  }                                                                            \
  }
#define LLVM_YAML_DECLARE_MAPPING_TRAITS_PRIVATE(Type)                         \
  namespace llvm {                                                             \
  namespace yaml {                                                             \
  template <> struct MappingTraits<Type> {                                     \
    static void mapping(IO &IO, Type &Obj);                                    \
  };                                                                           \
  }                                                                            \
  }
#define LLVM_YAML_DECLARE_ENUM_TRAITS(Type)                                    \
  namespace llvm {                                                             \
  namespace yaml {                                                             \
  template <> struct LLVM_ABI ScalarEnumerationTraits<Type> {                  \
    static void enumeration(IO &io, Type &Value);                              \
  };                                                                           \
  }                                                                            \
  }
#define LLVM_YAML_DECLARE_BITSET_TRAITS(Type)                                  \
  namespace llvm {                                                             \
  namespace yaml {                                                             \
  template <> struct LLVM_ABI ScalarBitSetTraits<Type> {                       \
    static void bitset(IO &IO, Type &Options);                                 \
  };                                                                           \
  }                                                                            \
  }
#define LLVM_YAML_DECLARE_SCALAR_TRAITS(Type, MustQuote)                       \
  namespace llvm {                                                             \
  namespace yaml {                                                             \
  template <> struct LLVM_ABI ScalarTraits<Type> {                             \
    static void output(const Type &Value, void *ctx, raw_ostream &Out);        \
    static StringRef input(StringRef Scalar, void *ctxt, Type &Value);         \
    static QuotingType mustQuote(StringRef) { return MustQuote; }              \
  };                                                                           \
  }                                                                            \
  }
#define LLVM_YAML_IS_DOCUMENT_LIST_VECTOR(_type)                               \
  namespace llvm {                                                             \
  namespace yaml {                                                             \
  template <unsigned N>                                                        \
  struct DocumentListTraits<SmallVector<_type, N>>                             \
      : public SequenceTraitsImpl<SmallVector<_type, N>, false> {};            \
  template <>                                                                  \
  struct DocumentListTraits<std::vector<_type>>                                \
      : public SequenceTraitsImpl<std::vector<_type>, false> {};               \
  }                                                                            \
  }
#define LLVM_YAML_IS_STRING_MAP(_type)                                         \
  namespace llvm {                                                             \
  namespace yaml {                                                             \
  template <>                                                                  \
  struct CustomMappingTraits<std::map<std::string, _type>>                     \
      : public StdMapStringCustomMappingTraitsImpl<_type> {};                  \
  }                                                                            \
  }
#endif

//===--- llvm/Support/Registry.h ------------------------------------------===//
#ifndef LLVM_DECLARE_REGISTRY
#define LLVM_DECLARE_REGISTRY(REGISTRY_CLASS)                                  \
  namespace llvm::detail {                                                     \
  template <>                                                                  \
  struct RegistryLinkListDeclarationMarker<REGISTRY_CLASS> : std::true_type {  \
  };                                                                           \
  template <>                                                                  \
  LLVM_ABI_EXPORT RegistryLinkListStorage<REGISTRY_CLASS> &                    \
  getRegistryLinkListInstance<REGISTRY_CLASS>();                               \
  }
#define LLVM_DEFINE_REGISTRY(REGISTRY_CLASS)                                   \
  namespace llvm::detail {                                                     \
  static_assert(RegistryLinkListDeclarationMarker<REGISTRY_CLASS>::value,      \
                "Missing matching registry declaration of " #REGISTRY_CLASS    \
                ". Place `LLVM_DECLARE_REGISTRY(" #REGISTRY_CLASS              \
                ")` in a header.");                                            \
  template <>                                                                  \
  LLVM_ABI_EXPORT RegistryLinkListStorage<REGISTRY_CLASS> &                    \
  getRegistryLinkListInstance<REGISTRY_CLASS>() {                              \
    static RegistryLinkListStorage<REGISTRY_CLASS> Instance;                   \
    return Instance;                                                           \
  }                                                                            \
  }
#define LLVM_DETAIL_INSTANTIATE_REGISTRY_1(ABITAG, REGISTRY_CLASS)             \
  LLVM_DECLARE_REGISTRY(REGISTRY_CLASS)                                        \
  LLVM_DEFINE_REGISTRY(REGISTRY_CLASS)                                         \
  namespace llvm {                                                             \
  template class ABITAG Registry<REGISTRY_CLASS::type>;                        \
  static_assert(!REGISTRY_CLASS::HasCtorParamTypes,                            \
                "LLVM_INSTANTIATE_REGISTRY can't be used with extra "          \
                "constructor parameter types. Use "                            \
                "LLVM_DECLARE/DEFINE_REGISTRY instead.");                      \
  }
#ifdef _WIN32
#define LLVM_INSTANTIATE_REGISTRY(REGISTRY_CLASS)                              \
  LLVM_DETAIL_INSTANTIATE_REGISTRY_1(LLVM_ABI_EXPORT, REGISTRY_CLASS)
#else
#define LLVM_INSTANTIATE_REGISTRY(REGISTRY_CLASS)                              \
  LLVM_DETAIL_INSTANTIATE_REGISTRY_1(, REGISTRY_CLASS)
#endif
#define LLVM_DECLARE_REGISTRY_EX(EXPORT_ABI, REGISTRY_CLASS)                   \
  namespace llvm::detail {                                                     \
  template <>                                                                  \
  struct RegistryLinkListDeclarationMarker<REGISTRY_CLASS> : std::true_type {  \
  };                                                                           \
  template <>                                                                  \
  EXPORT_ABI RegistryLinkListStorage<REGISTRY_CLASS> &                         \
  getRegistryLinkListInstance<REGISTRY_CLASS>();                               \
  }
#define LLVM_DEFINE_REGISTRY_EX(EXPORT_ABI, REGISTRY_CLASS)                    \
  namespace llvm::detail {                                                     \
  static_assert(RegistryLinkListDeclarationMarker<REGISTRY_CLASS>::value,      \
                "Missing matching registry declaration of " #REGISTRY_CLASS    \
                ". Place `LLVM_DECLARE_REGISTRY(" #REGISTRY_CLASS              \
                ")` in a header.");                                            \
  template <>                                                                  \
  EXPORT_ABI RegistryLinkListStorage<REGISTRY_CLASS> &                         \
  getRegistryLinkListInstance<REGISTRY_CLASS>() {                              \
    static RegistryLinkListStorage<REGISTRY_CLASS> Instance;                   \
    return Instance;                                                           \
  }                                                                            \
  }
#define LLVM_INSTANTIATE_REGISTRY_EX(EXPORT_ABI, REGISTRY_CLASS)               \
  LLVM_DECLARE_REGISTRY_EX(EXPORT_ABI, REGISTRY_CLASS)                         \
  LLVM_DEFINE_REGISTRY_EX(EXPORT_ABI, REGISTRY_CLASS)                          \
  namespace llvm {                                                             \
  template class EXPORT_ABI Registry<REGISTRY_CLASS::type>;                    \
  static_assert(!REGISTRY_CLASS::HasCtorParamTypes,                            \
                "LLVM_INSTANTIATE_REGISTRY can't be used with extra "          \
                "constructor parameter types. Use "                            \
                "LLVM_DECLARE/DEFINE_REGISTRY instead.");                      \
  }
#endif

//===--- llvm/Support/FormatVariadic.h & others ---------------------------===//
#ifndef LLVM_YAML_STRONG_TYPEDEF
#define LLVM_YAML_STRONG_TYPEDEF(_base, _type)                                 \
  struct _type {                                                               \
    _type() = default;                                                         \
    _type(const _base v) : value(v) {}                                         \
    _type(const _type &v) = default;                                           \
    _type &operator=(const _type &rhs) = default;                              \
    _type &operator=(const _base &rhs) {                                       \
      value = rhs;                                                             \
      return *this;                                                            \
    }                                                                          \
    operator const _base &() const { return value; }                           \
    bool operator==(const _type &rhs) const { return value == rhs.value; }     \
    bool operator==(const _base &rhs) const { return value == rhs; }           \
    bool operator<(const _type &rhs) const { return value < rhs.value; }       \
    _base value;                                                               \
    using BaseType = _base;                                                    \
  };
#endif

#ifndef LLVM_PRETTY_FUNCTION
#if defined(_MSC_VER)
#define LLVM_PRETTY_FUNCTION __FUNCSIG__
#elif defined(__GNUC__) || defined(__clang__)
#define LLVM_PRETTY_FUNCTION __PRETTY_FUNCTION__
#else
#define LLVM_PRETTY_FUNCTION __func__
#endif
#endif

#ifndef LLVM_ON_UNIX
#define LLVM_ON_UNIX 1
#endif

//===--- llvm/Support/ConvertUTF.h ----------------------------------------===//
#ifndef UNI_MAX_UTF8_BYTES_PER_CODE_POINT
#define UNI_REPLACEMENT_CHAR (::llvm::UTF32)0x0000FFFD
#define UNI_MAX_BMP (::llvm::UTF32)0x0000FFFF
#define UNI_MAX_UTF16 (::llvm::UTF32)0x0010FFFF
#define UNI_MAX_UTF32 (::llvm::UTF32)0x7FFFFFFF
#define UNI_MAX_LEGAL_UTF32 (::llvm::UTF32)0x0010FFFF
#define UNI_MAX_UTF8_BYTES_PER_CODE_POINT 4
#define UNI_UTF16_BYTE_ORDER_MARK_NATIVE 0xFEFF
#define UNI_UTF16_BYTE_ORDER_MARK_SWAPPED 0xFFFE
#define UNI_UTF32_BYTE_ORDER_MARK_NATIVE 0x0000FEFF
#define UNI_UTF32_BYTE_ORDER_MARK_SWAPPED 0xFFFE0000
#endif

//===--- clang/Basic/AllDiagnostics.h -------------------------------------===//
#ifndef STR_SIZE
#define STR_SIZE(str, fieldTy)                                                 \
  clang::StringSizerHelper<sizeof(str) - 1, fieldTy>::Size
#endif

//===--- llvm/ADT/Enum.h --------------------------------------------------===//
#ifndef BUILD_ENUM_STRINGS
#define BUILD_ENUM_STRINGS(Tab)                                                \
  (::llvm::EnumStringsStorage<decltype(Tab[0].Value), Tab[0].Names.size(),     \
                              sizeof(Tab) / sizeof(Tab[0]),                    \
                              ::llvm::detail::enumStringsStorageSize(Tab)>{    \
      Tab})
#endif

//===--- llvm/Option/OptTable.h -------------------------------------------===//
#ifndef LLVM_MAKE_OPT_ID_WITH_ID_PREFIX
#define LLVM_MAKE_OPT_ID_WITH_ID_PREFIX(                                       \
    ID_PREFIX, PREFIXES_OFFSET, PREFIXED_NAME_OFFSET, ID, KIND, GROUP, ALIAS,  \
    ALIASARGS, FLAGS, VISIBILITY, PARAM, HELPTEXT, HELPTEXTSFORVARIANTS,       \
    METAVAR, VALUES, SUBCOMMANDIDS_OFFSET)                                     \
  ID_PREFIX##ID
#define LLVM_MAKE_OPT_ID(PREFIXES_OFFSET, PREFIXED_NAME_OFFSET, ID, KIND,      \
                         GROUP, ALIAS, ALIASARGS, FLAGS, VISIBILITY, PARAM,    \
                         HELPTEXT, HELPTEXTSFORVARIANTS, METAVAR, VALUES,      \
                         SUBCOMMANDIDS_OFFSET)                                 \
  LLVM_MAKE_OPT_ID_WITH_ID_PREFIX(                                             \
      OPT_, PREFIXES_OFFSET, PREFIXED_NAME_OFFSET, ID, KIND, GROUP, ALIAS,     \
      ALIASARGS, FLAGS, VISIBILITY, PARAM, HELPTEXT, HELPTEXTSFORVARIANTS,     \
      METAVAR, VALUES, SUBCOMMANDIDS_OFFSET)
#endif

//===--- llvm/Option/LibraryOptions.h -------------------------------------===//
#ifndef LLVM_REGISTER_LIBRARY_OPTIONS
#ifdef __clang__
#define LLVM_REGISTER_LIBRARY_OPTIONS(T)                                       \
  _Pragma("clang diagnostic push")                                             \
  _Pragma("clang diagnostic ignored \"-Wglobal-constructors\"")                \
  static llvm::opt::RegisterLibraryOptions<T> Registration;                    \
  _Pragma("clang diagnostic pop")
#else
#define LLVM_REGISTER_LIBRARY_OPTIONS(T)                                       \
  static llvm::opt::RegisterLibraryOptions<T> Registration;
#endif
#endif

//===--- clang/Basic/AArch64CodeGenUtils.h --------------------------------===//
#ifndef NEONMAP0
#define NEONMAP0(NameBase)                                                     \
  {#NameBase, NEON::BI__builtin_neon_##NameBase, 0, 0, 0}
#define NEONMAP1(NameBase, LLVMIntrinsic, TypeModifier)                        \
  {#NameBase, NEON::BI__builtin_neon_##NameBase,                               \
   llvm::Intrinsic::LLVMIntrinsic, 0, TypeModifier}
#define NEONMAP2(NameBase, LLVMIntrinsic, AltLLVMIntrinsic, TypeModifier)      \
  {#NameBase, NEON::BI__builtin_neon_##NameBase,                               \
   llvm::Intrinsic::LLVMIntrinsic, llvm::Intrinsic::AltLLVMIntrinsic,          \
   TypeModifier}
#endif

//===--- llvm/ProfileData/InstrProfData.inc -------------------------------===//
#ifndef INSTR_PROF_SIMPLE_QUOTE
#define INSTR_PROF_SIMPLE_QUOTE(x) #x
#define INSTR_PROF_QUOTE(x) INSTR_PROF_SIMPLE_QUOTE(x)
#define INSTR_PROF_RAW_VERSION 11
#define VARIANT_MASK_BYTE_COVERAGE (0x1ULL << 60)
#define INSTR_PROF_RAW_VERSION_VAR __llvm_profile_raw_version
#endif

//===--- clang/StaticAnalyzer/Core/PathSensitive/EntryPointStats.h --------===//
#ifndef STAT_COUNTER
#define STAT_COUNTER(VARNAME, DESC)                                            \
  inline clang::ento::CounterEntryPointTranslationUnitStat VARNAME = {         \
      DEBUG_TYPE, #VARNAME, DESC}
#define STAT_MAX(VARNAME, DESC)                                                \
  inline clang::ento::UnsignedMaxEntryPointTranslationUnitStatistic VARNAME =  \
      {DEBUG_TYPE, #VARNAME, DESC}
#endif

#endif // CLANG_MODULES_LLVM_MACROS_H
