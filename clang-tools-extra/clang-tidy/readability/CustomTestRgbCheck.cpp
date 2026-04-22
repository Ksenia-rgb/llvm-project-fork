//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CustomTestRgbCheck.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang::tidy::readability {

void CustomTestRgbCheck::registerMatchers(MatchFinder *Finder) {
  // FIXME: Add matchers.
  Finder->addMatcher(ifStmt().bind("x"), this);
}

void CustomTestRgbCheck::check(const MatchFinder::MatchResult &Result) {
  // FIXME: Add callback implementation.
  const auto *MatchedDecl = Result.Nodes.getNodeAs<IfStmt>("x");
  if (!MatchedDecl || MatchedDecl->getCond()->getNumArgs() > 2)
    return;

  //FIXME: Add fixit implementation.

  auto Diag = diag(MatchedDecl->getLocation(), "test warning: non virt") << MatchedDecl;
  Diag << FixItHint::CreateRemoval(MatchedDecl->getIfLoc());
  diag(MatchedDecl->getLocation(), "do not use more than 2 conditions", DiagnosticIDs::Note);
}

} // namespace clang::tidy::readability
