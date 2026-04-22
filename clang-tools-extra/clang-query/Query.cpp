//===---- Query.cpp - clang-query query -----------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "Query.h"
#include "QueryParser.h"
#include "QuerySession.h"
#include "clang/AST/ASTDumper.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/Frontend/ASTUnit.h"
#include "clang/Frontend/TextDiagnostic.h"
#include "llvm/Support/raw_ostream.h"
#include <optional>
#include <cstdlib>
#include <iostream>
#include <fstream>

using namespace clang::ast_matchers;
using namespace clang::ast_matchers::dynamic;

namespace clang {
namespace query {

Query::~Query() {}

bool InvalidQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  OS << ErrStr << "\n";
  return false;
}

bool NoOpQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  return true;
}

bool HelpQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  OS << "Available commands:\n\n"
        "  match MATCHER, m MATCHER          "
        "Match the loaded ASTs against the given matcher.\n"
        "  let NAME MATCHER, l NAME MATCHER  "
        "Give a matcher expression a name, to be used later\n"
        "                                    "
        "as part of other expressions.\n"
        "  set bind-root (true|false)        "
        "Set whether to bind the root matcher to \"root\".\n"
        "  set print-matcher (true|false)    "
        "Set whether to print the current matcher.\n"
        "  set enable-profile (true|false)   "
        "Set whether to enable matcher profiling.\n"
        "  set traversal <kind>              "
        "Set traversal kind of clang-query session. Available kinds are:\n"
        "    AsIs                            "
        "Print and match the AST as clang sees it.  This mode is the "
        "default.\n"
        "    IgnoreUnlessSpelledInSource     "
        "Omit AST nodes unless spelled in the source.\n"
        "  set output <feature>              "
        "Set whether to output only <feature> content.\n"
        "  enable output <feature>           "
        "Enable <feature> content non-exclusively.\n"
        "  disable output <feature>          "
        "Disable <feature> content non-exclusively.\n"
        "  quit, q                           "
        "Terminates the query session.\n\n"
        "Several commands accept a <feature> parameter. The available features "
        "are:\n\n"
        "  print                             "
        "Pretty-print bound nodes.\n"
        "  diag                              "
        "Diagnostic location for bound nodes.\n"
        "  detailed-ast                      "
        "Detailed AST output for bound nodes.\n"
        "  dump                              "
        "Detailed AST output for bound nodes (alias of detailed-ast).\n\n";
  return true;
}

bool QuitQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  QS.Terminate = true;
  return true;
}

namespace {

struct CollectBoundNodes : MatchFinder::MatchCallback {
  std::vector<BoundNodes> &Bindings;
  StringRef Unit;
  CollectBoundNodes(std::vector<BoundNodes> &Bindings, StringRef Unit)
      : Bindings(Bindings), Unit(Unit) {}
  void run(const MatchFinder::MatchResult &Result) override {
    Bindings.push_back(Result.Nodes);
  }
  StringRef getID() const override { return Unit; }
};

struct QueryProfiler {
  llvm::StringMap<llvm::TimeRecord> Records;

  ~QueryProfiler() {
    llvm::TimerGroup TG("clang-query", "clang-query matcher profiling",
                        Records);
    TG.print(llvm::errs());
    llvm::errs().flush();
  }
};

} // namespace

