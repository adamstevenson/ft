#pragma once

// The Review Pass for whoever has not written one of their own; hookSettings::reviewPass() is what the hooks use.
inline constexpr char REVIEW_PASS[] = R"(- anything this change left unreferenced
- a comment that no longer matches the code it sits next to
- a comment narrating history that belongs in the commit message
- a name that no longer describes what the thing does
- logic written again that already exists elsewhere
- a redundant expression, such as a comparison with true or false or a double negative
- leftovers: commented-out code, debug output, a stray TODO
- house style: tabs, an opening brace at the end of its line, no braces around a one-line if without an else,
  lowerCamelCase, explicit visibility, no ternary
- a function that gained a second responsibility, or takes a flag argument that makes it do two things
- a dependency created inside business logic instead of passed in
- a call that can fail and is not checked right after it, or whose failure is ignored; a value that passed its check
  needs no second one before each use
- an ordinary failure that crashes the program, such as a missing file, a denied permission or invalid input; only a
  major problem, such as corrupted state, deserves a crash, and then on purpose and with a logged reason
- a retry without a limit, or of something that is not safe to repeat
- an exception used to report a failure where a return code would do, or null returned or passed where an empty value or
  a result the caller can check would do
- a behavior change with no test anywhere in the change covering it
)";
