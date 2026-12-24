//===- BuildSystem.cpp - Utilities for use by build systems ---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file implements various utilities for use by build systems.
//
//===----------------------------------------------------------------------===//

#include "clang-c/BuildSystem.h"
#include "CIndexer.h"
#include "CXString.h"
#include "clang/Basic/Diagnostic.h"
#include "clang/Basic/Stack.h"
#include "clang/Driver/CreateInvocationFromArgs.h"
#include "clang/Driver/ToolChain.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendActions.h"
#include "clang/Frontend/Utils.h"
#include "clang/Lex/HeaderSearchOptions.h"
#include "clang/Lex/PreprocessorOptions.h"
#include "clang/Options/Options.h"
#include "clang/Serialization/ModuleCache.h"
#include "clang/Serialization/ObjectFilePCHContainerReader.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/Option/ArgList.h"
#include "llvm/Option/OptTable.h"
#include "llvm/Option/Option.h"
#include "llvm/Support/BLAKE3.h"
#include "llvm/Support/CBindingWrapping.h"
#include "llvm/Support/Chrono.h"
#include "llvm/Support/CrashRecoveryContext.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/MemAlloc.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/VirtualFileSystem.h"
#include "llvm/Support/raw_ostream.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>

using namespace clang;
using namespace llvm::sys;

unsigned long long clang_getBuildSessionTimestamp(void) {
  return llvm::sys::toTimeT(std::chrono::system_clock::now());
}

DEFINE_SIMPLE_CONVERSION_FUNCTIONS(llvm::vfs::YAMLVFSWriter,
                                   CXVirtualFileOverlay)

CXVirtualFileOverlay clang_VirtualFileOverlay_create(unsigned) {
  return wrap(new llvm::vfs::YAMLVFSWriter());
}

enum CXErrorCode
clang_VirtualFileOverlay_addFileMapping(CXVirtualFileOverlay VFO,
                                        const char *virtualPath,
                                        const char *realPath) {
  if (!VFO || !virtualPath || !realPath)
    return CXError_InvalidArguments;
  if (!path::is_absolute(virtualPath))
    return CXError_InvalidArguments;
  if (!path::is_absolute(realPath))
    return CXError_InvalidArguments;

  for (path::const_iterator
         PI = path::begin(virtualPath),
         PE = path::end(virtualPath); PI != PE; ++PI) {
    StringRef Comp = *PI;
    if (Comp == "." || Comp == "..")
      return CXError_InvalidArguments;
  }

  unwrap(VFO)->addFileMapping(virtualPath, realPath);
  return CXError_Success;
}

enum CXErrorCode
clang_VirtualFileOverlay_setCaseSensitivity(CXVirtualFileOverlay VFO,
                                            int caseSensitive) {
  if (!VFO)
    return CXError_InvalidArguments;
  unwrap(VFO)->setCaseSensitivity(caseSensitive);
  return CXError_Success;
}

enum CXErrorCode
clang_VirtualFileOverlay_writeToBuffer(CXVirtualFileOverlay VFO, unsigned,
                                       char **out_buffer_ptr,
                                       unsigned *out_buffer_size) {
  if (!VFO || !out_buffer_ptr || !out_buffer_size)
    return CXError_InvalidArguments;

  llvm::SmallString<256> Buf;
  llvm::raw_svector_ostream OS(Buf);
  unwrap(VFO)->write(OS);

  StringRef Data = OS.str();
  *out_buffer_ptr = static_cast<char*>(llvm::safe_malloc(Data.size()));
  *out_buffer_size = Data.size();
  memcpy(*out_buffer_ptr, Data.data(), Data.size());
  return CXError_Success;
}

void clang_free(void *buffer) {
  free(buffer);
}

void clang_VirtualFileOverlay_dispose(CXVirtualFileOverlay VFO) {
  delete unwrap(VFO);
}


struct CXModuleMapDescriptorImpl {
  std::string ModuleName;
  std::string UmbrellaHeader;
};

CXModuleMapDescriptor clang_ModuleMapDescriptor_create(unsigned) {
  return new CXModuleMapDescriptorImpl();
}

enum CXErrorCode
clang_ModuleMapDescriptor_setFrameworkModuleName(CXModuleMapDescriptor MMD,
                                                 const char *name) {
  if (!MMD || !name)
    return CXError_InvalidArguments;

  MMD->ModuleName = name;
  return CXError_Success;
}

