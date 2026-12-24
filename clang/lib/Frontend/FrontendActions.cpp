//===--- FrontendActions.cpp ----------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "clang/Frontend/FrontendActions.h"
#include "clang/AST/ASTConsumer.h"
#include "clang/AST/Decl.h"
#include "clang/Basic/DiagnosticFrontend.h"
#include "clang/Basic/FileManager.h"
#include "clang/Basic/LangStandard.h"
#include "clang/Basic/Module.h"
#include "clang/Basic/TargetInfo.h"
#include "clang/Frontend/ASTConsumers.h"
#include "clang/Frontend/ASTUnit.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/MultiplexConsumer.h"
#include "clang/Frontend/TUSnapshot.h"
#include "clang/Frontend/Utils.h"
#include "clang/Lex/DependencyDirectivesScanner.h"
#include "clang/Lex/HeaderSearch.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Lex/PreprocessorOptions.h"
#include "clang/Parse/ParseHLSLRootSignature.h"
#include "clang/Serialization/ASTReader.h"
#include "clang/Serialization/ASTWriter.h"
#include "clang/Serialization/DeclImpact.h"
#include "clang/Serialization/ModuleFile.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Config/llvm-config.h" // for LLVM_HOST_TRIPLE
#include "llvm/Support/Endian.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/IOSandbox.h"
#include "llvm/Support/JSON.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/TimeProfiler.h"
#include "llvm/Support/YAMLTraits.h"
#include "llvm/Support/raw_ostream.h"
#include <memory>
#include <optional>
#include <system_error>

using namespace clang;

namespace {
using RebuildReason = ModuleRebuildQueryReason;

static StringRef toString(TUSnapshot::DeclDepSource Source) {
  switch (Source) {
  case TUSnapshot::DeclDepSource::AST:
    return "ast";
  case TUSnapshot::DeclDepSource::Sema:
    return "sema";
  case TUSnapshot::DeclDepSource::CodeGen:
    return "codegen";
  }

  llvm_unreachable("unknown decl dependency source");
}

static std::string buildDeclDisplayName(StringRef DeclKind, StringRef Identity) {
  if (DeclKind.empty())
    return Identity.str();
  if (Identity.empty())
    return DeclKind.str();

  std::string DisplayName = DeclKind.str();
  DisplayName += ' ';
  DisplayName += Identity;
  return DisplayName;
}

static std::string buildModuleFileNotFoundDetail(StringRef ModuleUnit) {
  std::string Detail = "module-file-not-found-for:";
  Detail += ModuleUnit;
  return Detail;
}

static RebuildReason makeRebuildReason(StringRef Kind, StringRef ModuleUnit,
                                       StringRef Identity, StringRef DeclKind,
                                       StringRef Detail,
                                       StringRef DisplayName = "",
                                       StringRef Source = "") {
  RebuildReason Reason{Kind.str(),       ModuleUnit.str(),  Identity.str(),
                       DeclKind.str(),   DisplayName.str(), Source.str(),
                       Detail.str()};
  if (!Reason.DisplayName.empty())
    return Reason;

  if (Kind.starts_with("decl-"))
    Reason.DisplayName = buildDeclDisplayName(DeclKind, Identity);
  else if (Kind.starts_with("macro-"))
    Reason.DisplayName = Identity.str();
  else if (Kind.starts_with("module-"))
    Reason.DisplayName = ModuleUnit.str();

  return Reason;
}

static RebuildReason makeDeclImpactCycleReason(const TUSnapshot::DeclDep &Dep) {
  // Selection also returns the sentinel for a provider without a compatible
  // selection index. A snapshot containing it cannot identify a cycle.
  if (Dep.Kind == "template_selection")
    return makeRebuildReason("template-selection-unavailable", Dep.ModuleUnit,
                             TUSnapshot::hexString(Dep.Identity), Dep.Kind,
                             "template-selection-impact-unavailable",
                             Dep.DisplayName, toString(Dep.Source));
  return makeRebuildReason("decl-impact-cycle", Dep.ModuleUnit,
                           TUSnapshot::hexString(Dep.Identity), Dep.Kind,
                           "decl-impact-cycle-detected-contact-developer",
                           Dep.DisplayName, toString(Dep.Source));
}

static void emitModuleRebuildQueryResult(llvm::raw_ostream &Out,
                                         bool NeedsRebuild,
                                         ArrayRef<RebuildReason> Reasons,
                                         bool EmitReasons) {
  llvm::json::OStream J(Out, 2);
  J.objectBegin();
  J.attribute("version", 1);
  J.attribute("needs_rebuild", NeedsRebuild);
  if (EmitReasons) {
    J.attributeArray("reasons", [&] {
      for (const RebuildReason &Reason : Reasons) {
        J.objectBegin();
        J.attribute("kind", Reason.Kind);
        if (!Reason.ModuleUnit.empty())
          J.attribute("module_unit", Reason.ModuleUnit);
        if (!Reason.Identity.empty())
          J.attribute("identity", Reason.Identity);
        if (!Reason.DeclKind.empty())
          J.attribute("decl_kind", Reason.DeclKind);
        J.attribute("display_name", Reason.DisplayName);
        if (!Reason.Source.empty())
          J.attribute("source", Reason.Source);
        J.attribute("detail", Reason.Detail);
        J.objectEnd();
      }
    });
  }
  J.objectEnd();
  Out << "\n";
}

static std::optional<std::string>
resolveNamedModuleFileFromPrebuiltPaths(const HeaderSearchOptions &HSOpts,
                                        StringRef ModuleName,
                                        FileManager *FM = nullptr) {
  SmallString<128> ModuleFileName(ModuleName);
  std::replace(ModuleFileName.begin(), ModuleFileName.end(), ':', '-');

  auto BypassSandbox = llvm::sys::sandbox::scopedDisable();
  for (const std::string &Dir : HSOpts.PrebuiltModulePaths) {
    SmallString<256> Candidate(Dir);
    llvm::sys::path::append(Candidate, ModuleFileName);
    Candidate += ".pcm";
    if (FM ? FM->getOptionalFileRef(Candidate).has_value()
           : llvm::sys::fs::exists(Candidate))
      return std::string(Candidate);
  }

  return std::nullopt;
}

static std::optional<std::string>
resolveNamedModuleFile(const HeaderSearchOptions &HSOpts, StringRef ModuleName,
                       FileManager *FM = nullptr) {
  auto It = HSOpts.PrebuiltModuleFiles.find(ModuleName);
  if (It != HSOpts.PrebuiltModuleFiles.end())
    return It->second;

  return resolveNamedModuleFileFromPrebuiltPaths(HSOpts, ModuleName, FM);
}

static llvm::Expected<llvm::StringSet<>>
loadUnchangedModuleNames(StringRef Path, const TUSnapshot &Snapshot,
                         FileManager *FM = nullptr) {
  auto BypassSandbox = llvm::sys::sandbox::scopedDisable();
  auto Buffer = FM ? FM->getBufferForFile(Path) : llvm::MemoryBuffer::getFile(Path);
  if (!Buffer)
    return llvm::errorCodeToError(Buffer.getError());
  auto Value = llvm::json::parse((*Buffer)->getBuffer());
  if (!Value)
    return Value.takeError();
  auto *Object = Value->getAsObject();
  if (!Object || Object->getInteger("version") != 1)
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "unsupported unchanged-modules version");
  auto *Names = Object->getArray("unchanged_modules");
  if (!Names)
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "unchanged_modules must be an array");

  llvm::StringSet<> SnapshotModules;
  for (const auto &Module : Snapshot.Modules)
    SnapshotModules.insert(Module.ModuleUnitName);
  llvm::StringSet<> UnchangedModules;
  for (const auto &Entry : *Names) {
    auto Name = Entry.getAsString();
    if (!Name || Name->empty() || !SnapshotModules.contains(*Name))
      return llvm::createStringError(
          llvm::inconvertibleErrorCode(),
          "unchanged module must name a module in the snapshot");
    UnchangedModules.insert(*Name);
  }
  return UnchangedModules;
}

} // namespace
//===----------------------------------------------------------------------===//
// Custom Actions
//===----------------------------------------------------------------------===//

std::unique_ptr<ASTConsumer>
InitOnlyAction::CreateASTConsumer(CompilerInstance &CI, StringRef InFile) {
  return std::make_unique<ASTConsumer>();
}

void InitOnlyAction::ExecuteAction() {
}

// Basically PreprocessOnlyAction::ExecuteAction.
void ReadPCHAndPreprocessAction::ExecuteAction() {
  Preprocessor &PP = getCompilerInstance().getPreprocessor();

  // Ignore unknown pragmas.
  PP.IgnorePragmas();

  Token Tok;
  // Start parsing the specified input file.
  PP.EnterMainSourceFile();
  do {
    PP.Lex(Tok);
  } while (Tok.isNot(tok::eof));
}

std::unique_ptr<ASTConsumer>
ReadPCHAndPreprocessAction::CreateASTConsumer(CompilerInstance &CI,
                                              StringRef InFile) {
  return std::make_unique<ASTConsumer>();
}

//===----------------------------------------------------------------------===//
// AST Consumer Actions
//===----------------------------------------------------------------------===//

std::unique_ptr<ASTConsumer>
ASTPrintAction::CreateASTConsumer(CompilerInstance &CI, StringRef InFile) {
  if (std::unique_ptr<raw_ostream> OS =
          CI.createDefaultOutputFile(false, InFile))
    return CreateASTPrinter(std::move(OS), CI.getFrontendOpts().ASTDumpFilter);
  return nullptr;
}

std::unique_ptr<ASTConsumer>
ASTDumpAction::CreateASTConsumer(CompilerInstance &CI, StringRef InFile) {
  // Dumping the AST shows documentation comments.
  CI.getLangOpts().CommentOpts.RetainComments = true;
  const FrontendOptions &Opts = CI.getFrontendOpts();
  return CreateASTDumper(nullptr /*Dump to stdout.*/, Opts.ASTDumpFilter,
                         Opts.ASTDumpFilterPath, Opts.ASTDumpDecls,
                         Opts.ASTDumpAll, Opts.ASTDumpLookups,
                         Opts.ASTDumpDeclTypes, Opts.ASTDumpFormat);
}

std::unique_ptr<ASTConsumer>
ASTDeclListAction::CreateASTConsumer(CompilerInstance &CI, StringRef InFile) {
  return CreateASTDeclNodeLister();
}

std::unique_ptr<ASTConsumer>
ASTViewAction::CreateASTConsumer(CompilerInstance &CI, StringRef InFile) {
  return CreateASTViewer();
}

std::unique_ptr<ASTConsumer>
GeneratePCHAction::CreateASTConsumer(CompilerInstance &CI, StringRef InFile) {
  std::string Sysroot;
  if (!ComputeASTConsumerArguments(CI, /*ref*/ Sysroot))
    return nullptr;

  std::string OutputFile;
  std::unique_ptr<raw_pwrite_stream> OS =
      CreateOutputFile(CI, InFile, /*ref*/ OutputFile, SetOnlyIfDifferent);
  if (!OS)
    return nullptr;

  if (!CI.getFrontendOpts().RelocatablePCH)
    Sysroot.clear();

  const auto &FrontendOpts = CI.getFrontendOpts();
  auto Buffer = std::make_shared<PCHBuffer>();
  std::vector<std::unique_ptr<ASTConsumer>> Consumers;
  Consumers.push_back(std::make_unique<PCHGenerator>(
      CI.getPreprocessor(), CI.getModuleCache(), OutputFile, Sysroot, Buffer,
      CI.getCodeGenOpts(), FrontendOpts.ModuleFileExtensions,
      CI.getPreprocessorOpts().AllowPCHWithCompilerErrors,
      FrontendOpts.IncludeTimestamps, FrontendOpts.BuildingImplicitModule));
  Consumers.push_back(CI.getPCHContainerWriter().CreatePCHContainerGenerator(
      CI, std::string(InFile), OutputFile, std::move(OS), Buffer));

  return std::make_unique<MultiplexConsumer>(std::move(Consumers));
}

