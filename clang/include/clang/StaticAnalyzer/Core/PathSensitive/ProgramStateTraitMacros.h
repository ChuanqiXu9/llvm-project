//===--- ProgramStateTraitMacros.h - Pure macros for ProgramStateTrait ----===//
#ifndef CLANG_STATICANALYZER_PROGRAMSTATETRAIT_MACROS_H
#define CLANG_STATICANALYZER_PROGRAMSTATETRAIT_MACROS_H

#define REGISTER_TRAIT_WITH_PROGRAMSTATE(Name, Type)                           \
  namespace {                                                                  \
  class Name {};                                                               \
  using Name##Ty = Type;                                                       \
  }                                                                            \
  namespace clang {                                                            \
  namespace ento {                                                             \
  template <>                                                                  \
  struct ProgramStateTrait<Name> : public ProgramStatePartialTrait<Name##Ty> { \
    static inline void *GDMIndex() {                                           \
      static int Index;                                                        \
      return &Index;                                                           \
    }                                                                          \
  };                                                                           \
  }                                                                            \
  }

#define REGISTER_FACTORY_WITH_PROGRAMSTATE(Type)                               \
  namespace clang {                                                            \
  namespace ento {                                                             \
  template <>                                                                  \
  struct ProgramStateTrait<Type> : public ProgramStatePartialTrait<Type> {     \
    static inline void *GDMIndex() {                                           \
      static int Index;                                                        \
      return &Index;                                                           \
    }                                                                          \
  };                                                                           \
  }                                                                            \
  }

#define CLANG_ENTO_PROGRAMSTATE_MAP(Key, Value) llvm::ImmutableMap<Key, Value>

#define REGISTER_MAP_WITH_PROGRAMSTATE(Name, Key, Value)                       \
  REGISTER_TRAIT_WITH_PROGRAMSTATE(Name,                                       \
                                   CLANG_ENTO_PROGRAMSTATE_MAP(Key, Value))

#define REGISTER_MAP_FACTORY_WITH_PROGRAMSTATE(Name, Key, Value)               \
  using Name = llvm::ImmutableMap<Key, Value>;                                 \
  REGISTER_FACTORY_WITH_PROGRAMSTATE(Name)

#define REGISTER_SET_WITH_PROGRAMSTATE(Name, Elem)                             \
  REGISTER_TRAIT_WITH_PROGRAMSTATE(Name, llvm::ImmutableSet<Elem>)

#define REGISTER_SET_FACTORY_WITH_PROGRAMSTATE(Name, Elem)                     \
  using Name = llvm::ImmutableSet<Elem>;                                       \
  REGISTER_FACTORY_WITH_PROGRAMSTATE(Name)

#define REGISTER_LIST_WITH_PROGRAMSTATE(Name, Elem)                            \
  REGISTER_TRAIT_WITH_PROGRAMSTATE(Name, llvm::ImmutableList<Elem>)

#define REGISTER_LIST_FACTORY_WITH_PROGRAMSTATE(Name, Elem)                    \
  using Name = llvm::ImmutableList<Elem>;                                      \
  REGISTER_FACTORY_WITH_PROGRAMSTATE(Name)

#endif // CLANG_STATICANALYZER_PROGRAMSTATETRAIT_MACROS_H
