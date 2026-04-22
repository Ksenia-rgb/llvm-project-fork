// RUN: %check_clang_tidy %s readability-custom-return-bool-for-predicate %t

// FIXME: Add something that triggers the check here.
void f1();
// CHECK-MESSAGES: :[[@LINE-1]]:6: warning: predicates should return bool) [readability-custom-return-bool-for-predicate]

// FIXME: Verify the applied fix.
//   * Make the CHECK patterns specific enough and try to make verified lines
//     unique to avoid incorrect matches.
//   * Use {{}} for regular expressions.
// CHECK-FIXES: {{^}}void awesome_f();{{$}}

// FIXME: Add something that doesn't trigger the check here.
void f2();