bool GeneratePCHAction::ComputeASTConsumerArguments(CompilerInstance &CI,
                                                    std::string &Sysroot) {
  Sysroot = CI.getHeaderSearchOpts().Sysroot;
  if (CI.getFrontendOpts().RelocatablePCH &&
      CI.getHeaderSearchOpts().PCHBaseDirIsCwd) {
    CI.getDiagnostics().Report(diag::err_pch_base_dir_is_cwd_relocatable);
    return false;
  }
  if (CI.getFrontendOpts().RelocatablePCH && Sysroot.empty()) {
    CI.getDiagnostics().Report(diag::err_relocatable_without_isysroot);
    return false;
  }

  return true;
}

std::unique_ptr<llvm::raw_pwrite_stream>
GeneratePCHAction::CreateOutputFile(CompilerInstance &CI, StringRef InFile,
                                    std::string &OutputFile,
                                    bool SetOnlyIfDifferent) {
  // Because this is exposed via libclang we must disable RemoveFileOnSignal.
  std::unique_ptr<raw_pwrite_stream> OS = CI.createDefaultOutputFile(
      /*Binary=*/true, InFile, /*Extension=*/"", /*RemoveFileOnSignal=*/false,
      /*CreateMissingDirectories=*/false, /*ForceUseTemporary=*/false,
      SetOnlyIfDifferent);
  if (!OS)
    return nullptr;

  OutputFile = CI.getFrontendOpts().OutputFile;
  return OS;
}

bool GeneratePCHAction::shouldEraseOutputFiles() {
  if (getCompilerInstance().getPreprocessorOpts().AllowPCHWithCompilerErrors)
    return false;
  return ASTFrontendAction::shouldEraseOutputFiles();
}

bool GeneratePCHAction::BeginSourceFileAction(CompilerInstance &CI) {
  CI.getLangOpts().CompilingPCH = true;
  return ASTFrontendAction::BeginSourceFileAction(CI);
}

std::vector<std::unique_ptr<ASTConsumer>>
GenerateModuleAction::CreateMultiplexConsumer(CompilerInstance &CI,
                                              StringRef InFile) {
  if (!OS)
    OS = CreateOutputFile(CI, InFile);
  if (!OS)
    return {};

  std::string OutputFile = CI.getFrontendOpts().OutputFile;
  std::string Sysroot;

  auto Buffer = std::make_shared<PCHBuffer>();
  std::vector<std::unique_ptr<ASTConsumer>> Consumers;

  Consumers.push_back(std::make_unique<PCHGenerator>(
      CI.getPreprocessor(), CI.getModuleCache(), OutputFile, Sysroot, Buffer,
      CI.getCodeGenOpts(), CI.getFrontendOpts().ModuleFileExtensions,
      /*AllowASTWithErrors=*/
      +CI.getFrontendOpts().AllowPCMWithCompilerErrors,
      /*IncludeTimestamps=*/
      +CI.getFrontendOpts().BuildingImplicitModule &&
          +CI.getFrontendOpts().IncludeTimestamps,
      /*BuildingImplicitModule=*/+CI.getFrontendOpts().BuildingImplicitModule));
  Consumers.push_back(CI.getPCHContainerWriter().CreatePCHContainerGenerator(
      CI, std::string(InFile), OutputFile, std::move(OS), Buffer));
  return Consumers;
}

std::unique_ptr<ASTConsumer>
GenerateModuleAction::CreateASTConsumer(CompilerInstance &CI,
                                        StringRef InFile) {
  std::vector<std::unique_ptr<ASTConsumer>> Consumers =
      CreateMultiplexConsumer(CI, InFile);
  if (Consumers.empty())
    return nullptr;

  return std::make_unique<MultiplexConsumer>(std::move(Consumers));
}

bool GenerateModuleAction::shouldEraseOutputFiles() {
  return !getCompilerInstance().getFrontendOpts().AllowPCMWithCompilerErrors &&
         ASTFrontendAction::shouldEraseOutputFiles();
}

bool GenerateModuleFromModuleMapAction::BeginSourceFileAction(
    CompilerInstance &CI) {
  if (!CI.getLangOpts().Modules) {
    CI.getDiagnostics().Report(diag::err_module_build_requires_fmodules);
    return false;
  }

  return GenerateModuleAction::BeginSourceFileAction(CI);
}

std::unique_ptr<raw_pwrite_stream>
GenerateModuleFromModuleMapAction::CreateOutputFile(CompilerInstance &CI,
                                                    StringRef InFile) {
  // If no output file was provided, figure out where this module would go
  // in the module cache.
  if (CI.getFrontendOpts().OutputFile.empty()) {
    StringRef ModuleMapFile = CI.getFrontendOpts().OriginalModuleMap;
    if (ModuleMapFile.empty())
      ModuleMapFile = InFile;

    HeaderSearch &HS = CI.getPreprocessor().getHeaderSearchInfo();
    ModuleFileName FileName = HS.getCachedModuleFileName(
        CI.getLangOpts().CurrentModule, ModuleMapFile);
    CI.getFrontendOpts().OutputFile = FileName.str();
  }

  // Because this is exposed via libclang we must disable RemoveFileOnSignal.
  return CI.createDefaultOutputFile(/*Binary=*/true, InFile, /*Extension=*/"",
                                    /*RemoveFileOnSignal=*/false,
                                    /*CreateMissingDirectories=*/true,
                                    /*ForceUseTemporary=*/true,
                                    /*SetOnlyIfDifferent=*/SetOnlyIfDifferent);
}

bool GenerateModuleInterfaceAction::PrepareToExecuteAction(
    CompilerInstance &CI) {
  // Documentation comments must still be serialized into the BMI
  // so importers can query them.
  CI.getLangOpts().CommentOpts.RetainComments = true;

  for (const auto &FIF : CI.getFrontendOpts().Inputs) {
    if (const auto InputFormat = FIF.getKind().getFormat();
        InputFormat != InputKind::Format::Source) {
      CI.getDiagnostics().Report(
          diag::err_frontend_action_unsupported_input_format)
          << "module interface compilation" << FIF.getFile() << InputFormat;
      return false;
    }
  }
  return GenerateModuleAction::PrepareToExecuteAction(CI);
}

bool GenerateModuleInterfaceAction::BeginSourceFileAction(
    CompilerInstance &CI) {
  CI.getLangOpts().setCompilingModule(LangOptions::CMK_ModuleInterface);

  return GenerateModuleAction::BeginSourceFileAction(CI);
}

std::unique_ptr<ASTConsumer>
GenerateModuleInterfaceAction::CreateASTConsumer(CompilerInstance &CI,
                                                 StringRef InFile) {
  std::vector<std::unique_ptr<ASTConsumer>> Consumers;

  if (CI.getFrontendOpts().GenReducedBMI &&
      !CI.getFrontendOpts().ModuleOutputPath.empty()) {
    Consumers.push_back(std::make_unique<ReducedBMIGenerator>(
        CI.getPreprocessor(), CI.getModuleCache(),
        CI.getFrontendOpts().ModuleOutputPath, CI.getCodeGenOpts(),
        +CI.getFrontendOpts().AllowPCMWithCompilerErrors));
  }

  Consumers.push_back(std::make_unique<CXX20ModulesGenerator>(
      CI.getPreprocessor(), CI.getModuleCache(),
      CI.getFrontendOpts().OutputFile, CI.getCodeGenOpts(),
      +CI.getFrontendOpts().AllowPCMWithCompilerErrors));

  return std::make_unique<MultiplexConsumer>(std::move(Consumers));
}

std::unique_ptr<raw_pwrite_stream>
GenerateModuleInterfaceAction::CreateOutputFile(CompilerInstance &CI,
                                                StringRef InFile) {
  return CI.createDefaultOutputFile(/*Binary=*/true, InFile, "pcm");
}

std::unique_ptr<ASTConsumer>
GenerateReducedModuleInterfaceAction::CreateASTConsumer(CompilerInstance &CI,
                                                        StringRef InFile) {
  return std::make_unique<ReducedBMIGenerator>(
      CI.getPreprocessor(), CI.getModuleCache(),
      CI.getFrontendOpts().OutputFile, CI.getCodeGenOpts());
}

bool GenerateHeaderUnitAction::BeginSourceFileAction(CompilerInstance &CI) {
  if (!CI.getLangOpts().CPlusPlusModules) {
    CI.getDiagnostics().Report(diag::err_module_interface_requires_cpp_modules);
    return false;
  }
  CI.getLangOpts().setCompilingModule(LangOptions::CMK_HeaderUnit);
  return GenerateModuleAction::BeginSourceFileAction(CI);
}

std::unique_ptr<raw_pwrite_stream>
GenerateHeaderUnitAction::CreateOutputFile(CompilerInstance &CI,
                                           StringRef InFile) {
  return CI.createDefaultOutputFile(/*Binary=*/true, InFile, "pcm");
}

SyntaxOnlyAction::~SyntaxOnlyAction() {
}

std::unique_ptr<ASTConsumer>
SyntaxOnlyAction::CreateASTConsumer(CompilerInstance &CI, StringRef InFile) {
  return std::make_unique<ASTConsumer>();
}

std::unique_ptr<ASTConsumer>
DumpModuleInfoAction::CreateASTConsumer(CompilerInstance &CI,
                                        StringRef InFile) {
  return std::make_unique<ASTConsumer>();
}

QueryModuleRebuildInfoAction::QueryModuleRebuildInfoAction(
    ModuleRebuildQueryResult &Result, std::vector<std::string> UnchangedModules,
    const ModuleRebuildQueryCache *Cache)
    : Result(&Result), UnchangedModuleNames(std::move(UnchangedModules)),
      QueryCache(Cache) {}

std::unique_ptr<ASTConsumer>
QueryModuleRebuildInfoAction::CreateASTConsumer(CompilerInstance &CI,
                                                StringRef InFile) {
  return std::make_unique<ASTConsumer>();
}

bool QueryModuleRebuildInfoAction::BeginInvocation(CompilerInstance &CI) {
  if (Result) {
    *Result = ModuleRebuildQueryResult();
    if (CI.getFrontendOpts().ModuleRebuildQuerySnapshotPath.empty())
      Result->Error = "snapshot-path-missing";
  }
  CI.getHeaderSearchOpts().ModuleFormat = "obj";
  // Query mode intentionally drives module loading from snapshot.modules only.
  // Clearing plain -fmodule-file=<BMI> inputs prevents the normal frontend path
  // from eagerly loading a module before ExecuteAction has compared it against
  // the snapshot's required module-unit set.
  CI.getFrontendOpts().ModuleFiles.clear();
  auto Loaded = TUSnapshot::loadFromFile(
      CI.getFrontendOpts().ModuleRebuildQuerySnapshotPath,
      CI.hasFileManager() ? &CI.getFileManager() : nullptr);
  if (Loaded) {
    Snapshot = std::make_shared<TUSnapshot>(std::move(*Loaded));
    // Legacy diagnostic queries always need AST lookup. Composable proofs can
    // also establish equality for diagnostics without registering AST state.
    CI.getFrontendOpts().ModuleRebuildQueryNeedsAST =
        !Result && CI.getFrontendOpts().ModuleRebuildQueryReasons &&
        (!Snapshot->LookupInputs || Snapshot->LookupInputs->Version < 2) &&
        llvm::any_of(Snapshot->DeclDeps, [](const auto &D) {
          return D.Kind == "overload_set" || D.Kind == "overload_name" ||
                 D.Kind == "member_lookup" || D.Kind == "template_selection";
        });
  } else {
    if (Result && Result->Error.empty())
      Result->Error = llvm::toString(Loaded.takeError());
    else
      consumeError(Loaded.takeError());
  }
  return true;
}