enum CXErrorCode
clang_ModuleMapDescriptor_setUmbrellaHeader(CXModuleMapDescriptor MMD,
                                            const char *name) {
  if (!MMD || !name)
    return CXError_InvalidArguments;

  MMD->UmbrellaHeader = name;
  return CXError_Success;
}

enum CXErrorCode
clang_ModuleMapDescriptor_writeToBuffer(CXModuleMapDescriptor MMD, unsigned,
                                       char **out_buffer_ptr,
                                       unsigned *out_buffer_size) {
  if (!MMD || !out_buffer_ptr || !out_buffer_size)
    return CXError_InvalidArguments;

  llvm::SmallString<256> Buf;
  llvm::raw_svector_ostream OS(Buf);
  OS << "framework module " << MMD->ModuleName << " {\n";
  OS << "  umbrella header \"";
  OS.write_escaped(MMD->UmbrellaHeader) << "\"\n";
  OS << '\n';
  OS << "  export *\n";
  OS << "  module * { export * }\n";
  OS << "}\n";

  StringRef Data = OS.str();
  *out_buffer_ptr = static_cast<char*>(llvm::safe_malloc(Data.size()));
  *out_buffer_size = Data.size();
  memcpy(*out_buffer_ptr, Data.data(), Data.size());
  return CXError_Success;
}

void clang_ModuleMapDescriptor_dispose(CXModuleMapDescriptor MMD) {
  delete MMD;
}

void clang_ModuleCache_prune(const char *Path, time_t PruneInterval,
                             time_t PruneAfter) {
  if (Path)
    clang::maybePruneImpl(Path, PruneInterval, PruneAfter,
                          /*PruneTopLevel=*/true);
}

void clang_ModuleCache_pruneWithCallback(const char *Path, time_t PruneInterval,
                                         time_t PruneAfter,
                                         CXModuleCachePruneCallback Callback,
                                         void *UserData) {
  if (!Path)
    return;
  llvm::function_ref<void(StringRef)> OnPrune;
  llvm::SmallString<256> Buffer;
  auto Trampoline = [&](StringRef Pruned) {
    Buffer.assign(Pruned.begin(), Pruned.end());
    Buffer.push_back('\0');
    Callback(Buffer.data(), UserData);
  };
  if (Callback)
    OnPrune = Trampoline;
  clang::maybePruneImpl(Path, PruneInterval, PruneAfter,
                        /*PruneTopLevel=*/true, OnPrune);
}

namespace {
class RebuildQueryDiagnostics : public DiagnosticConsumer {
  std::string &Text;

public:
  explicit RebuildQueryDiagnostics(std::string &Text) : Text(Text) {}

  void HandleDiagnostic(DiagnosticsEngine::Level Level,
                        const Diagnostic &Info) override {
    DiagnosticConsumer::HandleDiagnostic(Level, Info);
    llvm::SmallString<128> Message;
    Info.FormatDiagnostic(Message);
    Text.append(Message.data(), Message.size());
    Text += '\n';
  }
};

void copyRebuildQueryReasons(ArrayRef<ModuleRebuildQueryReason> Source,
                             CXRebuildQueryReasons &Result) {
  if (Source.empty())
    return;
  size_t Bytes = Source.size() * sizeof(CXRebuildQueryReason);
  for (const auto &R : Source)
    Bytes += R.Kind.size() + R.ModuleUnit.size() + R.Identity.size() +
             R.DeclKind.size() + R.DisplayName.size() + R.Source.size() +
             R.Detail.size() + 7;
  auto *Items = static_cast<CXRebuildQueryReason *>(llvm::safe_malloc(Bytes));
  char *Next = reinterpret_cast<char *>(Items + Source.size());
  auto Copy = [&](StringRef Value) {
    char *Start = Next;
    memcpy(Next, Value.data(), Value.size());
    Next += Value.size();
    *Next++ = '\0';
    return Start;
  };
  for (size_t I = 0; I < Source.size(); ++I) {
    const auto &R = Source[I];
    Items[I] = {Copy(R.Kind),     Copy(R.ModuleUnit),  Copy(R.Identity),
                Copy(R.DeclKind), Copy(R.DisplayName), Copy(R.Source),
                Copy(R.Detail)};
  }
  Result.Items = Items;
  Result.Count = Source.size();
}
} // namespace

struct CXModuleRebuildSessionImpl {
  struct CachedDigest {
    explicit CachedDigest(size_t Size) : Size(Size) {}
    const size_t Size;
    std::once_flag Initialized;
    std::string Contents;
    std::string Digest;
  };