bool MatchQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  unsigned MatchCount = 0;

  std::optional<QueryProfiler> Profiler;
  if (QS.EnableProfile)
    Profiler.emplace();

  for (auto &AST : QS.ASTs) {
    ast_matchers::MatchFinder::MatchFinderOptions FinderOptions;
    std::optional<llvm::StringMap<llvm::TimeRecord>> Records;
    if (QS.EnableProfile) {
      Records.emplace();
      FinderOptions.CheckProfiling.emplace(*Records);
    }

    MatchFinder Finder(FinderOptions);
    std::vector<BoundNodes> Matches;
    DynTypedMatcher MaybeBoundMatcher = Matcher;
    if (QS.BindRoot) {
      std::optional<DynTypedMatcher> M = Matcher.tryBind("root");
      if (M)
        MaybeBoundMatcher = *M;
    }
    StringRef OrigSrcName = AST->getOriginalSourceFileName();
    CollectBoundNodes Collect(Matches, OrigSrcName);
    if (!Finder.addDynamicMatcher(MaybeBoundMatcher, &Collect)) {
      OS << "Not a valid top-level matcher.\n";
      return false;
    }

    ASTContext &Ctx = AST->getASTContext();
    Ctx.getParentMapContext().setTraversalKind(QS.TK);
    Finder.matchAST(Ctx);
    if (QS.EnableProfile)
      Profiler->Records[OrigSrcName] += (*Records)[OrigSrcName];

    if (QS.PrintMatcher) {
      SmallVector<StringRef, 4> Lines;
      Source.split(Lines, "\n");
      auto FirstLine = Lines[0];
      Lines.erase(Lines.begin(), Lines.begin() + 1);
      while (!Lines.empty() && Lines.back().empty()) {
        Lines.resize(Lines.size() - 1);
      }
      unsigned MaxLength = FirstLine.size();
      std::string PrefixText = "Matcher: ";
      OS << "\n  " << PrefixText << FirstLine;

      for (auto Line : Lines) {
        OS << "\n" << std::string(PrefixText.size() + 2, ' ') << Line;
        MaxLength = std::max<int>(MaxLength, Line.rtrim().size());
      }

      OS << "\n"
         << "  " << std::string(PrefixText.size() + MaxLength, '=') << "\n\n";
    }

    for (auto MI = Matches.begin(), ME = Matches.end(); MI != ME; ++MI) {
      OS << "\nMatch #" << ++MatchCount << ":\n\n";

      for (auto BI = MI->getMap().begin(), BE = MI->getMap().end(); BI != BE;
           ++BI) {
        if (QS.DiagOutput) {
          clang::SourceRange R = BI->second.getSourceRange();
          if (R.isValid()) {
            TextDiagnostic TD(OS, AST->getASTContext().getLangOpts(),
                              AST->getDiagnostics().getDiagnosticOptions());
            TD.emitDiagnostic(
                FullSourceLoc(R.getBegin(), AST->getSourceManager()),
                DiagnosticsEngine::Note, "\"" + BI->first + "\" binds here",
                CharSourceRange::getTokenRange(R), {});
          }
        }
        if (QS.PrintOutput) {
          OS << "Binding for \"" << BI->first << "\":\n";
          BI->second.print(OS, AST->getASTContext().getPrintingPolicy());
          OS << "\n";
        }
        if (QS.DetailedASTOutput) {
          OS << "Binding for \"" << BI->first << "\":\n";
          ASTDumper Dumper(OS, Ctx, AST->getDiagnostics().getShowColors());
          Dumper.SetTraversalKind(QS.TK);
          Dumper.Visit(BI->second);
          OS << "\n";
        }
      }

      if (MI->getMap().empty())
        OS << "No bindings.\n";
    }
  }

  OS << MatchCount << (MatchCount == 1 ? " match.\n" : " matches.\n");
  return true;
}

bool LetQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  if (Value) {
    QS.NamedValues[Name] = Value;
    QS.NamedStrValues[Name] = Source;
  } else {
    QS.NamedValues.erase(Name);
    QS.NamedStrValues.erase(Name);
  }
  return true;
}

#ifndef _MSC_VER
const QueryKind SetQueryKind<bool>::value;
const QueryKind SetQueryKind<OutputKind>::value;
#endif

bool FileQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  auto Buffer = llvm::MemoryBuffer::getFile(StringRef{File}.trim());
  if (!Buffer) {
    if (Prefix.has_value())
      llvm::errs() << *Prefix << ": ";
    llvm::errs() << "cannot open " << File << ": "
                 << Buffer.getError().message() << "\n";
    return false;
  }

  StringRef FileContentRef(Buffer.get()->getBuffer());

  while (!FileContentRef.empty()) {
    QueryRef Q = QueryParser::parse(FileContentRef, QS);
    if (!Q->run(llvm::outs(), QS))
      return false;
    FileContentRef = Q->RemainingContent;
  }
  return true;
}