void QueryModuleRebuildInfoAction::ExecuteAction() {
  CompilerInstance &CI = getCompilerInstance();
  SmallVector<RebuildReason, 8> Reasons;
  const bool EmitReasons = CI.getFrontendOpts().ModuleRebuildQueryReasons;
  auto EmitResult = [&](bool NeedsRebuild) {
    if (Result) {
      Result->Completed = true;
      Result->NeedsRebuild = NeedsRebuild;
      Result->Reasons.assign(Reasons.begin(), Reasons.end());
      return;
    }
    llvm::raw_ostream &Out = OutputStream ? *OutputStream : llvm::outs();
    emitModuleRebuildQueryResult(Out, NeedsRebuild, Reasons, EmitReasons);
  };
  auto RecordError = [&](StringRef Error) {
    if (Result && Result->Error.empty())
      Result->Error = Error.str();
  };
  auto RecordChange = [&]() {
    if (Result)
      Result->ConfirmedRebuild = true;
    return true;
  };
  // The C API stops at the first input preventing reuse even with reasons, so
  // requesting reasons never changes its result.
  const bool StopAtFirst = !EmitReasons || Result;

  if (CI.getFrontendOpts().ModuleRebuildQuerySnapshotPath.empty()) {
    RecordError("snapshot-path-missing");
    if (EmitReasons)
      Reasons.push_back(makeRebuildReason("query-error", "", "", "",
                                          "snapshot-path-missing"));
    EmitResult(true);
    return;
  }

  if (!Snapshot) {
    RecordError("snapshot-load-failed");
    if (EmitReasons)
      Reasons.push_back(
          makeRebuildReason("query-error", "", "", "", "snapshot-load-failed"));
    EmitResult(true);
    return;
  }

  if (Snapshot->Version != TUSnapshot::CurrentVersion) {
    RecordError("snapshot-version-unsupported");
    if (EmitReasons)
      Reasons.push_back(makeRebuildReason("snapshot-version-mismatch", "", "",
                                          "", "snapshot-version-unsupported"));
    EmitResult(true);
    return;
  }

  llvm::StringSet<> UnchangedModules;
  StringRef UnchangedPath =
      CI.getFrontendOpts().ModuleRebuildQueryUnchangedModulesPath;
  if (Result) {
    llvm::StringSet<> SnapshotModules;
    for (const auto &Module : Snapshot->Modules)
      SnapshotModules.insert(Module.ModuleUnitName);
    for (const std::string &Name : UnchangedModuleNames) {
      if (Name.empty() || !SnapshotModules.contains(Name)) {
        RecordError("unchanged module must name a module in the snapshot: '" +
                    Name + "'");
        if (EmitReasons)
          Reasons.push_back(makeRebuildReason("query-error", Name, "", "",
                                              "unchanged-modules-load-failed"));
        EmitResult(true);
        return;
      }
      UnchangedModules.insert(Name);
    }
  } else if (!UnchangedPath.empty()) {
    auto Names = loadUnchangedModuleNames(
        UnchangedPath, *Snapshot,
        CI.hasFileManager() ? &CI.getFileManager() : nullptr);
    if (!Names) {
      consumeError(Names.takeError());
      if (EmitReasons)
        Reasons.push_back(makeRebuildReason("query-error", "", "", "",
                                            "unchanged-modules-load-failed"));
      EmitResult(true);
      return;
    }
    UnchangedModules = std::move(*Names);
  }

  auto Cycle = llvm::find_if(Snapshot->DeclDeps, [](const auto &Dep) {
    return serialization::isDeclImpactCycleSentinel(Dep.Impact);
  });
  // The boolean CLI answer is already known. The C API distinguishes an
  // incompatible input (Unknown) from a conservative rebuild.
  if (!Result && !EmitReasons && Cycle != Snapshot->DeclDeps.end()) {
    EmitResult(true);
    return;
  }

  // Hints remain useful with a full reader. They waive impact comparisons,
  // not the AST imports needed to resolve a changed module's overloads.
  llvm::StringMap<FileEntryRef> UnchangedFiles;
  for (const auto &Entry : UnchangedModules) {
    auto Path = resolveNamedModuleFile(CI.getHeaderSearchOpts(), Entry.first(),
                                       &CI.getFileManager());
    if (Path)
      if (auto File = CI.getFileManager().getOptionalFileRef(*Path))
        UnchangedFiles.try_emplace(Entry.first(), *File);
  }
  auto IsUnchanged = [&](StringRef Name) {
    return UnchangedFiles.contains(Name);
  };
  bool AllUnchanged = llvm::all_of(Snapshot->Modules, [&](const auto &M) {
    return IsUnchanged(M.ModuleUnitName);
  });
  // Cycles and orphan deps must never be waived by hints.
  if (AllUnchanged &&
      llvm::all_of(
          Snapshot->DeclDeps,
          [&](const auto &D) {
            return !serialization::isDeclImpactCycleSentinel(D.Impact) &&
                   (D.Kind == "overload_name" ||
                    D.Kind == "template_selection" ||
                    IsUnchanged(D.ModuleUnit));
          }) &&
      llvm::all_of(Snapshot->MacroDeps,
                   [&](const auto &D) { return IsUnchanged(D.ModuleUnit); })) {
    // Preserve the no-import fast path, but still bind the reference manifest
    // to the exact output artifact. Hints have already been limited to names
    // in Snapshot.Modules, so an orphan serialized provider is rejected too.
    auto Valid = Snapshot->visitSerializedDeclReferences(
        CI.getFileManager(),
        [&](StringRef Provider, StringRef) { return IsUnchanged(Provider); });
    bool NeedsRebuild = !Valid || !*Valid;
    if (NeedsRebuild) {
      std::string Detail = Valid ? "serialized-provider-not-in-snapshot"
                                 : llvm::toString(Valid.takeError());
      RecordError(Detail);
      if (EmitReasons)
        Reasons.push_back(makeRebuildReason("query-error", "", "",
                                            "serialized-decl", Detail));
    }
    EmitResult(NeedsRebuild);
    return;
  }

  if (!CI.getASTReader())
    CI.createASTReader(/*IsModuleRebuildQuery=*/true);
  ASTReader *Reader = CI.getASTReader().get();

  if (Reader->isModuleRebuildQuery())
    Reader->setModuleRebuildQueryUnchangedModules(UnchangedFiles);

  // Index only concrete loaded ModuleFiles, not ModuleManager's module-map
  // metadata. Include recursively loaded imports without rescanning the chain
  // for every snapshot module. Failed loads roll back only their new modules;
  // the previously indexed prefix remains valid.
  llvm::StringMap<serialization::ModuleFile *> LoadedModulesByName;
  auto IndexLoadedModules = [&](unsigned Begin) {
    auto &Manager = Reader->getModuleManager();
    for (unsigned I = Begin, End = Manager.size(); I < End; ++I) {
      auto &MF = Manager[I];
      LoadedModulesByName.try_emplace(MF.ModuleName, &MF);
    }
  };
  IndexLoadedModules(0);

  llvm::StringSet<> FailedModuleLoads;
  auto LoadModule =
      [&](StringRef ModuleUnitName) -> serialization::ModuleFile * {
    if (auto *Loaded = LoadedModulesByName.lookup(ModuleUnitName))
      return Loaded;
    if (FailedModuleLoads.contains(ModuleUnitName))
      return nullptr;

    std::optional<std::string> ModuleFile = resolveNamedModuleFile(
        CI.getHeaderSearchOpts(), ModuleUnitName, &CI.getFileManager());
    if (!ModuleFile) {
      FailedModuleLoads.insert(ModuleUnitName);
      RecordError(buildModuleFileNotFoundDetail(ModuleUnitName));
      if (EmitReasons)
        Reasons.push_back(
            makeRebuildReason("module-missing", ModuleUnitName, "", "",
                              buildModuleFileNotFoundDetail(ModuleUnitName)));
      return nullptr;
    }

    unsigned NumModules = Reader->getModuleManager().size();
    serialization::ModuleFile *Loaded = nullptr;
    bool Success =
        CI.loadModuleFile(ModuleFileName::makeExplicit(*ModuleFile), Loaded);
    IndexLoadedModules(NumModules);
    if (!Success || !Loaded) {
      FailedModuleLoads.insert(ModuleUnitName);
      RecordError("prebuilt-module-load-failed:" + ModuleUnitName.str());
      if (EmitReasons)
        Reasons.push_back(makeRebuildReason("module-missing", ModuleUnitName,
                                            "", "",
                                            "prebuilt-module-load-failed"));
      return nullptr;
    }
    return Loaded;
  };

  // A sentinel is a conservative answer for compatible inputs. Validate the
  // unhinted PCMs first so it cannot mask a different compiler branch.
  auto ReportCycle = [&](const TUSnapshot::DeclDep &Dep) {
    if (Result)
      for (const auto &M : Snapshot->Modules)
        if (!IsUnchanged(M.ModuleUnitName) && !LoadModule(M.ModuleUnitName))
          return true;
    if (EmitReasons)
      Reasons.push_back(makeDeclImpactCycleReason(Dep));
    return RecordChange();
  };
  if (Result && Cycle != Snapshot->DeclDeps.end()) {
    EmitResult(ReportCycle(*Cycle));
    return;
  }

  std::unique_ptr<serialization::OverloadImpactCache> Overloads;
  std::unique_ptr<serialization::MemberLookupImpactCache> Members;
  std::unique_ptr<serialization::TemplateSelectionImpactCache> Selections;

  auto DeclNeedsRebuild = [&](const TUSnapshot::DeclDep &Dep,
                              serialization::ModuleFile *MF,
                              std::optional<uint64_t> Resolved = std::nullopt) {
    bool Unchanged = IsUnchanged(Dep.ModuleUnit);
    if (!MF && !Resolved && Dep.Kind != "overload_name" &&
        Dep.Kind != "template_selection" &&
        (!Unchanged || Dep.Kind == "overload_set" ||
         Dep.Kind == "member_lookup")) {
      RecordError(buildModuleFileNotFoundDetail(Dep.ModuleUnit));
      if (EmitReasons)
        Reasons.push_back(
            makeRebuildReason("module-missing", Dep.ModuleUnit,
                              TUSnapshot::hexString(Dep.Identity), Dep.Kind,
                              buildModuleFileNotFoundDetail(Dep.ModuleUnit),
                              Dep.DisplayName, toString(Dep.Source)));
      return true;
    }

    if (serialization::isDeclImpactCycleSentinel(Dep.Impact))
      return ReportCycle(Dep);

    if (Unchanged && Dep.Kind != "overload_set" &&
        Dep.Kind != "overload_name" && Dep.Kind != "member_lookup" &&
        Dep.Kind != "template_selection")
      return false;

    std::optional<uint64_t> CurrentImpact = Resolved;
    if (Resolved) {
      // A composed module proof or table-only comparison supplied the value.
    } else if (Dep.Kind == "template_selection") {
      if (!Selections)
        Selections =
            std::make_unique<serialization::TemplateSelectionImpactCache>(
                *Reader);
      CurrentImpact = Selections->compute(Dep.Identity);
    } else if (Dep.Kind == "member_lookup") {
      CurrentImpact = Members->compute(*Dep.MemberLookup);
    } else if (Dep.Kind == "overload_name") {
      CurrentImpact = Overloads->compute(*Dep.Lookup);
    } else if (Dep.Kind == "overload_set") {
      if (const auto *FD = dyn_cast_or_null<FunctionDecl>(
              Reader->lookupDeclByIdentity(*MF, Dep.Identity)))
        CurrentImpact = Overloads->compute(FD);
    } else {
      CurrentImpact = Reader->lookupDeclImpact(*MF, Dep.Identity);
    }
    if (!CurrentImpact) {
      // The DeclImpact table may not carry an entry for every decl kind
      // (e.g., ParmVarDecls, local variables, or GMF decls that were not
      // individually serialized).  Snapshot generation applies the same
      // fallback: when lookupDeclImpact returns nullopt, it stores
      // DeclIdentity as the impact value (see TUSnapshot.cpp).
      //
      // If the snapshot also lacked an entry (Dep.Impact == Dep.Identity),
      // the decl's impact hasn't changed - skip it.  If the snapshot had a
      // real impact value (Dep.Impact != Dep.Identity), the decl was
      // previously in the table but is now gone - report decl-missing.
      if (Dep.Kind != "overload_set" && Dep.Kind != "overload_name" &&
          Dep.Kind != "member_lookup" &&
          !StringRef(Dep.Kind).starts_with("class_") &&
          Dep.Kind != "legacy_record" && Dep.Impact == Dep.Identity)
        return false;

      if (EmitReasons)
        Reasons.push_back(makeRebuildReason(
            "decl-missing", Dep.ModuleUnit, TUSnapshot::hexString(Dep.Identity),
            Dep.Kind, "decl-impact-missing", Dep.DisplayName,
            toString(Dep.Source)));
      return RecordChange();
    }

    if (serialization::isDeclImpactCycleSentinel(*CurrentImpact)) {
      if (Dep.Kind != "member_lookup")
        return ReportCycle(Dep);
      RecordError("member-lookup-unavailable:" + Dep.ModuleUnit + ":" +
                  TUSnapshot::hexString(Dep.Identity));
      if (EmitReasons)
        Reasons.push_back(makeRebuildReason(
            "query-error", Dep.ModuleUnit, TUSnapshot::hexString(Dep.Identity),
            Dep.Kind, "member-lookup-unavailable", Dep.DisplayName,
            toString(Dep.Source)));
      return true;
    }

    if (*CurrentImpact != Dep.Impact) {
      if (EmitReasons) {
        std::string Detail = Dep.Kind;
        Detail += "-impact-changed";
        Reasons.push_back(
            makeRebuildReason("decl-impact-changed", Dep.ModuleUnit,
                              TUSnapshot::hexString(Dep.Identity), Dep.Kind,
                              Detail, Dep.DisplayName, toString(Dep.Source)));
      }
      return RecordChange();
    }
    return false;
  };

  llvm::DenseMap<serialization::ModuleFile *,
                 llvm::StringMap<std::optional<uint64_t>>>
      MacroImpacts;
  auto LookupMacro = [&](serialization::ModuleFile &MF, StringRef Key) {
    auto &Cache = MacroImpacts[&MF];
    auto [It, Inserted] = Cache.try_emplace(Key);
    if (Inserted)
      It->second = Reader->lookupMacroImpact(MF, Key);
    return It->second;
  };

  auto MacroNeedsRebuild = [&](const TUSnapshot::MacroDep &Dep,
                               serialization::ModuleFile *MF) {
    if (IsUnchanged(Dep.ModuleUnit))
      return false;
    if (!MF) {
      RecordError(buildModuleFileNotFoundDetail(Dep.ModuleUnit));
      if (EmitReasons)
        Reasons.push_back(makeRebuildReason(
            "module-missing", Dep.ModuleUnit, Dep.Identity, "macro",
            buildModuleFileNotFoundDetail(Dep.ModuleUnit)));
      return true;
    }

    std::optional<uint64_t> CurrentImpact =
        LookupMacro(*MF, getMacroImpactKey(Dep.Identity, Dep.Kind));
    if (!CurrentImpact && Dep.Kind == MacroDependencyKind::Numeric)
      CurrentImpact = LookupMacro(*MF, Dep.Identity);
    if (CurrentImpact && Dep.Kind == MacroDependencyKind::Definition)
      CurrentImpact = *CurrentImpact != 0;

    if (!CurrentImpact) {
      // Conditional reads also record names that were absent from a module.
      // Absence and an explicitly exported #undef have the same zero impact.
      if (Dep.Impact == 0)
        return false;
      if (EmitReasons)
        Reasons.push_back(makeRebuildReason("macro-missing", Dep.ModuleUnit,
                                            Dep.Identity, "macro",
                                            "macro-impact-missing"));
      return RecordChange();
    }

    if (*CurrentImpact != Dep.Impact) {
      if (EmitReasons)
        Reasons.push_back(makeRebuildReason(
            "macro-impact-changed", Dep.ModuleUnit, Dep.Identity, "macro",
            "macro-final-state-changed"));
      return RecordChange();
    }
    return false;
  };

  auto IsReplayedDependency = [](const TUSnapshot::DeclDep &D) {
    return D.Kind == "overload_set" || D.Kind == "overload_name" ||
           D.Kind == "member_lookup" || D.Kind == "template_selection";
  };
  // Probe the observed-name index with macros that actually exist. Empty
  // modules require no name probes; no names x modules result cache is built.
  llvm::StringMap<SmallVector<const TUSnapshot::MacroAbsence *, 2>> AbsentNames;
  for (const auto &D : Snapshot->MacroAbsences)
    // Absence depends on definedness, irrespective of the observation kind.
    // Numeric entries are optional; probe/visit the ordinary macro keys only.
    AbsentNames[D.Identity].push_back(&D);
  llvm::StringMap<unsigned> MacroModuleIDs;
  for (unsigned I = 0; I < Snapshot->MacroModules.size(); ++I)
    MacroModuleIDs.try_emplace(Snapshot->MacroModules[I], I);
  auto CheckMacroAbsences = [&](const TUSnapshot::ModuleUnitDep &Module,
                                serialization::ModuleFile *MF) {
    StringRef Name = Module.ModuleUnitName;
    if (!MF || IsUnchanged(Name))
      return false;
    // A source pragma can enable macro export without changing command-line
    // options. Providers omitted from per-name scopes still need this check.
    if (Module.NoExportedMacros && Reader->getMacroImpactEntryCount(*MF)) {
      if (EmitReasons)
        Reasons.push_back(makeRebuildReason("macro-impact-changed", Name, "",
                                            "macro", "macro-export-enabled"));
      return RecordChange();
    }
    if (AbsentNames.empty())
      return false;
    auto ModuleID = MacroModuleIDs.find(Name);
    if (ModuleID == MacroModuleIDs.end())
      return false;
    bool Changed = false;
    auto Check = [&](StringRef Key, uint64_t Impact) {
      if (!Impact)
        return true;
      auto It = AbsentNames.find(Key);
      if (It == AbsentNames.end())
        return true;
      for (const auto *D : It->second) {
        if (Snapshot->MacroScopes[D->Scope].contains(ModuleID->second)) {
          Changed = RecordChange();
          if (EmitReasons)
            Reasons.push_back(makeRebuildReason("macro-impact-changed", Name,
                                                D->Identity, "macro",
                                                "macro-final-state-changed"));
          // Old snapshots can contain the same name under several kinds or
          // scopes. One matching scope establishes this provider's change.
          return !StopAtFirst;
        }
      }
      return true;
    };
    // Choose the smaller side: a module with many unobserved exported macros
    // should not require a full table scan for a handful of observed names.
    if (Reader->getMacroImpactEntryCount(*MF) > AbsentNames.size()) {
      for (const auto &Entry : AbsentNames) {
        if (!llvm::any_of(Entry.second, [&](const auto *D) {
              return Snapshot->MacroScopes[D->Scope].contains(ModuleID->second);
            }))
          continue;
        if (!Check(Entry.first(),
                   Reader->lookupMacroImpact(*MF, Entry.first()).value_or(0)))
          break;
      }
    } else
      Reader->visitMacroImpacts(*MF, Check);
    return Changed;
  };
  std::optional<TUSnapshot::LookupInputComparison> LookupComparison;
  auto GetLookupComparison = [&]() -> const TUSnapshot::LookupInputComparison & {
    if (!LookupComparison) {
      if (Reader->isModuleRebuildQuery()) {
        llvm::function_ref<std::string(StringRef, StringRef)> DigestFn;
        if (QueryCache && QueryCache->DigestProvider)
          DigestFn = QueryCache->DigestProvider;
        LookupComparison = Snapshot->compareLookupInputs(
            *Reader, IsUnchanged, DigestFn, /*TrustVerifiedBinding=*/true);
      } else {
        LookupComparison.emplace();
        LookupComparison->Impacts.resize(Snapshot->DeclDeps.size());
      }
    }
    return *LookupComparison;
  };
  auto CheckReplayedDependencies = [&]() {
    if (!llvm::any_of(Snapshot->DeclDeps, IsReplayedDependency))
      return false;
    // Keep support for the old indivisible proof. New snapshots compose
    // per-module evidence, including inputs whose BMI was deliberately skipped.
    if (StopAtFirst && Reader->isModuleRebuildQuery() &&
        Snapshot->hasMatchingLookupInputs(*Reader))
      return false;
    const auto &Comparison = GetLookupComparison();
    bool Changed = false;
    bool NeedsAST = false;
    bool LoadedSelectionInputs = false;
    for (unsigned I = 0; I < Snapshot->DeclDeps.size(); ++I) {
      const auto &D = Snapshot->DeclDeps[I];
      if (!IsReplayedDependency(D))
        continue;
      if (D.Kind != "template_selection") {
        NeedsAST |= !Comparison.Impacts[I].has_value();
        continue;
      }
      // Template selection only reads impact tables. A changed selection can
      // decide a boolean query before any full AST reader is constructed.
      if (!Comparison.Impacts[I] && !LoadedSelectionInputs) {
        for (const auto &M : Snapshot->Modules)
          if (!LoadModule(M.ModuleUnitName)) {
            Changed = true;
            if (StopAtFirst)
              return true;
          }
        LoadedSelectionInputs = true;
      }
      if (DeclNeedsRebuild(D, nullptr, Comparison.Impacts[I])) {
        Changed = true;
        if (StopAtFirst)
          return true;
      }
    }
    if (!NeedsAST)
      return Changed;
    if (NeedsAST && Reader->isModuleRebuildQuery()) {
      // Query-only readers have not registered AST, macro or source-location
      // state. Replace one only after the cheap comparisons fail to decide.
      // Keep the PCM buffer cache; rebuild the reader's per-file AST state.
      LoadedModulesByName.clear();
      MacroImpacts.clear();
      Selections.reset();
      CI.setASTReader(nullptr);
      CI.getFrontendOpts().ModuleRebuildQueryNeedsAST = true;
      CI.createASTReader();
      Reader = CI.getASTReader().get();
    }
    // The stable cache begins only after the entire imported AST is available.
    for (const auto &M : Snapshot->Modules)
      if (!LoadModule(M.ModuleUnitName)) {
        Changed = true;
        if (StopAtFirst)
          return true;
      }
    // Enable sparse name-index lookup only after the complete named-module
    // closure has been imported. PCH/header-module mixtures and diagnostic
    // queries keep eager merging and its identifier/selector loading effects.
    Reader->setUseLazyDeclContextLookup(
        StopAtFirst && CI.getLangOpts().CPlusPlus && !CI.getLangOpts().ObjC &&
        Reader->getModuleManager().size() != 0 &&
        llvm::all_of(Reader->getModuleManager(), [](const auto &MF) {
          return MF.isModule() && MF.StandardCXXModule;
        }));
    Overloads = std::make_unique<serialization::OverloadImpactCache>(*Reader);
    if (!Snapshot->DirectImports.empty())
      Overloads->setVisibleModules(Snapshot->DirectImports);
    Members = std::make_unique<serialization::MemberLookupImpactCache>(*Reader);
    llvm::StringSet<> RequestedModules;
    for (const auto &M : Snapshot->Modules)
      RequestedModules.insert(M.ModuleUnitName);
    // Unresolved recipes can depend on materialization by earlier lookups.
    // Preserve their original replay order, including preparation by proven
    // recipes, whenever the conservative influence proof cannot avoid AST use.
    for (const auto &D : Snapshot->DeclDeps)
      if (IsReplayedDependency(D) && D.Kind != "template_selection") {
        auto *MF = RequestedModules.contains(D.ModuleUnit)
                       ? LoadedModulesByName.lookup(D.ModuleUnit)
                       : nullptr;
        if (DeclNeedsRebuild(D, MF)) {
          Changed = true;
          if (StopAtFirst)
            return true;
        }
      }
    return Changed;
  };

  // Check newly transitively loaded modules (not present in Snapshot->Modules)
  // that export macros, as well as transitive `export import` visibility drops
  // for modules referenced by this TU.
  auto CheckClosureInvariants = [&]() {
    llvm::StringSet<> SnapshotModuleSet;
    for (const auto &M : Snapshot->Modules)
      SnapshotModuleSet.insert(M.ModuleUnitName);
    for (auto &MF : Reader->getModuleManager()) {
      if (!MF.StandardCXXModule || MF.ModuleName.empty() ||
          SnapshotModuleSet.contains(MF.ModuleName))
        continue;
      if (Reader->getMacroImpactEntryCount(MF) > 0) {
        if (EmitReasons)
          Reasons.push_back(makeRebuildReason(
              "macro-impact-changed", MF.ModuleName, "", "macro",
              "transitive-macro-export-added"));
        return RecordChange();
      }
    }
    // Verify that any transitive module that was visible via `export import`
    // at compile time and still depended upon by this TU remains visible.
    if (!Snapshot->DirectImports.empty() &&
        !Snapshot->VisibleTransitiveImports.empty()) {
      llvm::StringSet<> DepModules;
      for (const auto &D : Snapshot->DeclDeps)
        if (!D.ModuleUnit.empty())
          DepModules.insert(D.ModuleUnit);
      for (const auto &M : Snapshot->MacroDeps)
        if (!M.ModuleUnit.empty())
          DepModules.insert(M.ModuleUnit);
      // A previously visible transitive module `WasVis` can only lose
      // visibility if some other module `M != WasVis` along an `export import`
      // path changed (C++20 module import graphs are DAGs). Checking this per
      // target avoids opening unchanged importers when only a leaf target
      // module changed.
      SmallVector<StringRef, 4> TargetsToCheck;
      for (const std::string &WasVis : Snapshot->VisibleTransitiveImports) {
        if (!DepModules.contains(WasVis))
          continue;
        bool PotentialBridgeChanged = llvm::any_of(
            Snapshot->Modules, [&](const auto &M) {
              return M.ModuleUnitName != WasVis &&
                     !IsUnchanged(M.ModuleUnitName);
            });
        if (PotentialBridgeChanged)
          TargetsToCheck.push_back(WasVis);
      }
      if (!TargetsToCheck.empty()) {
        {
          SmallVector<StringRef, 8> Worklist(Snapshot->DirectImports.begin(),
                                             Snapshot->DirectImports.end());
          llvm::StringSet<> CurrentVisible;
          llvm::StringMap<unsigned> ModuleIndices;
          if (Snapshot->LookupInputs &&
              Snapshot->LookupInputs->Modules.size() ==
                  Snapshot->Modules.size()) {
            for (unsigned I = 0; I < Snapshot->Modules.size(); ++I)
              ModuleIndices[Snapshot->Modules[I].ModuleUnitName] = I;
          }
          while (!Worklist.empty()) {
            StringRef Name = Worklist.pop_back_val();
            if (!CurrentVisible.insert(Name).second)
              continue;
            if (IsUnchanged(Name)) {
              if (auto *MF = LoadedModulesByName.lookup(Name)) {
                for (const auto &Exp : MF->ExportedNamedModuleImports)
                  Worklist.push_back(Exp);
              } else if (auto It = ModuleIndices.find(Name);
                         It != ModuleIndices.end()) {
                for (unsigned ExpIdx :
                     Snapshot->LookupInputs->Modules[It->second]
                         .ExportedImports)
                  if (ExpIdx < Snapshot->Modules.size())
                    Worklist.push_back(
                        Snapshot->Modules[ExpIdx].ModuleUnitName);
              }
              continue;
            }
            if (auto *MF = LoadModule(Name))
              for (const auto &Exp : MF->ExportedNamedModuleImports)
                Worklist.push_back(Exp);
          }
          bool AnyMissing = llvm::any_of(TargetsToCheck, [&](StringRef WasVis) {
            return !CurrentVisible.contains(WasVis);
          });
          if (AnyMissing) {
            SmallVector<std::string, 8> FallbackWorklist;
            for (const auto &Entry : CurrentVisible)
              FallbackWorklist.push_back(Entry.getKey().str());
            llvm::StringSet<> Expanded;
            while (!FallbackWorklist.empty()) {
              std::string Name = FallbackWorklist.pop_back_val();
              if (!Expanded.insert(Name).second)
                continue;
              if (auto *MF = LoadModule(Name))
                for (const auto &Exp : MF->ExportedNamedModuleImports) {
                  CurrentVisible.insert(Exp);
                  FallbackWorklist.push_back(Exp);
                }
            }
          }
          for (StringRef WasVis : TargetsToCheck) {
            if (!CurrentVisible.contains(WasVis)) {
              if (EmitReasons)
                Reasons.push_back(makeRebuildReason(
                    "module-visibility-changed", WasVis, "", "",
                    "reexport-removed"));
              return RecordChange();
            }
          }
        }
      }
    }
    return false;
  };

  auto CheckSerializedReferences = [&]() {
    llvm::TimeTraceScope TimeScope("Check Serialized Declaration References");
    llvm::StringMap<unsigned> RequiredModules;
    for (unsigned I = 0; I < Snapshot->Modules.size(); ++I)
      RequiredModules.try_emplace(Snapshot->Modules[I].ModuleUnitName, I);
    // When reusing a serialized PCM, every module recorded in its
    // MODULE_OFFSET_MAP must remain transitively reachable from its direct
    // imports, otherwise ReadModuleOffsetMap fails when importing the PCM.
    if (!Snapshot->SerializedASTs.empty() && !Snapshot->DirectImports.empty()) {
      bool AnyChanged = llvm::any_of(Snapshot->Modules, [&](const auto &M) {
        return !IsUnchanged(M.ModuleUnitName);
      });
      if (AnyChanged) {
        SmallVector<StringRef, 8> Worklist(Snapshot->DirectImports.begin(),
                                           Snapshot->DirectImports.end());
        llvm::StringSet<> Reachable;
        llvm::StringMap<unsigned> ModuleIndices;
        if (Snapshot->LookupInputs &&
            Snapshot->LookupInputs->Modules.size() == Snapshot->Modules.size())
          for (unsigned I = 0; I < Snapshot->Modules.size(); ++I)
            ModuleIndices[Snapshot->Modules[I].ModuleUnitName] = I;
        while (!Worklist.empty()) {
          StringRef Name = Worklist.pop_back_val();
          if (!Reachable.insert(Name).second)
            continue;
          if (IsUnchanged(Name)) {
            if (auto *MF = LoadedModulesByName.lookup(Name)) {
              for (const auto &Imp : MF->NamedModuleImports)
                Worklist.push_back(Imp);
            } else if (auto It = ModuleIndices.find(Name);
                       It != ModuleIndices.end()) {
              for (unsigned ImpIdx :
                   Snapshot->LookupInputs->Modules[It->second].Imports)
                if (ImpIdx < Snapshot->Modules.size())
                  Worklist.push_back(Snapshot->Modules[ImpIdx].ModuleUnitName);
            }
            continue;
          }
          if (auto *MF = LoadModule(Name))
            for (const auto &Imp : MF->NamedModuleImports)
              Worklist.push_back(Imp);
        }
        bool AnyMissing = llvm::any_of(Snapshot->Modules, [&](const auto &M) {
          return !Reachable.contains(M.ModuleUnitName);
        });
        if (AnyMissing) {
          SmallVector<std::string, 8> FallbackWorklist;
          for (const auto &Entry : Reachable)
            FallbackWorklist.push_back(Entry.getKey().str());
          llvm::StringSet<> Expanded;
          while (!FallbackWorklist.empty()) {
            std::string Name = FallbackWorklist.pop_back_val();
            if (!Expanded.insert(Name).second)
              continue;
            if (auto *MF = LoadModule(Name))
              for (const auto &Imp : MF->NamedModuleImports) {
                Reachable.insert(Imp);
                FallbackWorklist.push_back(Imp);
              }
          }
        }
        for (const auto &M : Snapshot->Modules) {
          if (!Reachable.contains(M.ModuleUnitName)) {
            RecordChange();
            if (EmitReasons)
              Reasons.push_back(makeRebuildReason(
                  "serialized-import-removed", M.ModuleUnitName, "",
                  "serialized-decl", "transitive-import-removed"));
            return true;
          }
        }
      }
    }
    auto Complete = Snapshot->visitSerializedDeclReferences(
        CI.getFileManager(), [&](StringRef Provider, StringRef Hashes) {
          auto Required = RequiredModules.find(Provider);
          if (Required == RequiredModules.end()) {
            RecordError("serialized-provider-not-in-snapshot");
            if (EmitReasons)
              Reasons.push_back(makeRebuildReason(
                  "query-error", Provider, "", "serialized-decl",
                  "serialized-provider-not-in-snapshot"));
            return false;
          }
          if (IsUnchanged(Provider))
            return true;
          // The validated proof binds the original provider bytes and the
          // serialized-reference manifest. Byte-identical providers preserve
          // their declarations, just as explicit unchanged hints do. Share
          // the comparison with replay rather than hashing the inputs twice.
          const auto &Comparison = GetLookupComparison();
          if (Required->second < Comparison.UnchangedModules.size() &&
              Comparison.UnchangedModules[Required->second])
            return true;
          auto *OriginalProvider = LoadModule(Provider);
          while (!Hashes.empty()) {
            uint64_t Hash = llvm::support::endian::read64le(Hashes.data());
            Hashes = Hashes.drop_front(8);
            if (OriginalProvider &&
                Reader->hasDeclWithIdentity(*OriginalProvider, Hash))
              continue;
            // The provider is an optimization hint, not part of ordinary API
            // identity. Search the current import closure (including any newly
            // added transitive partitions) when a declaration has moved.
            bool Found = false;
            for (const auto &M : Snapshot->Modules)
              LoadModule(M.ModuleUnitName);
            for (auto &MF : Reader->getModuleManager())
              if (MF.StandardCXXModule &&
                  Reader->hasDeclWithIdentity(MF, Hash)) {
                Found = true;
                break;
              }
            if (Found)
              continue;
            if (Result && !FailedModuleLoads.empty())
              return false;
            RecordChange();
            if (EmitReasons)
              Reasons.push_back(makeRebuildReason(
                  "serialized-decl-missing", Provider,
                  TUSnapshot::hexString(Hash), "serialized-decl",
                  "serialized-reference-unresolvable"));
            return false;
          }
          return true;
        });
    if (!Complete) {
      std::string Detail = llvm::toString(Complete.takeError());
      RecordError(Detail);
      if (EmitReasons)
        Reasons.push_back(makeRebuildReason("query-error", "", "",
                                            "serialized-decl", Detail));
      return true;
    }
    return !*Complete;
  };

  auto RecordOrphan = [&](StringRef ModuleUnit) {
    RecordError("dependency-module-not-in-snapshot:" + ModuleUnit.str());
    if (EmitReasons)
      Reasons.push_back(makeRebuildReason("query-error", ModuleUnit, "", "",
                                          "dependency-module-not-in-snapshot"));
  };

  if (StopAtFirst) {
    // loadFromFile normalizes each list by module name. Walk their ranges
    // together so a changed module can stop the query before unrelated modules
    // are opened. Only snapshot.modules may request loads; an orphan dependency
    // still requires a rebuild, even if its owner was loaded transitively.
    ArrayRef<TUSnapshot::DeclDep> DeclDeps = Snapshot->DeclDeps;
    while (!DeclDeps.empty() && (DeclDeps.front().Kind == "overload_name" ||
                                 DeclDeps.front().Kind == "template_selection"))
      DeclDeps = DeclDeps.drop_front();
    ArrayRef<TUSnapshot::MacroDep> MacroDeps = Snapshot->MacroDeps;
    for (const auto &ModuleUnit : Snapshot->Modules) {
      StringRef Name = ModuleUnit.ModuleUnitName;
      if (Name.empty())
        continue;

      if (!DeclDeps.empty() && DeclDeps.front().ModuleUnit < Name) {
        RecordOrphan(DeclDeps.front().ModuleUnit);
        EmitResult(true);
        return;
      }
      if (!MacroDeps.empty() && MacroDeps.front().ModuleUnit < Name) {
        RecordOrphan(MacroDeps.front().ModuleUnit);
        EmitResult(true);
        return;
      }

      bool Unchanged = IsUnchanged(Name);
      auto *MF = Unchanged ? nullptr : LoadModule(Name);
      if (!MF && !Unchanged) {
        EmitResult(true);
        return;
      }
      while (!DeclDeps.empty() && DeclDeps.front().ModuleUnit == Name) {
        if (!IsReplayedDependency(DeclDeps.front()) &&
            DeclNeedsRebuild(DeclDeps.front(), MF)) {
          EmitResult(true);
          return;
        }
        DeclDeps = DeclDeps.drop_front();
      }
      while (!MacroDeps.empty() && MacroDeps.front().ModuleUnit == Name) {
        if (MacroNeedsRebuild(MacroDeps.front(), MF)) {
          EmitResult(true);
          return;
        }
        MacroDeps = MacroDeps.drop_front();
      }
      if (CheckMacroAbsences(ModuleUnit, MF)) {
        EmitResult(true);
        return;
      }
    }
    bool Changed = !DeclDeps.empty() || !MacroDeps.empty();
    if (Changed)
      RecordOrphan(!DeclDeps.empty() ? StringRef(DeclDeps.front().ModuleUnit)
                                     : StringRef(MacroDeps.front().ModuleUnit));
    if (!Changed)
      Changed = CheckClosureInvariants();
    if (!Changed)
      Changed = CheckSerializedReferences();
    if (!Changed)
      Changed = CheckReplayedDependencies();
    EmitResult(Changed);
    return;
  }

  // Full diagnostics retain the original order: module failures, declaration
  // reasons, then macro reasons. Keep the requested-module map separate from
  // the loaded-module index so imports absent from snapshot.modules cannot
  // accidentally satisfy orphan dependencies.
  llvm::StringMap<serialization::ModuleFile *> ModuleUnitsByName;
  bool NeedsRebuild = false;
  for (const auto &ModuleUnit : Snapshot->Modules) {
    StringRef Name = ModuleUnit.ModuleUnitName;
    if (Name.empty() || IsUnchanged(Name))
      continue;
    if (auto *MF = LoadModule(Name))
      ModuleUnitsByName[Name] = MF;
    else
      NeedsRebuild = true;
  }
  for (const auto &Dep : Snapshot->DeclDeps)
    if (!IsReplayedDependency(Dep))
      NeedsRebuild |=
          DeclNeedsRebuild(Dep, ModuleUnitsByName.lookup(Dep.ModuleUnit));
  for (const auto &Dep : Snapshot->MacroDeps)
    NeedsRebuild |=
        MacroNeedsRebuild(Dep, ModuleUnitsByName.lookup(Dep.ModuleUnit));

  for (const auto &M : Snapshot->Modules)
    NeedsRebuild |=
        CheckMacroAbsences(M, ModuleUnitsByName.lookup(M.ModuleUnitName));
  NeedsRebuild |= CheckClosureInvariants();
  bool InvalidReferences = CheckSerializedReferences();
  NeedsRebuild |= InvalidReferences;
  if (!InvalidReferences)
    NeedsRebuild |= CheckReplayedDependencies();
  EmitResult(NeedsRebuild);
}