  std::mutex Mutex;
  llvm::StringMap<std::unique_ptr<const CompilerInvocation>> InvocationCache;
  llvm::StringMap<std::unique_ptr<CachedDigest>> DigestCache;
  size_t RemainingPCMBytes = 64 * 1024 * 1024;

  // Bound retention when different TUs all have distinct driver flags.
  static constexpr unsigned MaxInvocations = 128;

  static std::string digest(StringRef Bytes) {
    llvm::BLAKE3 Hash;
    Hash.update(Bytes);
    return llvm::toHex(Hash.final());
  }

  std::string getOrComputeDigest(StringRef Path, StringRef Bytes) {
    // Keep the first version of each PCM for this build step. A path is only
    // a lookup hint: an in-place rewrite can preserve file ID, size and mtime.
    // Entries live until session disposal, so comparisons and hashes can run
    // outside the map lock, including concurrent queries for the same PCM.
    CachedDigest *Entry = nullptr;
    {
      std::lock_guard<std::mutex> Lock(Mutex);
      auto It = DigestCache.find(Path);
      if (It != DigestCache.end()) {
        Entry = It->second.get();
      } else if (!Bytes.empty() && Bytes.size() <= RemainingPCMBytes) {
        RemainingPCMBytes -= Bytes.size();
        auto &Slot = DigestCache[Path];
        Slot = std::make_unique<CachedDigest>(Bytes.size());
        Entry = Slot.get();
      }
    }
    if (!Entry || Entry->Size != Bytes.size())
      return digest(Bytes);

    // Copy the bytes rather than retaining a view of a mutable file mapping.
    bool Inserted = false;
    std::call_once(Entry->Initialized, [&] {
      Entry->Contents = Bytes.str();
      Entry->Digest = digest(Entry->Contents);
      Inserted = true;
    });
    if (Inserted || Bytes == Entry->Contents)
      return Entry->Digest;
    return digest(Bytes);
  }
};