namespace {
std::string getMatcherType(const std::string& Matcher, std::string& Error) {
  using CQ = CheckerQuery;

  std::string MatcherRoot = Matcher.substr(0, Matcher.find("("));
  auto Iter = CQ::MatcherType.find(MatcherRoot);
  if (Iter == CQ::MatcherType.end()) {
    Error = MatcherRoot;
    return "";
  }
  return Iter->second;
}

std::string getMatcherTypeFromFile(const std::string& ExtraToolsPath, const std::string& Module,
    const std::string& FullFileName, std::string& Error) {
  std::string FullPath = ExtraToolsPath + "clang-tidy/" + Module + "/" + FullFileName;

  std::string Line;
  std::regex MatcherRegex(R"(\s*Finder->addMatcher\((.*)\.bind\(\"[a-zA-Z0-9_]*\"\), this\);\s*)");
  std::smatch Match;

  std::ifstream In(FullPath);    
  while (std::getline(In, Line)) {
    if (std::regex_match(Line, Match, MatcherRegex)) {
      return getMatcherType(Match[1], Error);
    }
  }
  Error = "no matcher type in checker file found";
  return "";
}

std::string execNextMethod(std::string& Line) {
  if (Line.empty()) {
    return "";
  }

  size_t Sep = Line.find("->");
  if (Sep == std::string::npos) {
    std::string Res = Line.substr(0, Line.find_last_of("("));
    Line = "";
    return Res;
  }
  std::string Res = Line.substr(0, Sep);
  Res = Res.substr(0, Res.find_last_of("("));
  Line = Line.substr(Sep + 2);
  return Res;
}

std::string getLastMethod(const std::string& Line) {
  if (Line.empty()) {
    return "";
  }

  size_t Sep = Line.find_last_of("->");
  if (Sep == std::string::npos) {
    return Line.substr(0, Line.find_last_of("("));
  }
  std::string Res = Line.substr(0, Sep);
  Res = Res.substr(0, Res.find_last_of("("));
  return Res;
}

std::string checkBind(const std::string& MatcherReal) {
  std::regex BindRegex(R"(.*\.bind\s*\(\s*\"([a-zA-Z_][a-zA-Z0-9_]*)\"\s*\)$)");
  std::smatch Match;
  if (std::regex_match(MatcherReal, Match, BindRegex)) {
    return Match[1];
  }
  return "";
}

std::string getFullName(const std::string& Name) {
  std::string FullName = Name;
  size_t Ind = FullName.find("-");
  while (Ind != std::string::npos) {
    FullName[Ind + 1] = static_cast< char >(std::toupper(FullName[Ind + 1]));
    FullName.erase(FullName.begin() + Ind);
    Ind = FullName.find("-");
  }
  *FullName.begin() = static_cast< char >(std::toupper(*FullName.begin()));
  return FullName + "Check.cpp";
}

bool isCallbackCorrect(std::string RootType, std::string Callback, std::string& Error) {
  using CQ = CheckerQuery;

  if (Callback.empty()) {
    Error = "";
    return false;
  }
  
  std::string Method = execNextMethod(Callback);
  while (!Method.empty()) {
    if (RootType.front() == '*') {
      RootType = RootType.substr(1);
      bool flag = false;
      for (auto iter = CQ::MatcherMethod.begin(); iter != CQ::MatcherMethod.end(); ++iter) {
        if (iter->first().find(RootType) != StringRef::npos) {
          if (std::find(iter->second.begin(), iter->second.end(), Method) != iter->second.end()) {
            flag = true;
            break;
          }
        }
      }
      if (!flag) {
        Error = Method;
        return false;
      }
    } else {
      auto vec = CQ::MatcherMethod.find(RootType)->second;
      if (std::find(vec.begin(), vec.end(), Method) == vec.end()) {
        Error = Method;
        return false;
      }
    }
    if (!CQ::MethodChainReturnType.contains(Method)) {
      return true;
    }
    RootType = CQ::MethodChainReturnType.find(Method)->second;
    Method = execNextMethod(Callback);
  }
  return true;
}

bool isFileExist(const std::string& ExtraToolsPath, const std::string& Module,
    const std::string& FullFileName) {
  std::string FullPath = ExtraToolsPath + "clang-tidy/" + Module + "/" + FullFileName;
  
  std::ifstream In(FullPath);
  if (!In.is_open()) {
    return false;
  }
  return true;
}

bool isChainLoc(const std::string& Line, std::string& Error) {
  std::string Method = getLastMethod(Line);
  if (Method == "getSourceRange") {
    return true;
  }
  if (Method.find("loc") != std::string::npos) {
    return true;
  }
  if (Method.find("Loc") != std::string::npos) {
    return true;
  }
  std::regex LocRegex(R"(^SourceRange\(.*\))");
  if (std::regex_match(Line, LocRegex)) {
    return true;
  }
  Error = Method;
  return false;
}

bool confirmForceChoice(llvm::raw_ostream &OS) {
  OS << "Continue? (y/n): ";
  std::string answer;
  std::cin >> answer;
  if (!(answer == "y" || answer == "Y" || answer == "yes" || answer == "Yes")) {
    llvm::errs() << "Generation cancelled\n\n";
    llvm::errs().flush();
    return false;
  }
  OS << "Generate continue...\n\n";
  return true;
}

} // namespace