std::unique_ptr<ASTConsumer>
VerifyPCHAction::CreateASTConsumer(CompilerInstance &CI, StringRef InFile) {
  return std::make_unique<ASTConsumer>();
}

void VerifyPCHAction::ExecuteAction() {
  CompilerInstance &CI = getCompilerInstance();
  bool Preamble = CI.getPreprocessorOpts().PrecompiledPreambleBytes.first != 0;
  const std::string &Sysroot = CI.getHeaderSearchOpts().Sysroot;
  std::unique_ptr<ASTReader> Reader(new ASTReader(
      CI.getPreprocessor(), CI.getModuleCache(), &CI.getASTContext(),
      CI.getPCHContainerReader(), CI.getCodeGenOpts(),
      CI.getFrontendOpts().ModuleFileExtensions,
      Sysroot.empty() ? "" : Sysroot.c_str(),
      DisableValidationForModuleKind::None,
      /*AllowASTWithCompilerErrors*/ false,
      /*AllowConfigurationMismatch*/ true,
      /*ValidateSystemInputs*/ true, /*ForceValidateUserInputs*/ true));

  Reader->ReadAST(ModuleFileName::makeExplicit(getCurrentFile()),
                  Preamble ? serialization::MK_Preamble : serialization::MK_PCH,
                  SourceLocation(), ASTReader::ARR_ConfigurationMismatch);
}