static CXRebuildQueryResult
queryModuleRebuildImpl(CXModuleRebuildSessionImpl *Session,
                       const CXRebuildQueryOptions *Options, char *ErrorBuffer,
                       size_t ErrorBufferSize, CXRebuildQueryReasons *Reasons) {
  if (ErrorBuffer && ErrorBufferSize)
    ErrorBuffer[0] = '\0';
  auto Fail = [&](StringRef Message) {
    if (ErrorBuffer && ErrorBufferSize) {
      size_t Size = std::min(Message.size(), ErrorBufferSize - 1);
      memcpy(ErrorBuffer, Message.data(), Size);
      ErrorBuffer[Size] = '\0';
    }
    return CXRebuildQuery_Unknown;
  };
  if (!Options || Options->Size != sizeof(*Options) || !Options->SnapshotPath ||
      !Options->SnapshotPath[0] || !Options->WorkingDirectory ||
      !path::is_absolute(Options->WorkingDirectory) || !Options->Argv ||
      Options->Argc < 2 || (!ErrorBuffer && ErrorBufferSize) ||
      (Options->NumModules && !Options->Modules) ||
      (Options->NumUnchangedModules && !Options->UnchangedModules) ||
      (Reasons && (Reasons->Items || Reasons->Count)))
    return Fail("invalid rebuild query arguments");

  for (unsigned I = 0; I < Options->Argc; ++I)
    if (!Options->Argv[I])
      return Fail("null compiler argument");
  if (!Options->Argv[0][0])
    return Fail("missing compiler executable name");

  llvm::IntrusiveRefCntPtr<llvm::vfs::FileSystem> VFS =
      llvm::vfs::createPhysicalFileSystem();
  if (auto EC = VFS->setCurrentWorkingDirectory(Options->WorkingDirectory))
    return Fail(EC.message());
  llvm::SmallString<256> WorkingDirectory;
  if (auto EC = VFS->getRealPath(Options->WorkingDirectory, WorkingDirectory))
    return Fail(EC.message());
  auto CheckWorkingDirectory = [&](StringRef Directory) -> std::string {
    // Resolve relative paths, dot components and symlinks against this request.
    llvm::SmallString<256> Resolved;
    if (auto EC = VFS->getRealPath(Directory, Resolved))
      return "cannot resolve -working-directory '" + Directory.str() +
             "': " + EC.message();
    if (Resolved != WorkingDirectory)
      return "-working-directory '" + Directory.str() +
             "' conflicts with Options.WorkingDirectory '" +
             Options->WorkingDirectory + "'";
    return {};
  };
  auto AbsolutePath = [&](StringRef Name) {
    llvm::SmallString<256> Path(Options->WorkingDirectory);
    if (path::is_absolute(Name))
      Path = Name;
    else
      path::append(Path, Name);
    // A symlink followed by ".." must be resolved by the filesystem.
    path::remove_dots(Path, /*remove_dot_dot=*/false);
    return std::string(Path);
  };

  std::map<std::string, std::string, std::less<>> Modules;
  for (unsigned I = 0; I < Options->NumModules; ++I) {
    const auto &M = Options->Modules[I];
    if (!M.Name || !M.Name[0] || !M.PCMPath || !M.PCMPath[0])
      return Fail("invalid module mapping");
    std::string PCMPath = AbsolutePath(M.PCMPath);
    auto Entry = Modules.try_emplace(M.Name, PCMPath);
    if (!Entry.second && Entry.first->second != PCMPath)
      return Fail("conflicting module mappings");
  }
  std::vector<std::string> UnchangedModules;
  for (unsigned I = 0; I < Options->NumUnchangedModules; ++I) {
    if (!Options->UnchangedModules[I])
      return Fail("null unchanged module name");
    UnchangedModules.emplace_back(Options->UnchangedModules[I]);
  }

  using namespace clang::options;
  unsigned MissingIndex = 0, MissingCount = 0;
  auto Args = getDriverOptTable().ParseArgs(
      ArrayRef(Options->Argv, Options->Argc).drop_front(), MissingIndex,
      MissingCount, llvm::opt::Visibility(ClangOption));
  if (MissingCount)
    return Fail("missing compiler argument value");
  static std::once_flag InitializeTargets;
  std::call_once(InitializeTargets, llvm::InitializeAllTargetInfos);
  auto TargetMode =
      driver::ToolChain::getTargetAndModeFromProgramName(Options->Argv[0]);
  if (TargetMode.DriverMode &&
      StringRef(TargetMode.DriverMode) != "--driver-mode=g++" &&
      StringRef(TargetMode.DriverMode) != "--driver-mode=gcc")
    return Fail("unsupported rebuild query driver mode");
  std::string TargetArg = "--target=" + TargetMode.TargetPrefix;
  llvm::opt::ArgStringList QueryArgs{Options->Argv[0], "--no-default-config",
                                     "-Qunused-arguments"};
  if (TargetMode.DriverMode)
    QueryArgs.push_back(TargetMode.DriverMode);
  if (TargetMode.TargetIsValid)
    QueryArgs.push_back(TargetArg.c_str());
  size_t InputIndex = 0;
  std::vector<std::string> DriverVFSOverlays;
  for (const auto *Arg : Args) {
    const auto &Opt = Arg->getOption();
    StringRef Name = Opt.getName();
    if (Opt.matches(OPT_INPUT)) {
      if (StringRef(Arg->getValue()).starts_with("@"))
        return Fail("response files must be expanded before querying");
    } else {
      if (Opt.matches(OPT_UNKNOWN) || Opt.matches(OPT_config) ||
          Opt.matches(OPT_no_integrated_cpp) || Name.starts_with("Xarch_") ||
          Opt.matches(OPT_ccc_print_phases) ||
          Opt.matches(OPT_ccc_print_bindings) ||
          Opt.matches(OPT_autocomplete) ||
          (Opt.matches(OPT_driver_mode) &&
           StringRef(Arg->getValue()) != "gcc" &&
           StringRef(Arg->getValue()) != "g++") ||
          Name.contains("help") || Name.starts_with("print-") ||
          Name.starts_with("dump") || Name == "version" ||
          Name.starts_with("fopenmp-targets") || Name.starts_with("offload") ||
          Name.starts_with("cuda") || Name.starts_with("hip"))
        return Fail("unsupported rebuild query compiler argument");
      if (Opt.matches(OPT_working_directory)) {
        std::string Error = CheckWorkingDirectory(Arg->getValue());
        if (!Error.empty())
          return Fail(Error);
        // The request-local VFS already has the matching working directory.
        continue;
      }
      if (Opt.matches(OPT_ivfsoverlay) || Opt.matches(OPT_vfsoverlay)) {
        DriverVFSOverlays.emplace_back(Arg->getValue());
        continue;
      }
      if (Opt.matches(OPT_M_Group) || Opt.matches(OPT_o) ||
          Opt.matches(OPT_c) || Opt.matches(OPT_S) ||
          Opt.matches(OPT_gen_cdb_fragment_path) ||
          Opt.matches(OPT_save_temps_EQ) || Opt.matches(OPT_v) ||
          Opt.matches(OPT__HASH_HASH_HASH))
        continue;
    }
    if (Opt.matches(OPT_INPUT))
      InputIndex = QueryArgs.size();
    Arg->render(Args, QueryArgs);
  }

  std::string Diagnostics;
  RebuildQueryDiagnostics Consumer(Diagnostics);
  DiagnosticOptions DiagOpts;
  auto Diags =
      CompilerInstance::createDiagnostics(*VFS, DiagOpts, &Consumer, false);
  auto ApplyVFSOverlays = [&](ArrayRef<std::string> Overlays) {
    VFS = createVFSFromOverlayFiles(
        Overlays, *Diags, VFS,
        [](const llvm::SMDiagnostic &Diagnostic, void *Context) {
          *static_cast<std::string *>(Context) +=
              Diagnostic.getMessage().str() + "\n";
        },
        &Diagnostics);
  };
  ApplyVFSOverlays(DriverVFSOverlays);
  if (Diags->hasErrorOccurred())
    return Fail(Diagnostics);
  std::string CacheKey;
  const CompilerInvocation *Cached = nullptr;
  if (Session) {
    // The actual input is replaced by an empty buffer below. Keep its
    // extension for driver language selection, and distinguish inputs from
    // options even if their rendered strings happen to be identical.
    CacheKey = WorkingDirectory.str().str();
    for (size_t I = 0; I != QueryArgs.size(); ++I) {
      CacheKey.push_back('\0');
      if (I == InputIndex && I != 0) {
        CacheKey.push_back('I');
        CacheKey += path::extension(QueryArgs[I]).str();
      } else {
        CacheKey.push_back('A');
        CacheKey += QueryArgs[I];
      }
    }
    std::lock_guard<std::mutex> Lock(Session->Mutex);
    auto It = Session->InvocationCache.find(CacheKey);
    if (It != Session->InvocationCache.end())
      Cached = It->second.get();
  }
  std::shared_ptr<CompilerInvocation> Invocation;
  if (Cached) {
    Invocation = std::make_shared<CompilerInvocation>(*Cached);
  } else {
    CreateInvocationOptions InvocationOptions;
    InvocationOptions.Diags = Diags;
    InvocationOptions.VFS = VFS;
    InvocationOptions.ProbePrecompiled = true;
    Invocation = createInvocation(QueryArgs, std::move(InvocationOptions));
    if (!Invocation || Diags->hasErrorOccurred())
      return Fail(Diagnostics.empty() ? "invalid compiler invocation"
                                      : Diagnostics);
    // Also check working-directory options passed through -Xclang before
    // replacing the invocation's working directory with the request's absolute
    // base.
    if (!Invocation->getFileSystemOpts().WorkingDir.empty()) {
      std::string Error =
          CheckWorkingDirectory(Invocation->getFileSystemOpts().WorkingDir);
      if (!Error.empty())
        return Fail(Error);
    }
    auto &FE = Invocation->getFrontendOpts();
    auto &PP = Invocation->getPreprocessorOpts();
    if (FE.Inputs.size() != 1 || !Invocation->getLangOpts().CPlusPlus ||
        Invocation->getLangOpts().ObjC || Invocation->getLangOpts().CUDA ||
        FE.Inputs.front().getKind().isHeaderUnit() ||
        FE.Inputs.front().getKind().getFormat() == InputKind::Precompiled ||
        !FE.Plugins.empty() || !FE.AddPluginActions.empty() ||
        !FE.ActionName.empty() || !FE.LLVMArgs.empty() ||
        !PP.ImplicitPCHInclude.empty() || !PP.ChainedIncludes.empty())
      return Fail(
          "rebuild queries require a single C++ TU without plugins or PCH");
    if (Session) {
      std::lock_guard<std::mutex> Lock(Session->Mutex);
      if (Session->InvocationCache.size() < Session->MaxInvocations)
        Session->InvocationCache.try_emplace(
            CacheKey, std::make_unique<CompilerInvocation>(*Invocation));
    }
  }
  auto &FE = Invocation->getFrontendOpts();

  auto Input = llvm::MemoryBuffer::getMemBuffer("", "<rebuild-query>");
  FE = FrontendOptions();
  FE.ProgramAction = frontend::QueryModuleRebuildInfo;
  FE.Inputs.emplace_back(Input->getMemBufferRef(), InputKind(Language::CXX));
  FE.ModuleRebuildQuerySnapshotPath = AbsolutePath(Options->SnapshotPath);
  FE.ModuleRebuildQueryReasons = Reasons != nullptr;
  Invocation->getDependencyOutputOpts() = DependencyOutputOptions();
  Invocation->getDiagnosticOpts().ShowCarets = false;
  Invocation->getDiagnosticOpts().setFormat(DiagnosticOptions::Clang);
  Invocation->getFileSystemOpts().WorkingDir = Options->WorkingDirectory;
  auto &HS = Invocation->getHeaderSearchOpts();
  HS.PrebuiltModuleFiles = std::move(Modules);
  HS.PrebuiltModulePaths.clear();
  HS.ModuleCachePruneInterval = 0;
  HS.ImplicitModuleMaps = false;
  HS.Verbose = false;
  Invocation->getLangOpts().ImplicitModules = false;
  ApplyVFSOverlays(HS.VFSOverlayFiles);
  HS.VFSOverlayFiles.clear();
  if (Diags->hasErrorOccurred())
    return Fail(Diagnostics);

  CompilerInstance Compiler(std::move(Invocation));
  Compiler.setDiagnostics(Diags.get());
  Compiler.setVirtualFileSystem(VFS);
  Compiler.createFileManager();
  Compiler.getPCHContainerOperations()->registerReader(
      std::make_unique<ObjectFilePCHContainerReader>());
  ModuleRebuildQueryCache QueryCache;
  if (Session) {
    QueryCache.DigestProvider = [Session](StringRef Path, StringRef Bytes) {
      return Session->getOrComputeDigest(Path, Bytes);
    };
  }
  ModuleRebuildQueryResult Result;
  QueryModuleRebuildInfoAction Action(Result, std::move(UnchangedModules),
                                      Session ? &QueryCache : nullptr);
  bool Success = false;
  // Honor existing crash recovery without installing process-wide signal
  // handlers. Embedders such as the JVM use SIGSEGV for their own execution.
  // Keep owners outside the callback and alive until CRC runs its cleanups.
  llvm::CrashRecoveryContext CRC;
  if (!RunSafely(CRC, [&] {
        noteBottomOfStack();
        Success = Compiler.ExecuteAction(Action);
      }))
    return Fail("crash detected during module rebuild query");
  if (Reasons)
    copyRebuildQueryReasons(Result.Reasons, *Reasons);
  if (Result.Completed && Result.ConfirmedRebuild)
    return CXRebuildQuery_Rebuild;
  if (!Result.Error.empty()) {
    if (!Diagnostics.empty())
      Result.Error += "\n" + Diagnostics;
    return Fail(Result.Error);
  }
  if (!Success || !Result.Completed || Result.NeedsRebuild)
    return Fail(Diagnostics.empty() ? "rebuild query failed" : Diagnostics);
  return CXRebuildQuery_NoRebuild;
}

