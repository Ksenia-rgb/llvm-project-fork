//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CustomReturnBoolForPredicateCheck.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"

using namespace clang::ast_matchers;

namespace clang::tidy::readability {

void CustomReturnBoolForPredicateCheck::registerMatchers(MatchFinder *Finder) {
  // FIXME: Add matchers.
  Finder->addMatcher(functionDecl(returns(asString("int")), matchesName("is.*")).bind("pred"), this);
}

void CustomReturnBoolForPredicateCheck::check(const MatchFinder::MatchResult &Result) {
  // FIXME: Add callback implementation.
  const auto *MatchedDecl = Result.Nodes.getNodeAs<FunctionDecl>("pred");
  if (!MatchedDecl || false)
    return;

  //FIXME: Add fixit implementation.

  auto Diag = diag(MatchedDecl->getLocation(), "predicates should return bool")
      << MatchedDecl;
  Diag << FixItHint::CreateReplacement(MatchedDecl->getReturnTypeSourceRange().getBegin(), bool);
}

} // namespace clang::tidy::readability