namespace {
  /// AST reader listener that dumps module information for a module
  /// file.
  class DumpModuleInfoListener : public ASTReaderListener {
    llvm::raw_ostream &Out;
    FileManager &FileMgr;

  public:
    DumpModuleInfoListener(llvm::raw_ostream &Out, FileManager &FileMgr)
        : Out(Out), FileMgr(FileMgr) {}

#define DUMP_BOOLEAN(Value, Text)                       \
    Out.indent(4) << Text << ": " << (Value? "Yes" : "No") << "\n"

    bool ReadFullVersionInformation(StringRef FullVersion) override {
      Out.indent(2)
        << "Generated by "
        << (FullVersion == getClangFullRepositoryVersion()? "this"
                                                          : "a different")
        << " Clang: " << FullVersion << "\n";
      return ASTReaderListener::ReadFullVersionInformation(FullVersion);
    }

    void ReadModuleName(StringRef ModuleName) override {
      Out.indent(2) << "Module name: " << ModuleName << "\n";
    }
    void ReadModuleMapFile(StringRef ModuleMapPath) override {
      Out.indent(2) << "Module map file: " << ModuleMapPath << "\n";
    }

    bool ReadLanguageOptions(const LangOptions &LangOpts,
                             StringRef ModuleFilename, bool Complain,
                             bool AllowCompatibleDifferences) override {
      // FIXME: Replace with C++20 `using enum LangOptions::CompatibilityKind`.
      using CK = LangOptions::CompatibilityKind;

      Out.indent(2) << "Language options:\n";
#define LANGOPT(Name, Bits, Default, Compatibility, Description)               \
    if constexpr (CK::Compatibility != CK::Benign)                             \
      DUMP_BOOLEAN(LangOpts.Name, Description);
#define ENUM_LANGOPT(Name, Type, Bits, Default, Compatibility, Description)    \
    if constexpr (CK::Compatibility != CK::Benign)                             \
      Out.indent(4) << Description << ": "                                     \
                    << static_cast<unsigned>(LangOpts.get##Name()) << "\n";
#define VALUE_LANGOPT(Name, Bits, Default, Compatibility, Description)         \
    if constexpr (CK::Compatibility != CK::Benign)                             \
      Out.indent(4) << Description << ": " << LangOpts.Name << "\n";
#include "clang/Basic/LangOptions.def"

      if (!LangOpts.ModuleFeatures.empty()) {
        Out.indent(4) << "Module features:\n";
        for (StringRef Feature : LangOpts.ModuleFeatures)
          Out.indent(6) << Feature << "\n";
      }

      return false;
    }

    bool ReadTargetOptions(const TargetOptions &TargetOpts,
                           StringRef ModuleFilename, bool Complain,
                           bool AllowCompatibleDifferences) override {
      Out.indent(2) << "Target options:\n";
      Out.indent(4) << "  Triple: " << TargetOpts.Triple << "\n";
      Out.indent(4) << "  CPU: " << TargetOpts.CPU << "\n";
      Out.indent(4) << "  TuneCPU: " << TargetOpts.TuneCPU << "\n";
      Out.indent(4) << "  ABI: " << TargetOpts.ABI << "\n";

      if (!TargetOpts.FeaturesAsWritten.empty()) {
        Out.indent(4) << "Target features:\n";
        for (unsigned I = 0, N = TargetOpts.FeaturesAsWritten.size();
             I != N; ++I) {
          Out.indent(6) << TargetOpts.FeaturesAsWritten[I] << "\n";
        }
      }

      return false;
    }

    bool ReadDiagnosticOptions(DiagnosticOptions &DiagOpts,
                               StringRef ModuleFilename,
                               bool Complain) override {
      Out.indent(2) << "Diagnostic options:\n";
#define DIAGOPT(Name, Bits, Default) DUMP_BOOLEAN(DiagOpts.Name, #Name);
#define ENUM_DIAGOPT(Name, Type, Bits, Default)                              \
    Out.indent(4) << #Name << ": "                                             \
                  << static_cast<unsigned>(DiagOpts.get##Name()) << "\n";
#define VALUE_DIAGOPT(Name, Bits, Default)                                   \
    Out.indent(4) << #Name << ": " << DiagOpts.Name << "\n";
#include "clang/Basic/DiagnosticOptions.def"

      Out.indent(4) << "Diagnostic flags:\n";
      for (const std::string &Warning : DiagOpts.Warnings)
        Out.indent(6) << "-W" << Warning << "\n";
      for (const std::string &Remark : DiagOpts.Remarks)
        Out.indent(6) << "-R" << Remark << "\n";

      return false;
    }

    bool ReadHeaderSearchOptions(const HeaderSearchOptions &HSOpts,
                                 StringRef ModuleFilename,
                                 StringRef ContextHash,
                                 bool Complain) override {
      std::string SpecificModuleCachePath = createSpecificModuleCachePath(
          FileMgr, HSOpts.ModuleCachePath, HSOpts.DisableModuleHash,
          std::string(ContextHash));

      Out.indent(2) << "Header search options:\n";
      Out.indent(4) << "System root [-isysroot=]: '" << HSOpts.Sysroot << "'\n";
      Out.indent(4) << "Resource dir [ -resource-dir=]: '" << HSOpts.ResourceDir << "'\n";
      Out.indent(4) << "Module Cache: '" << SpecificModuleCachePath << "'\n";
      DUMP_BOOLEAN(HSOpts.UseBuiltinIncludes,
                   "Use builtin include directories [-nobuiltininc]");
      DUMP_BOOLEAN(HSOpts.UseStandardSystemIncludes,
                   "Use standard system include directories [-nostdinc]");
      DUMP_BOOLEAN(HSOpts.UseStandardCXXIncludes,
                   "Use standard C++ include directories [-nostdinc++]");
      DUMP_BOOLEAN(HSOpts.UseLibcxx,
                   "Use libc++ (rather than libstdc++) [-stdlib=]");
      return false;
    }

    bool ReadHeaderSearchPaths(const HeaderSearchOptions &HSOpts,
                               bool Complain) override {
      Out.indent(2) << "Header search paths:\n";
      Out.indent(4) << "User entries:\n";
      for (const auto &Entry : HSOpts.UserEntries)
        Out.indent(6) << Entry.Path << "\n";
      Out.indent(4) << "System header prefixes:\n";
      for (const auto &Prefix : HSOpts.SystemHeaderPrefixes)
        Out.indent(6) << Prefix.Prefix << "\n";
      Out.indent(4) << "VFS overlay files:\n";
      for (const auto &Overlay : HSOpts.VFSOverlayFiles)
        Out.indent(6) << Overlay << "\n";
      return false;
    }

    bool ReadPreprocessorOptions(const PreprocessorOptions &PPOpts,
                                 StringRef ModuleFilename, bool ReadMacros,
                                 bool Complain,
                                 std::string &SuggestedPredefines) override {
      Out.indent(2) << "Preprocessor options:\n";
      DUMP_BOOLEAN(PPOpts.UsePredefines,
                   "Uses compiler/target-specific predefines [-undef]");
      DUMP_BOOLEAN(PPOpts.DetailedRecord,
                   "Uses detailed preprocessing record (for indexing)");

      if (ReadMacros) {
        Out.indent(4) << "Predefined macros:\n";
      }

      for (std::vector<std::pair<std::string, bool/*isUndef*/> >::const_iterator
             I = PPOpts.Macros.begin(), IEnd = PPOpts.Macros.end();
           I != IEnd; ++I) {
        Out.indent(6);
        if (I->second)
          Out << "-U";
        else
          Out << "-D";
        Out << I->first << "\n";
      }
      return false;
    }

    /// Indicates that a particular module file extension has been read.
    void readModuleFileExtension(
           const ModuleFileExtensionMetadata &Metadata) override {
      Out.indent(2) << "Module file extension '"
                    << Metadata.BlockName << "' " << Metadata.MajorVersion
                    << "." << Metadata.MinorVersion;
      if (!Metadata.UserInfo.empty()) {
        Out << ": ";
        Out.write_escaped(Metadata.UserInfo);
      }

      Out << "\n";
    }

    /// Tells the \c ASTReaderListener that we want to receive the
    /// input files of the AST file via \c visitInputFile.
    bool needsInputFileVisitation() override { return true; }

    /// Tells the \c ASTReaderListener that we want to receive the
    /// input files of the AST file via \c visitInputFile.
    bool needsSystemInputFileVisitation() override { return true; }

    /// Indicates that the AST file contains particular input file.
    ///
    /// \returns true to continue receiving the next input file, false to stop.
    bool visitInputFileAsRequested(StringRef FilenameAsRequested,
                                   StringRef Filename, bool isSystem,
                                   bool isOverridden, time_t StoredTime,
                                   bool isExplicitModule) override {

      Out.indent(2) << "Input file: " << FilenameAsRequested;

      if (isSystem || isOverridden || isExplicitModule) {
        Out << " [";
        if (isSystem) {
          Out << "System";
          if (isOverridden || isExplicitModule)
            Out << ", ";
        }
        if (isOverridden) {
          Out << "Overridden";
          if (isExplicitModule)
            Out << ", ";
        }
        if (isExplicitModule)
          Out << "ExplicitModule";

        Out << "]";
      }

      Out << "\n";

      if (StoredTime > 0)
        Out.indent(4) << "MTime: " << llvm::itostr(StoredTime) << "\n";

      return true;
    }

    /// Returns true if this \c ASTReaderListener wants to receive the
    /// imports of the AST file via \c visitImport, false otherwise.
    bool needsImportVisitation() const override { return true; }

    /// If needsImportVisitation returns \c true, this is called for each
    /// AST file imported by this AST file.
    void visitImport(StringRef ModuleName, StringRef Filename) override {
      Out.indent(2) << "Imports module '" << ModuleName
                    << "': " << Filename.str() << "\n";
    }
#undef DUMP_BOOLEAN
  };
}

bool DumpModuleInfoAction::BeginInvocation(CompilerInstance &CI) {
  // The Object file reader also supports raw ast files and there is no point in
  // being strict about the module file format in -module-file-info mode.
  CI.getHeaderSearchOpts().ModuleFormat = "obj";
  return true;
}

static StringRef ModuleKindName(Module::ModuleKind MK) {
  switch (MK) {
  case Module::ModuleMapModule:
    return "Module Map Module";
  case Module::ModuleInterfaceUnit:
    return "Interface Unit";
  case Module::ModuleImplementationUnit:
    return "Implementation Unit";
  case Module::ModulePartitionInterface:
    return "Partition Interface";
  case Module::ModulePartitionImplementation:
    return "Partition Implementation";
  case Module::ModuleHeaderUnit:
    return "Header Unit";
  case Module::ExplicitGlobalModuleFragment:
    return "Global Module Fragment";
  case Module::ImplicitGlobalModuleFragment:
    return "Implicit Module Fragment";
  case Module::PrivateModuleFragment:
    return "Private Module Fragment";
  }
  llvm_unreachable("unknown module kind!");
}

void DumpModuleInfoAction::ExecuteAction() {
  CompilerInstance &CI = getCompilerInstance();

  // Don't process files of type other than module to avoid crash
  if (!isCurrentFileAST()) {
    CI.getDiagnostics().Report(diag::err_file_is_not_module)
        << getCurrentFile();
    return;
  }

  // Set up the output file.
  StringRef OutputFileName = CI.getFrontendOpts().OutputFile;
  if (!OutputFileName.empty() && OutputFileName != "-") {
    std::error_code EC;
    OutputStream.reset(new llvm::raw_fd_ostream(
        OutputFileName.str(), EC, llvm::sys::fs::OF_TextWithCRLF));
  }
  llvm::raw_ostream &Out = OutputStream ? *OutputStream : llvm::outs();

  Out << "Information for module file '" << getCurrentFile() << "':\n";
  auto &FileMgr = CI.getFileManager();
  auto Buffer = FileMgr.getBufferForFile(getCurrentFile());
  StringRef Magic = (*Buffer)->getMemBufferRef().getBuffer();
  bool IsRaw = Magic.starts_with("CPCH");
  Out << "  Module format: " << (IsRaw ? "raw" : "obj") << "\n";

  Preprocessor &PP = CI.getPreprocessor();
  DumpModuleInfoListener Listener(Out, CI.getFileManager());
  const HeaderSearchOptions &HSOpts =
      PP.getHeaderSearchInfo().getHeaderSearchOpts();

  // The FrontendAction::BeginSourceFile () method loads the AST so that much
  // of the information is already available and modules should have been
  // loaded.

  const LangOptions &LO = getCurrentASTUnit().getLangOpts();
  if (LO.CPlusPlusModules && !LO.CurrentModule.empty()) {
    ASTReader *R = getCurrentASTUnit().getASTReader().get();
    unsigned SubModuleCount = R->getTotalNumSubmodules();
    serialization::ModuleFile &MF = R->getModuleManager().getPrimaryModule();
    Out << "  ====== C++20 Module structure ======\n";

    if (MF.ModuleName != LO.CurrentModule)
      Out << "  Mismatched module names : " << MF.ModuleName << " and "
          << LO.CurrentModule << "\n";

    struct SubModInfo {
      unsigned Idx;
      Module *Mod;
      Module::ModuleKind Kind;
      std::string &Name;
      bool Seen;
    };
    std::map<std::string, SubModInfo> SubModMap;
    auto PrintSubMapEntry = [&](std::string Name, Module::ModuleKind Kind) {
      Out << "    " << ModuleKindName(Kind) << " '" << Name << "'";
      auto I = SubModMap.find(Name);
      if (I == SubModMap.end())
        Out << " was not found in the sub modules!\n";
      else {
        I->second.Seen = true;
        Out << " is at index #" << I->second.Idx << "\n";
      }
    };
    Module *Primary = nullptr;
    for (unsigned Idx = 0; Idx <= SubModuleCount; ++Idx) {
      Module *M = R->getModule(Idx);
      if (!M)
        continue;
      if (M->Name == LO.CurrentModule) {
        Primary = M;
        Out << "  " << ModuleKindName(M->Kind) << " '" << LO.CurrentModule
            << "' is the Primary Module at index #" << Idx << "\n";
        SubModMap.insert({M->Name, {Idx, M, M->Kind, M->Name, true}});
      } else
        SubModMap.insert({M->Name, {Idx, M, M->Kind, M->Name, false}});
    }
    if (Primary) {
      if (!Primary->submodules().empty())
        Out << "   Sub Modules:\n";
      for (Module *MI : Primary->submodules()) {
        PrintSubMapEntry(MI->Name, MI->Kind);
      }
      if (!Primary->Imports.empty())
        Out << "   Imports:\n";
      for (Module *IMP : Primary->Imports) {
        PrintSubMapEntry(IMP->Name, IMP->Kind);
      }
      if (!Primary->Exports.empty())
        Out << "   Exports:\n";
      for (unsigned MN = 0, N = Primary->Exports.size(); MN != N; ++MN) {
        if (Module *M = Primary->Exports[MN].first) {
          PrintSubMapEntry(M->Name, M->Kind);
        }
      }
    }

    // Emit the macro definitions in the module file so that we can know how
    // much definitions in the module file quickly.
    // TODO: Emit the macro definition bodies completely.
    {
      std::vector<StringRef> MacroNames;
      for (const auto &M : R->getPreprocessor().macros()) {
        if (M.first->isFromAST())
          MacroNames.push_back(M.first->getName());
      }
      llvm::sort(MacroNames);
      if (!MacroNames.empty())
        Out << "   Macro Definitions:\n";
      for (StringRef Name : MacroNames)
        Out << "     " << Name << "\n";
    }

    // Now let's print out any modules we did not see as part of the Primary.
    for (const auto &SM : SubModMap) {
      if (!SM.second.Seen && SM.second.Mod) {
        Out << "  " << ModuleKindName(SM.second.Kind) << " '" << SM.first
            << "' at index #" << SM.second.Idx
            << " has no direct reference in the Primary\n";
      }
    }
    Out << "  ====== ======\n";
  }

  // The reminder of the output is produced from the listener as the AST
  // FileCcontrolBlock is (re-)parsed.
  ASTReader::readASTFileControlBlock(
      getCurrentFile(), FileMgr, CI.getModuleCache(),
      CI.getPCHContainerReader(),
      /*FindModuleFileExtensions=*/true, Listener,
      HSOpts.ModulesValidateDiagnosticOptions);
}

//===----------------------------------------------------------------------===//
// Preprocessor Actions
//===----------------------------------------------------------------------===//

void DumpRawTokensAction::ExecuteAction() {
  Preprocessor &PP = getCompilerInstance().getPreprocessor();
  SourceManager &SM = PP.getSourceManager();

  // Start lexing the specified input file.
  llvm::MemoryBufferRef FromFile = SM.getBufferOrFake(SM.getMainFileID());
  Lexer RawLex(SM.getMainFileID(), FromFile, SM, PP.getLangOpts());
  RawLex.SetKeepWhitespaceMode(true);

  Token RawTok;
  RawLex.LexFromRawLexer(RawTok);
  while (RawTok.isNot(tok::eof)) {
    PP.DumpToken(RawTok, true);
    llvm::errs() << "\n";
    RawLex.LexFromRawLexer(RawTok);
  }
}

void DumpTokensAction::ExecuteAction() {
  Preprocessor &PP = getCompilerInstance().getPreprocessor();
  // Start preprocessing the specified input file.
  Token Tok;
  PP.EnterMainSourceFile();
  do {
    PP.Lex(Tok);
    PP.DumpToken(Tok, true);
    llvm::errs() << "\n";
  } while (Tok.isNot(tok::eof));
}

void PreprocessOnlyAction::ExecuteAction() {
  Preprocessor &PP = getCompilerInstance().getPreprocessor();

  // Ignore unknown pragmas.
  PP.IgnorePragmas();

  Token Tok;
  // Start parsing the specified input file.
  PP.EnterMainSourceFile();
  do {
    PP.Lex(Tok);
  } while (Tok.isNot(tok::eof));
}

void PrintPreprocessedAction::ExecuteAction() {
  CompilerInstance &CI = getCompilerInstance();
  // Output file may need to be set to 'Binary', to avoid converting Unix style
  // line feeds (<LF>) to Microsoft style line feeds (<CR><LF>) on Windows.
  //
  // Look to see what type of line endings the file uses. If there's a
  // CRLF, then we won't open the file up in binary mode. If there is
  // just an LF or CR, then we will open the file up in binary mode.
  // In this fashion, the output format should match the input format, unless
  // the input format has inconsistent line endings.
  //
  // This should be a relatively fast operation since most files won't have
  // all of their source code on a single line. However, that is still a
  // concern, so if we scan for too long, we'll just assume the file should
  // be opened in binary mode.

  bool BinaryMode = false;
  if (llvm::Triple(LLVM_HOST_TRIPLE).isOSWindows()) {
    BinaryMode = true;
    const SourceManager &SM = CI.getSourceManager();
    if (std::optional<llvm::MemoryBufferRef> Buffer =
            SM.getBufferOrNone(SM.getMainFileID())) {
      const char *cur = Buffer->getBufferStart();
      const char *end = Buffer->getBufferEnd();
      const char *next = (cur != end) ? cur + 1 : end;

      // Limit ourselves to only scanning 256 characters into the source
      // file.  This is mostly a check in case the file has no
      // newlines whatsoever.
      if (end - cur > 256)
        end = cur + 256;

      while (next < end) {
        if (*cur == 0x0D) {  // CR
          if (*next == 0x0A) // CRLF
            BinaryMode = false;

          break;
        } else if (*cur == 0x0A) // LF
          break;

        ++cur;
        ++next;
      }
    }
  }

  std::unique_ptr<raw_ostream> OS =
      CI.createDefaultOutputFile(BinaryMode, getCurrentFileOrBufferName());
  if (!OS) return;

  // If we're preprocessing a module map, start by dumping the contents of the
  // module itself before switching to the input buffer.
  auto &Input = getCurrentInput();
  if (Input.getKind().getFormat() == InputKind::ModuleMap) {
    if (Input.isFile()) {
      (*OS) << "# 1 \"";
      OS->write_escaped(Input.getFile());
      (*OS) << "\"\n";
    }
    getCurrentModule()->print(*OS);
    (*OS) << "#pragma clang module contents\n";
  }

  DoPrintPreprocessedInput(CI.getPreprocessor(), OS.get(),
                           CI.getPreprocessorOutputOpts());
}

void PrintPreambleAction::ExecuteAction() {
  switch (getCurrentFileKind().getLanguage()) {
  case Language::C:
  case Language::CXX:
  case Language::ObjC:
  case Language::ObjCXX:
  case Language::OpenCL:
  case Language::OpenCLCXX:
  case Language::CUDA:
  case Language::HIP:
  case Language::HLSL:
    break;

  case Language::Unknown:
  case Language::Asm:
  case Language::LLVM_IR:
  case Language::CIR:
    // We can't do anything with these.
    return;
  }

  // We don't expect to find any #include directives in a preprocessed input.
  if (getCurrentFileKind().isPreprocessed())
    return;

  CompilerInstance &CI = getCompilerInstance();
  auto Buffer = CI.getFileManager().getBufferForFile(getCurrentFile());
  if (Buffer) {
    unsigned Preamble =
        Lexer::ComputePreamble((*Buffer)->getBuffer(), CI.getLangOpts()).Size;
    llvm::outs().write((*Buffer)->getBufferStart(), Preamble);
  }
}

static void writeCompilerOptionValues(raw_ostream &OS,
                                      StringRef CompilerOptionNames,
                                      ArrayRef<bool> CompilerOptionValues) {
  bool FirstValue = true;
  for (bool CompilerOptionValue : CompilerOptionValues) {
    auto [CompilerOptionName, RemainingCompilerOptionNames] =
        CompilerOptionNames.split('\0');
    CompilerOptionNames = RemainingCompilerOptionNames;
    if (!FirstValue)
      OS << ",\n";
    FirstValue = false;
    OS << "\t{\"" << CompilerOptionName
       << "\" : " << (CompilerOptionValue ? "true" : "false") << "}";
  }
  assert(CompilerOptionNames.empty() && "compiler option name count mismatch");
}

void DumpCompilerOptionsAction::ExecuteAction() {
  CompilerInstance &CI = getCompilerInstance();
  std::unique_ptr<raw_ostream> OSP =
      CI.createDefaultOutputFile(false, getCurrentFile());
  if (!OSP)
    return;

  raw_ostream &OS = *OSP;
  const Preprocessor &PP = CI.getPreprocessor();
  const LangOptions &LangOpts = PP.getLangOpts();

  // FIXME: Rather than manually format the JSON (which is awkward due to
  // needing to remove trailing commas), this should make use of a JSON library.
  // FIXME: Instead of printing enums as an integral value and specifying the
  // type as a separate field, use introspection to print the enumerator.

  OS << "{\n";
  OS << "\n\"features\" : [\n";
  {
    static constexpr char FeatureNames[] = {
#define FEATURE(Name, Predicate) #Name "\0"
#include "clang/Basic/Features.def"
    };
    const bool FeatureValues[] = {
#define FEATURE(Name, Predicate) static_cast<bool>(Predicate),
#include "clang/Basic/Features.def"
    };
    writeCompilerOptionValues(
        OS, StringRef(FeatureNames, sizeof(FeatureNames) - 1), FeatureValues);
  }
  OS << "\n],\n";

  OS << "\n\"extensions\" : [\n";
  {
    static constexpr char ExtensionNames[] = {
#define EXTENSION(Name, Predicate) #Name "\0"
#include "clang/Basic/Features.def"
    };
    const bool ExtensionValues[] = {
#define EXTENSION(Name, Predicate) static_cast<bool>(Predicate),
#include "clang/Basic/Features.def"
    };
    writeCompilerOptionValues(
        OS, StringRef(ExtensionNames, sizeof(ExtensionNames) - 1),
        ExtensionValues);
  }
  OS << "\n]\n";

  OS << "}";
}

void PrintDependencyDirectivesSourceMinimizerAction::ExecuteAction() {
  CompilerInstance &CI = getCompilerInstance();
  SourceManager &SM = CI.getPreprocessor().getSourceManager();
  llvm::MemoryBufferRef FromFile = SM.getBufferOrFake(SM.getMainFileID());

  llvm::SmallVector<dependency_directives_scan::Token, 16> Tokens;
  llvm::SmallVector<dependency_directives_scan::Directive, 32> Directives;
  if (scanSourceForDependencyDirectives(
          FromFile.getBuffer(), Tokens, Directives, &CI.getDiagnostics(),
          SM.getLocForStartOfFile(SM.getMainFileID()))) {
    assert(CI.getDiagnostics().hasErrorOccurred() &&
           "no errors reported for failure");

    // Preprocess the source when verifying the diagnostics to capture the
    // 'expected' comments.
    if (CI.getDiagnosticOpts().VerifyDiagnostics) {
      // Make sure we don't emit new diagnostics!
      CI.getDiagnostics().setSuppressAllDiagnostics(true);
      Preprocessor &PP = getCompilerInstance().getPreprocessor();
      PP.EnterMainSourceFile();
      Token Tok;
      do {
        PP.Lex(Tok);
      } while (Tok.isNot(tok::eof));
    }
    return;
  }
  printDependencyDirectivesAsSource(FromFile.getBuffer(), Directives,
                                    llvm::outs());
}

//===----------------------------------------------------------------------===//
// HLSL Specific Actions
//===----------------------------------------------------------------------===//

class InjectRootSignatureCallback : public PPCallbacks {
private:
  Sema &Actions;
  StringRef RootSigName;
  llvm::dxbc::RootSignatureVersion Version;