CXRebuildQueryResult
clang_queryModuleRebuild(const CXRebuildQueryOptions *Options, char *ErrorBuffer,
                         size_t ErrorBufferSize,
                         CXRebuildQueryReasons *Reasons) {
  return queryModuleRebuildImpl(nullptr, Options, ErrorBuffer, ErrorBufferSize,
                                Reasons);
}

CXModuleRebuildSession clang_ModuleRebuildSession_create(unsigned options) {
  if (options != 0)
    return nullptr;
  return new CXModuleRebuildSessionImpl();
}

CXRebuildQueryResult clang_ModuleRebuildSession_query(
    CXModuleRebuildSession Session, const CXRebuildQueryOptions *Options,
    char *ErrorBuffer, size_t ErrorBufferSize, CXRebuildQueryReasons *Reasons) {
  if (!Session) {
    if (ErrorBuffer && ErrorBufferSize) {
      StringRef Msg = "invalid rebuild query session";
      size_t Size = std::min(Msg.size(), ErrorBufferSize - 1);
      memcpy(ErrorBuffer, Msg.data(), Size);
      ErrorBuffer[Size] = '\0';
    }
    return CXRebuildQuery_Unknown;
  }
  return queryModuleRebuildImpl(Session, Options, ErrorBuffer, ErrorBufferSize,
                                Reasons);
}

void clang_ModuleRebuildSession_dispose(CXModuleRebuildSession Session) {
  delete Session;
}

void clang_disposeRebuildQueryReasons(CXRebuildQueryReasons *Reasons) {
  if (!Reasons)
    return;
  free(const_cast<CXRebuildQueryReason *>(Reasons->Items));
  *Reasons = {};
}
