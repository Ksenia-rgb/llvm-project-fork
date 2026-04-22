//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CustomBoolPrefixCheck.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang::tidy::readability {

void CustomBoolPrefixCheck::registerMatchers(MatchFinder *Finder) {
  // FIXME: Add matchers.
  Finder->addMatcher(functionDecl(returns(booleanType()), unless(isTemplateInstantiation())).bind("func"), this);
}

void CustomBoolPrefixCheck::check(const MatchFinder::MatchResult &Result) {
  // FIXME: Add callback implementation.
  const auto *MatchedDecl = Result.Nodes.getNodeAs<FunctionDecl>("func");
  if (!MatchedDecl || (!MatchedDecl->getName().empty() && MatchedDecl->getName().find("is")))
    return;

  //FIXME: Add fixit implementation.

  auto Diag = diag(MatchedDecl->getLocation(), "functions returning bool must have prefix \"is\"")
      << MatchedDecl;
  Diag << FixItHint::CreateReplacement(
    SourceRange(Func->getLocation(), Func->getLocation().getLocWithOffset(MatchedDecl->getName().length())),
    "is" + MatchedDecl->getName());
}

} // namespace clang::tidy::readability