bool CheckerQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  std::regex NameRegex(R"([a-zA-Z\-]+)");
  if (!std::regex_match(Name, NameRegex)) {
    llvm::errs() << "Error: incorrect checker name\n\n";
    llvm::errs().flush();
    return false;
  }

  std::string MatcherReal = Matcher;
  if (QS.NamedStrValues.contains(Matcher)) {
    MatcherReal = QS.NamedStrValues[Matcher];
  }

  std::string Error;
  std::string MatcherType = getMatcherType(Matcher, Error);
  if (MatcherType.empty()) {
    OS << "Warning: matcher type \"" << (Error.empty() ? "<empty>" : Error) << "\" may be incorrect\n";
    if (!confirmForceChoice(OS)) {
      return false;
    }
  }

  if (Callback != "null" && !isCallbackCorrect(MatcherType, Callback, Error)) {
    OS << "Warning: callback function \"" << (Error.empty() ? "<empty>" : Error) << "\" may be incorrect\n";
    if (!confirmForceChoice(OS)) {
      return false;
    }
  }

  std::string CallbackReal;
  if (Callback == "null") {
    CallbackReal = "false";
  }

  std::string Bind = checkBind(MatcherReal);
  if (Bind.empty()) {
    MatcherReal += ".bind(\"dummy\")";
    Bind = "dummy";
  }

  OS << "Generating checker with parameters:\n" << 
    "Module:        " << Module << '\n' <<
    "Name:          " << Name << '\n' <<
    "FullName:      " << getFullName(Name) << '\n' <<
    "Matcher:       " << Matcher << '\n' <<
    "Matcher Real:  " << MatcherReal << '\n' <<
    "Matcher Type:  " << MatcherType << '\n' <<
    "Callback:     '" << CallbackReal << "'\n" <<
    "Bind:          " << Bind << '\n' <<
    "Message:      '" << Message << "'\n";
  if (!confirmForceChoice(OS)) {
    return false;
  }

  std::string Command = "python " + ExtraToolsPath + "clang-query/add_new_query_based_check.py " +
    Module +
    " " + Name + " " +
    "'" + MatcherReal + "'" +
    " " + MatcherType + " " +
    "'" + CallbackReal + "'"
    " '" + Bind + "'" +
    " '" + Message + "'";
  std::system(Command.c_str());
  return true;
}

bool FixitQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  std::string SolveMethod;
  if (Solve == "insert") {
    SolveMethod = "CreateInsertion"; 
  } else if (Solve == "remove") {
    SolveMethod = "CreateRemoval";
  } else if (Solve == "replace") {
    SolveMethod = "CreateReplacement";
  } else {
    llvm::errs() << "Error: incorrect solve value, allowable values: insert, remove, replace\n\n";
    llvm::errs().flush();
    return false;
  }
  if (Code == "null" && (Solve == "insert" || Solve == "replace")) {
    llvm::errs() << "Error: expected fixit code for that solve\n\n";
    llvm::errs().flush();
    return false;
  }

  std::string FullName = getFullName(Name);
  if (!isFileExist(CheckerQuery::ExtraToolsPath, Module, FullName)) {
    llvm::errs() << "Error: no file '" << FullName << "' in module '" << Module << "'\n\n";
    llvm::errs().flush();
    return false;
  }

  std::string Error;
  std::string MatcherTypeFile = getMatcherTypeFromFile(CheckerQuery::ExtraToolsPath, Module, FullName, Error);
  if (MatcherTypeFile.empty()) {
    OS << "Warning: matcher expression can not be found in file\n";
    if (!confirmForceChoice(OS)) {
      return false;
    }
  }

  std::string LocationReal = Location;
  std::smatch Match;
  std::regex MatcherRegex(R"(^MatchedDecl->(.+))");
  if (std::regex_match(LocationReal, Match, MatcherRegex)) {
    LocationReal = Match[1];
  }

  if (!isCallbackCorrect(MatcherTypeFile, LocationReal, Error)) {
    OS << "Warning: location expression '" << (Error.empty() ? "<empty>" : Error) << "' may be incorrect\n";
    if (!confirmForceChoice(OS)) {
      return false;
    }
  }
  if (!isChainLoc(LocationReal, Error)) {
    OS << "Warning: last location expression '" << (Error.empty() ? "<empty>" : Error) << "' may not specify location\n";
    if (!confirmForceChoice(OS)) {
      return false;
    }
  }
  OS << "\nGenerating fixit with parameters:\n" <<
    "Checker Module:        " << Module << '\n' <<
    "Checker Name:          " << Name << '\n' <<
    "Checker Full Name:     " << getFullName(Name) << '\n' <<
    "Checker Matcher Type:  " << MatcherTypeFile << '\n' <<
    "Solve:                 " << SolveMethod << '\n' <<
    "Location:             '" << Location << "'\n" <<
    "Code:                 '" << Code << "'\n" <<
    "Note:                 '" << Note << "'\n";

  if (!confirmForceChoice(OS)) {
    return false;
  }

  std::string Command = "python " + CheckerQuery::ExtraToolsPath + "clang-query/add_new_query_based_fixit.py " +
    Module +
    " " + Name + " " +
    SolveMethod +
    " '" + Location + "'" +
    " '" + Code + "'" +
    " '" + Note + "'";

  std::system(Command.c_str());
  return true;
}