  std::optional<StringLiteral *> processStringLiteral(ArrayRef<Token> Tokens) {
    for (Token Tok : Tokens)
      if (!tok::isStringLiteral(Tok.getKind()))
        return std::nullopt;

    ExprResult StringResult = Actions.ActOnUnevaluatedStringLiteral(Tokens);
    if (StringResult.isInvalid())
      return std::nullopt;

    if (auto Signature = dyn_cast<StringLiteral>(StringResult.get()))
      return Signature;

    return std::nullopt;
  }

public:
  void MacroDefined(const Token &MacroNameTok,
                    const MacroDirective *MD) override {
    if (RootSigName != MacroNameTok.getIdentifierInfo()->getName())
      return;

    const MacroInfo *MI = MD->getMacroInfo();
    auto Signature = processStringLiteral(MI->tokens());
    if (!Signature.has_value()) {
      Actions.getDiagnostics().Report(MI->getDefinitionLoc(),
                                      diag::err_expected_string_literal)
          << /*in attributes...*/ 4 << "RootSignature";
      return;
    }

    IdentifierInfo *DeclIdent =
        hlsl::ParseHLSLRootSignature(Actions, Version, *Signature);
    Actions.HLSL().SetRootSignatureOverride(DeclIdent);
  }

  InjectRootSignatureCallback(Sema &Actions, StringRef RootSigName,
                              llvm::dxbc::RootSignatureVersion Version)
      : PPCallbacks(), Actions(Actions), RootSigName(RootSigName),
        Version(Version) {}
};

void HLSLFrontendAction::ExecuteAction() {
  // Pre-requisites to invoke
  CompilerInstance &CI = getCompilerInstance();
  if (!CI.hasASTContext() || !CI.hasPreprocessor())
    return WrapperFrontendAction::ExecuteAction();

  // InjectRootSignatureCallback requires access to invoke Sema to lookup/
  // register a root signature declaration. The wrapped action is required to
  // account for this by only creating a Sema if one doesn't already exist
  // (like we have done, and, ASTFrontendAction::ExecuteAction)
  if (!CI.hasSema())
    CI.createSema(getTranslationUnitKind(),
                  /*CodeCompleteConsumer=*/nullptr);
  Sema &S = CI.getSema();

  auto &TargetInfo = CI.getASTContext().getTargetInfo();
  bool IsRootSignatureTarget =
      TargetInfo.getTriple().getEnvironment() == llvm::Triple::RootSignature;
  StringRef HLSLEntry = TargetInfo.getTargetOpts().HLSLEntry;

  // Register HLSL specific callbacks
  auto LangOpts = CI.getLangOpts();
  StringRef RootSigName =
      IsRootSignatureTarget ? HLSLEntry : LangOpts.HLSLRootSigOverride;

  auto MacroCallback = std::make_unique<InjectRootSignatureCallback>(
      S, RootSigName, LangOpts.HLSLRootSigVer);

  Preprocessor &PP = CI.getPreprocessor();
  PP.addPPCallbacks(std::move(MacroCallback));

  // If we are targeting a root signature, invoke custom handling
  if (IsRootSignatureTarget)
    return hlsl::HandleRootSignatureTarget(S, HLSLEntry);
  else // otherwise, invoke as normal
    return WrapperFrontendAction::ExecuteAction();
}

HLSLFrontendAction::HLSLFrontendAction(
    std::unique_ptr<FrontendAction> WrappedAction)
    : WrapperFrontendAction(std::move(WrappedAction)) {}
