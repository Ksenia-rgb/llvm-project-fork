//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CustomAvoidStdContainersCheck.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang::tidy::readability {

void CustomAvoidStdContainersCheck::registerMatchers(MatchFinder *Finder) {
  // FIXME: Add matchers.
  Finder->addMatcher(varDecl(hasType(cxxRecordDecl(matchesName("^::std::(vector|map|set|list|deque)$")))).bind("dummy"), this);
}

void CustomAvoidStdContainersCheck::check(const MatchFinder::MatchResult &Result) {
  // FIXME: Add callback implementation.
  const auto *MatchedDecl = Result.Nodes.getNodeAs<VarDecl>("dummy");
  if (!MatchedDecl || false)
    return;

  //FIXME: Add fixit implementation.

  auto Diag = diag(MatchedDecl->getLocation(), "do not use standart containers")
      << MatchedDecl;
  Diag << FixItHint::CreateRemoval(MatchedDecl->getLocation());
  diag(MatchedDecl->getLocation(), "be brave and write your own containers", DiagnosticIDs::Note);
}

} // namespace clang::tidy::readability
