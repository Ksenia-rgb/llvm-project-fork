//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CustomAvoidRawPointersCheck.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang::tidy::readability {

void CustomAvoidRawPointersCheck::registerMatchers(MatchFinder *Finder) {
  // FIXME: Add matchers.
  Finder->addMatcher(parmVarDecl(hasType(pointerType()), hasAncestor(cxxRecordDecl(isPublic()))).bind("param"), this);
}

void CustomAvoidRawPointersCheck::check(const MatchFinder::MatchResult &Result) {
  // FIXME: Add callback implementation.
  const auto *MatchedDecl = Result.Nodes.getNodeAs<ParmVarDecl>("param");
  if (!MatchedDecl || false)
    return;

  //FIXME: Add fixit implementation.

  auto Diag = diag(MatchedDecl->getLocation(), "avoid raw pointers in public API, use smart pointers")
      << MatchedDecl;
}

} // namespace clang::tidy::readability
