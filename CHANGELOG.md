# Changelog

All notable changes to Jabu are listed here.
Jabu follows [Semantic Versioning](https://semver.org). Before 1.0, any version may change the language.

## [Unreleased]

### Added

- `struct` with fields of any type, created with `Name { field: value }`.
- Reading and changing fields with `.`, including nested fields like `a.b.c = 1`.
- `print` and `{}` show structs, like `Point { x: 1, y: 2 }`.

## [0.3.0] - 2026-12-20

First public version.

### Added

- `jabu run`, `jabu build`, `jabu c`, `jabu ast`, `jabu tokens` and `jabu version` commands.
- Compilation to C, built with the system C compiler.
- Functions with typed parameters and return values, callable in any order.
- `let` (fixed) and `var` (changeable) variables.
- `int`, `bool` and `str` types, checked at compile time.
- `if`, `else if` and `else`.
- `for i in a to b`, `while`, `break` and `continue`.
- Text interpolation with `{}` in any text, joining texts with `+`.
- `.length` (counts letters, not bytes), `.bytes`, `.upper()`, `.lower()`, `.trim()` and `.has()`.
- `print` and `input`.
- Integer overflow and division by zero stop the program with a clear message.
- Error messages with file and line.

### Known limitations

- Texts created while the program runs are only freed when it ends.
- Only Linux x86-64 is supported.

[0.3.0]: https://github.com/jabulang/jabu/releases/tag/v0.3.0
