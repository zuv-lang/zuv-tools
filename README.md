# Zuv Tools & VS Code Extension

Developer tools for the **[Zuv programming language](https://github.com/zuv-lang/zuv)**, including the Zuv Language Server and official VS Code extension.

## Features

* **Language Server Protocol (LSP v0.2.0)**: Stdio JSON-RPC 2.0 server with incremental document sync and UTF-16 positioning.
* **Rich Syntax Highlighting & Semantic Tokens**: TextMate grammar and LSP semantic tokens matching Zuv's latest syntax (functions `:`/`::`, generics `<T>`, arrows `=>`, template literals `` `${...}` ``, `sw`, `try`/`cth`/`fin`, `obj`, `enum`, `typ`, `macro`, `extern`, `unsafe`).
* **Autocomplete & IntelliSense**: Context-aware suggestions for `.` / `?.` (`str`, `arr`, `fs`, `stat`, `os`, `time`, `mth`, `net`, `ipc`, `term`, `pty`, `signal`, `thrd`, `mem`, `ffi`, `Prm`, `glb`, `obj`, `enum`), `Type::` static methods, `@` attributes, `imp`/`frm` modules, and in-scope symbols.
* **Go-to-Definition (`Ctrl+Click` / `F12`)**: Local, member/static, import path, and cross-file symbol navigation.
* **Hover Tooltips & Outline Symbols**: Markdown signatures, doc comments, constant mutability notes, and hierarchical document symbols.
* **Real-Time Diagnostics**: Lexer errors, unmatched/unclosed delimiters, Go-style private import checks (`E0301`), and immutable `UPPER_CASE` constant reassignment errors.
* **Automatic LSP Management**: Downloads and auto-updates the matching platform LSP release from GitHub Releases (`~/zuv/bin`).
* **Cross-Platform LSP**: Windows x64, Linux x64, and macOS ARM64.

## VS Code Extension

Install the official **[Zuv VS Code Extension](https://marketplace.visualstudio.com/items?itemName=zuv-lang.vscode-zuv)** from the Visual Studio Code Marketplace.

The extension automatically detects the user's platform and downloads the matching Zuv Language Server from GitHub Releases when it is not already available.

The LSP is stored in:

```text
Windows: C:\Users\<user>\zuv\bin
Linux:   /home/<user>/zuv/bin
macOS:   /Users/<user>/zuv/bin
```

## Build Language Server

From the `zuv-tools` directory:

```bash
clang++ -std=c++17 -Isrc -o zuv-lsp src/main.cpp src/LSP.cpp src/Json.cpp src/DocumentStore.cpp src/Lexer.cpp src/ZuvStdLib.cpp src/SymbolTable.cpp src/ModuleResolver.cpp
```

## Build VS Code Extension

```bash
# Navigate to the VS Code extension directory
cd editors/vscode

# Install Node.js dependencies
npm install

# Compile TypeScript source (src/extension.ts -> out/extension.js)
npm run compile

# Package the extension, including the already-built zuv-lsp.exe server
npx vsce package

# Install the packaged extension in VS Code
code --install-extension vscode-zuv-0.2.0.vsix --force
```

## Project Links

* **Zuv Language:** https://github.com/zuv-lang/zuv
* **Zuv Tools:** https://github.com/zuv-lang/zuv-tools
* **VS Code Extension:** https://marketplace.visualstudio.com/items?itemName=zuv-lang.vscode-zuv

## License

MIT