bool CheckerHelpQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  OS << "Before first 'checker' command you need to use 'script' command and "
        "specify to clang-tools-extra (for code generationg script)\n"
        "   - Relative   E.g. '../project//llvm/clang-tools-extra'\n"
        "   - Absolute   E.g. '/mnt/c/Users/Casey/Desktop/project/llvm/clang-tools-extra'\n"
        "'checker' command generates checker based parameteres:\n"
        "   1. module    E.g. readability\n"
        "   2. name      If you do not specify 'custom' prefix, it will be added.\n"
        "                E.g. avoid-raw-ptr -> custom-avoid-raw-ptr\n"
        "   3. matcher   Must be enclosed in quot marks '' if specified as raw matcher.\n"
        "                E.g. functionDecl(hasName(\"add\")).bind(\"add\")\n"
        "   4. callback  Must be enclosed in quot marks ''. May be 'null'.\n"
        "                E.g. 'getNumArgs() > 3')\n"
        "   5. message   Must be enclosed in ''.\n"
        "                E.g. 'use smart pointers-_-'\n"
        "MatchedDecl - node for callback call\n\n";
  return true;
}

bool FixitHelpQuery::run(llvm::raw_ostream &OS, QuerySession &QS) const {
  OS << "Before first 'fixit' command you need to use 'script' command and "
        "specify to clang-tools-extra (for code generationg script)\n"
        "   - Relative   (eg. '..project//llvm/clang-tools-extra')\n"
        "   - Absolute   (eg. '/mnt/c/Users/Casey/Desktop/project/llvm/clang-tools-extra')\n"
        "\'fixit\' command generates checker based parameteres:\n"
        "   1. module    E.g. readability\n"
        "   2. name      If you do not specify 'custom' prefix, it will be added.\n"
        "                E.g. avoid-raw-ptr -> custom-avoid-raw-ptr\n"
        "   3. solve     Insert, remove or replace\n"
        "   4. location  Must be enclosed in quot marks ''.\n"
        "                E.g. 'getBody()->getBeginLoc()'\n"
        "   5. code      Must be enclosed in ''. May be 'null'.\n"
        "                Must be specified if solve is insert or replace\n."
        "                E.g. '\"awesome_\" + Matched->getName()'\n"
        "   6. note      Must be enclosed in ''. May be 'null'.\n"
        "                E.g. 'replace raw pointer by smart pointer-_-'\n"
        "MatchedDecl - node for location call\n\n";
  return true;
}

std::string CheckerQuery::ExtraToolsPath = "null";

const llvm::StringMap<std::string> CheckerQuery::MatcherType = {
  {"functionDecl", "FunctionDecl"},
  {"cxxMethodDecl", "CXXMethodDecl"},
  {"lambdaExpr", "LambdaExpr"},
  {"ifStmt", "IfStmt"},
  {"forStmt", "ForStmt"},
  {"whileStmt", "WhileStmt"},
  {"returnStmt", "ReturnStmt"},
  {"compoundStmt", "CompoundStmt"},
  {"gotoStmt", "GotoStmt"},
  {"callExpr", "CallExpr"},
  {"binaryOperator", "BinaryOperator"},
  {"unaryOperator", "UnaryOperator"},
  {"varDecl", "VarDecl"},
  {"fieldDecl", "FieldDecl"},
  {"parmVarDecl", "ParmVarDecl"},
  {"cxxRecordDecl", "CXXRecordDecl"},
  {"recordDecl", "RecordDecl"},
  {"usingDirectiveDecl", "UsingDirectiveDecl"},
  {"namedDecl", "NamedDecl"},
  {"decl", "Decl"},
  {"functionTemplateDecl", "FunctionTemplateDecl"},
  {"classTemplateDecl", "ClassTemplateDecl"}
};

