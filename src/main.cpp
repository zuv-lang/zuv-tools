#include "LSP.h"

#include <cstdio>
#include <iostream>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(int /*argc*/, char** /*argv*/) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::cerr << "[zuv-lsp] Starting Standalone Zuv Language Server (v0.2.0)...\n";
    return LSP::runServer();
}
