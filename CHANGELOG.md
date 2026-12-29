# Changelog

All notable changes to the Zuv Tools project are documented here.

## [0.2.0] - 2026-12-29

### Added

* **VS Code Language Features & Grammar Alignment (Phase 1):**
  * Updated `zuv.tmLanguage.json` for latest Zuv syntax (`:` vs `::` return types, `<T, U>` generics, arrow functions `=>`, `sw`, `try`/`cth`/`fin`/`thr`, `asc`/`ascST`/`wrk`, `typ`/`type`, `enum`, `obj`, `new`, `self`, `macro`, `extern`/`pub extern "C"`, `unsafe`, `size`, `as`, `and`/`or`/`not`, primitive types, `und`/`nan`/`Infinity`, backtick template literals with `${...}` interpolation, octal/scientific/BigInt numbers, `@attributes`, `#stringify`, `UPPER_CASE` constants, updated stdlib methods/modules, fixed operator precedence and `::` vs object properties).
  * Updated `language-configuration.json` with backtick auto-closing/surrounding pairs and safer block/`=>` indentation rules.
  * Registered `mutable` semantic token modifier and `semanticTokenScopes` in `package.json`.
  * Refreshed `snippets/zuv.json` (removed `mch`/`main`, fixed `obj`/`asc`/`fn`, added `fnt`, `fnpf`, `arrow`, `elif`, `fr`, `frof`, `frin`, `sw`, `try`, `enum`, `ascst`, `prm`, `extern`, `macro`, `unsafe`, `impfrm`).
* **LSP Engine Upgrade (Phase 2):**
  * Zero-dependency JSON-RPC 2.0 parser/serializer (`src/Json.{h,cpp}`), UTF-8/UTF-16 document store with incremental sync (`src/DocumentStore.{h,cpp}`), and C++17 Zuv lexer (`src/Lexer.{h,cpp}`).
  * Binary stdio mode on Windows, chunk-safe `Content-Length` framing, startup logs moved to `stderr`, full lifecycle handling (`initialize`, `initialized`, `shutdown`, `exit`).
* **Scope Resolution & Standard Library Metadata (Phase 3):**
  * Standard library metadata tables (`src/ZuvStdLib.{h,cpp}`) covering `str`, `arr`, `fs` (incl. `stat` fields & async ops), `os`, `time`, `mth`/`Math`, `debug`, `net`/`dns`/`http`/`ws`, `ipc`, `term`/`pty`, `os/signal`, `thrd`/`mtx`/`chan`/`atmc`, `mem`, `ffi`, `Prm`, `glb`, builtins, attributes, and keywords.
  * Hierarchical symbol table extractor (`src/SymbolTable.{h,cpp}`) and multi-file module resolver (`src/ModuleResolver.{h,cpp}`) with Go-style capitalization exports.
* **LSP Features (Phase 4):**
  * Context-aware autocomplete (`.`/`?.`, `::`, `@`, `imp`/`frm`, in-scope & imported symbols).
  * Go-to-definition (`Ctrl+Click` / `F12`) for local, member/static, import path, and cross-file symbols.
  * Markdown hover tooltips for functions, constants, stdlib methods, attributes, builtins, and keywords.
  * Semantic tokens (`textDocument/semanticTokens/full`) and hierarchical document symbols (`textDocument/documentSymbol`).
  * Real-time diagnostics (lexer errors, delimiter balance, `E0301` private imports, immutable `UPPER_CASE` constant reassignment).

### Fixed

* Automatically checks GitHub Releases (`releases/latest`) and updates `~/zuv/bin/<binary>` when a newer version is published (tracking the installed tag in `zuv-lsp.version`).
* Fixed HTTP 404 download failures when `package.json` version does not yet have a matching GitHub Release tag; removed bundled `.exe` assumption for Marketplace installs.

## [0.1.0] - 2026-08-20

### Added

* Enhanced TextMate syntax grammar (`zuv.tmLanguage.json`) for comprehensive syntax coloring:
  * Function declarations and parameter highlighting (`funcName arg1, arg2 {`).
  * Parenthesis-less and parenthesized function call expressions with argument-aware lookahead.
  * Return arrow (`->`) and pattern matching arrow (`=>`) operators.
  * Dot member access and standard library method invocations (`.ln`, `.cnt`, `.sub`, `.slc`, `.chr`, `.cat`, `.eq`).
  * Object literal property keys (`key: value`).
  * Standard library modules (`str`, `arr`, `fs`, `time`, `math`, `io`, `sys`, `net`, `json`).
  * Built-in functions and standard shortforms (`prnt`, `lg`, `wrn`, `inf`, `err`, `sh`, `rF`, `wF`, `fE`, `sF`, `nw`, `sl`, `panic`, `assert`).
  * String escape sequences (`\n`, `\t`, `\"`, `\xHH`, `\uHHHH`) and block comments (`/* ... */`).
* VS Code language configuration (`language-configuration.json`):
  * Auto-closing and surrounding bracket/quote pairs (`{}`, `[]`, `()`, `""`, `''`).
  * Line and block comment toggling shortcuts.
  * Smart indentation rules for blocks and control structures.
  * Identifier word boundary regex pattern.
* Code snippets (`snippets/zuv.json`):
  * Templates for function declarations (`fn`), `main`, `if`, `ifelse`, `wh`, `mch`, `obj`, `asc`, `lg`, and `imp`.

## [0.0.2] - 2026-08-16

### Added

* Automatic Zuv LSP download on VS Code extension startup.
* Platform-specific LSP builds:

  * Windows x64
  * Linux x64
  * macOS ARM64
* Local Zuv tool directory at `~/zuv/bin`.
* Automatic use of the locally installed LSP when available.
* Automatic download of the matching LSP version from GitHub Releases.
* GitHub Actions CI and release workflows.

## [0.0.1] - 2026-08-16

### Added

* Initial Zuv Language Server release.
* VS Code extension for Zuv language support.
* Zuv `.zv` file support.
* Language Server Protocol (LSP) integration.