const llvm::StringMap<std::vector<std::string>> CheckerQuery::MatcherMethod = {
  {"FunctionDecl", {"getLocation", "getName", "getNameInfo", "getReturnType", 
    "getBody", "getNumParams", "getParamDecl", "isConstexpr", 
    "isVirtual", "isOverride", "getIdentifier"}},
  {"CXXMethodDecl", {"getLocation", "getName", "getReturnType", "getBody", 
    "isConst", "isVirtual", "isOverride", "isStatic", "getParent"}},
  {"LambdaExpr", {"getLocation", "getBeginLoc", "getEndLoc", "getCallOperator", "getCaptureDefault",
    "getCaptureInitializers", "getBody", "getLambdaClass", "isMutable", "isConstexpr"}},
  {"IfStmt", {"getIfLoc", "getThen", "getElse", "getCond", "getBeginLoc"}},
  {"ForStmt", {"getForLoc", "getInit", "getCondition", "getInc", "getBody"}},
  {"WhileStmt", {"getWhileLoc", "getCondition", "getBody"}},
  {"ReturnStmt", {"getReturnLoc", "getRetValue"}},
  {"CompoundStmt", {"getLBracLoc", "getRBracLoc", "body_begin", "body_end"}},
  {"GotoStmt", {"getGotoLoc", "getLabel"}},
  {"CallExpr", {"getBeginLoc", "getCalleeDecl", "getNumArgs", "getArg", 
    "getDirectCallee", "getCallee"}},
  {"BinaryOperator", {"getOperatorLoc", "getLHS", "getRHS", "getOpcode"}},
  {"UnaryOperator", {"getOperatorLoc", "getSubExpr", "getOpcode"}},
  {"VarDecl", {"getLocation", "getType", "getName", "getIdentifier", 
    "hasGlobalStorage", "isConstexpr", "getInit"}},
  {"FieldDecl", {"getLocation", "getType", "getName", "isPublic", "isPrivate", "isProtected"}},
  {"ParmVarDecl", {"getLocation", "getType", "getName"}},
  {"CXXRecordDecl", {"getLocation", "getName", "getDefinition", "getMethods", 
    "getFields", "getBases", "isClass", "isStruct"}},
  {"RecordDecl", {"getLocation", "getName", "isStruct", "isClass", "isUnion"}},
  {"UsingDirectiveDecl", {"getLocation", "getNominatedNamespaceAsWritten"}},
  {"NamedDecl", {"getLocation", "getName", "getIdentifier"}},
  {"Decl", {"getLocation", "getDeclKindName"}},
  {"FunctionTemplateDecl", {"getLocation", "getName", "getTemplatedDecl", "getTemplateParameters",
    "getNumTemplateParameters", "isConstexpr", "getSourceRange"}},
  {"ClassTemplateDecl", {"getLocation", "getName", "getTemplatedDecl",
    "getTemplateParameters", "getNumTemplateParameters", "getSourceRange"}}
};
const llvm::StringMap<std::string> CheckerQuery::MethodChainReturnType = {
  {"getBody", "*Stmt"},
  {"getParamDecl", "ParmVarDecl"},
  {"getThen", "*Stmt"},
  {"getElse", "*Stmt"},
  {"getCond", "*Expr"},
  {"getInit", "*Stmt"},
  {"getCondition", "*Expr"},
  {"getInc", "*Expr"},
  {"getRetValue", "*Expr"},
  {"getLabel", "LabelStmt"},
  {"getCalleeDecl", "FunctionDecl"},
  {"getDirectCallee", "FunctionDecl"},
  {"getCallee", "*Expr"},
  {"getArg", "*Expr"},
  {"getLHS", "*Expr"},
  {"getRHS", "*Expr"},
  {"getSubExpr", "*Expr"},
  {"getDefinition",	"CXXRecordDecl"},
  {"getMethods",	"CXXRecordDecl"},
  {"getFields",	"FieldDecl"},
  {"getTemplatedDecl", "*Decl"},
  {"getCallOperator", "CXXMethodDecl"},
  {"getLambdaClass", "CXXRecordDecl"}
};

} // namespace query
} // namespace clang
