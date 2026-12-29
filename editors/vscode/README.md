# Zuv for VS Code

Official Visual Studio Code support for the **[Zuv programming language](https://github.com/zuv-lang/zuv)**.

Zuv is a modern, high-performance, statically typed compiled language built on LLVM. It focuses on simple, concise syntax, memory safety, native performance, and a productive developer experience.

## Features

* Zuv `.zv` syntax highlighting, semantic tokens, backtick template literals, and code snippets
* Context-aware autocomplete (`.`, `?.`, `::`, `@`, `imp`/`frm`, and in-scope/imported symbols)
* Go-to-Definition (`Ctrl+Click` / `F12`) across local and multi-file modules
* Hover tooltips with signatures, doc comments, stdlib docs, and constant notes
* Hierarchical document outline symbols (`obj` and `enum` children)
* Real-time diagnostics (lexer errors, delimiter balance, `E0301` private imports, immutable `UPPER_CASE` constant checks)
* Automatic LSP download and updates from GitHub Releases into `~/zuv/bin`
* Windows x64, Linux x64, and macOS ARM64 support

## What This Extension Does

The extension connects Visual Studio Code to the **Zuv Language Server**, providing language-aware development features while you write Zuv code.

It recognizes `.zv` files and communicates with the Zuv LSP to analyze source code and provide diagnostics and other editor functionality.

The language server is maintained as part of **Zuv Developer Tools**.

## Zuv Language

Zuv is designed around the idea:

> **Write Less, Do More. Code Like You Chat.**

Key language features include:

* Parenthesis-free syntax
* Static borrow checking
* LLVM-based native code generation
* Fluent dot methods
* Native multithreading
* Async/await
* Self-hosting compiler

## Project Links

* **Zuv Language:** https://github.com/zuv-lang/zuv
* **VS Code Extension:** https://marketplace.visualstudio.com/items?itemName=zuv-lang.vscode-zuv