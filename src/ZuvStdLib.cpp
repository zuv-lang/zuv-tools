#include "ZuvStdLib.h"

#include <algorithm>

namespace {

StdSymbol fn(std::string name, std::string sig, std::string doc, std::string ret = "") {
    return { std::move(name), StdSymbolKind::Function, std::move(sig), "", std::move(doc), std::move(ret) };
}

StdSymbol mth(std::string name, std::string sig, std::string doc, std::string ret = "") {
    return { std::move(name), StdSymbolKind::Method, std::move(sig), "", std::move(doc), std::move(ret) };
}

StdSymbol prop(std::string name, std::string sig, std::string doc, std::string ret = "") {
    return { std::move(name), StdSymbolKind::Property, std::move(sig), "", std::move(doc), std::move(ret) };
}

StdSymbol cst(std::string name, std::string sig, std::string doc, std::string ret = "") {
    return { std::move(name), StdSymbolKind::Constant, std::move(sig), "", std::move(doc), std::move(ret) };
}

StdSymbol attr(std::string name, std::string sig, std::string doc) {
    return { std::move(name), StdSymbolKind::Attribute, std::move(sig), "", std::move(doc), "" };
}

std::string normalizeModuleKey(const std::string& raw) {
    std::string key = raw;
    if (key.size() >= 4 && key.compare(0, 4, "std/") == 0) {
        key = key.substr(4);
    } else if (key.size() >= 3 && key.compare(0, 3, "os/") == 0) {
        key = key.substr(3);
    }
    if (key == "Math") {
        key = "mth";
    }
    return key;
}

} // namespace

const std::vector<StdSymbol>& StdLib::stringMethods() {
    static const std::vector<StdSymbol> kMethods = {
        prop("len", "text.len :: num", "Length of the string in characters/bytes.", "num"),
        mth("contains", "text.contains sub: str :: bool", "Returns true if the string contains the substring.", "bool"),
        mth("sub", "text.sub start: num, len: num :: str", "Extracts a substring starting at start with length len.", "str"),
        mth("slice", "text.slice start: num, end: num :: str", "Slices the string between start (inclusive) and end (exclusive).", "str"),
        mth("chr", "text.chr idx: num :: str", "Returns the single character at zero-based index idx.", "str"),
        mth("concat", "text.concat other: str :: str", "Concatenates another string and returns the result.", "str"),
        mth("eq", "text.eq other: str :: bool", "Checks exact equality with another string.", "bool")
    };
    return kMethods;
}

const std::vector<StdSymbol>& StdLib::arrayMethods() {
    static const std::vector<StdSymbol> kMethods = {
        prop("len", "items.len :: num", "Number of elements currently in the array.", "num"),
        prop("cap", "items.cap :: num", "Current allocated element capacity of the array.", "num"),
        mth("push", "items.push value :: void", "Appends an element to the end of the array.", "void"),
        mth("pop", "items.pop :: any", "Removes and returns the last element of the array.", "any")
    };
    return kMethods;
}

const std::vector<StdSymbol>& StdLib::statFields() {
    static const std::vector<StdSymbol> kFields = {
        prop("size", "st.size :: num", "File size in bytes.", "num"),
        prop("isFile", "st.isFile :: bool", "True if the path is a regular file.", "bool"),
        prop("isDirectory", "st.isDirectory :: bool", "True if the path is a directory.", "bool"),
        prop("mode", "st.mode :: num", "File mode and permission bits.", "num"),
        prop("ino", "st.ino :: num", "Inode / file identifier.", "num"),
        prop("dev", "st.dev :: num", "Device identifier containing the file.", "num"),
        prop("mtimeMs", "st.mtimeMs :: num", "Last modification timestamp in milliseconds.", "num"),
        prop("ctimeMs", "st.ctimeMs :: num", "Last status-change timestamp in milliseconds.", "num"),
        prop("birthtimeMs", "st.birthtimeMs :: num", "Creation timestamp in milliseconds.", "num"),
        prop("mtime", "st.mtime :: str", "Formatted last modification timestamp.", "str"),
        prop("ctime", "st.ctime :: str", "Formatted status-change timestamp.", "str"),
        prop("birthtime", "st.birthtime :: str", "Formatted creation timestamp.", "str")
    };
    return kFields;
}

const std::vector<StdModule>& StdLib::modules() {
    static const std::vector<StdModule> kModules = {
        { "str", "std/str", "String manipulation dot-methods and indexing.", stringMethods() },
        { "arr", "std/arr", "Dynamic array dot-methods and capacity helpers.", arrayMethods() },
        {
            "fs", "std/fs", "Filesystem I/O, descriptors, streams, vectored I/O, and async file ops.",
            {
                fn("wF", "wF path: str, content: str :: num", "Writes content to a file (creating or truncating it).", "num"),
                fn("rF", "rF path: str :: str", "Reads the full contents of a file as a string.", "str"),
                fn("fE", "fE path: str :: bool", "Returns true if a file or directory exists.", "bool"),
                fn("appF", "appF path: str, content: str :: num", "Appends content to an existing file.", "num"),
                fn("cpF", "cpF src: str, dst: str :: num", "Copies a file from src to dst.", "num"),
                fn("mvF", "mvF oldPath: str, newPath: str :: num", "Moves or renames a file.", "num"),
                fn("rmF", "rmF path: str :: num", "Deletes a file or directory.", "num"),
                fn("rm", "fs.rm path: str :: num", "Deletes a file or directory.", "num"),
                fn("realP", "realP path: str :: str", "Resolves the canonical absolute path.", "str"),
                fn("acc", "acc path: str, mode: num :: bool", "Checks file accessibility for the given mode.", "bool"),
                fn("truncF", "truncF path: str, len: num :: num", "Truncates a file to len bytes.", "num"),
                fn("utime", "utime path: str, atime: num, mtime: num :: num", "Updates access and modification timestamps.", "num"),
                fn("chmod", "chmod path: str, mode: num :: num", "Updates file permission bits.", "num"),
                fn("stat", "stat path: str :: Stat", "Returns metadata (.size, .isFile, .isDirectory, timestamps, mode, ino, dev).", "Stat"),
                fn("mkD", "mkD dir: str :: num", "Creates a directory.", "num"),
                fn("mkTmp", "mkTmp :: str", "Creates and returns the path of a temporary file.", "str"),
                fn("symL", "symL target: str, linkPath: str :: num", "Creates a symbolic link.", "num"),
                fn("rLink", "rLink linkPath: str :: str", "Reads the target of a symbolic link.", "str"),
                fn("opnDir", "opnDir path: str :: str[]", "Lists entries in a directory.", "str[]"),
                fn("wtch", "wtch path: str :: any", "Registers a filesystem watcher on a path.", "any"),
                fn("opn", "opn path: str, flags: num :: num", "Opens a low-level file descriptor.", "num"),
                fn("wAt", "wAt fd: num, data: str, offset: num :: num", "Writes bytes to fd at offset.", "num"),
                fn("rAt", "rAt fd: num, len: num, offset: num :: str", "Reads len bytes from fd at offset.", "str"),
                fn("cls", "cls fd: num :: num", "Closes an open file descriptor.", "num"),
                fn("rStrm", "rStrm path: str :: str", "Reads a file via streamed chunked I/O.", "str"),
                fn("wStrm", "wStrm path: str, data: str :: num", "Writes a file via streamed chunked I/O.", "num"),
                fn("wVec", "wVec fd: num, buffers: str[] :: num", "Performs vectored write to a descriptor.", "num"),
                fn("rVec", "rVec fd: num, count: num :: str[]", "Performs vectored read from a descriptor.", "str[]"),
                fn("wFAsync", "fs.wFAsync(path: str, content: str): Prm", "Non-blocking async file write returning a Prm.", "Prm"),
                fn("rFAsync", "fs.rFAsync(path: str): Prm", "Non-blocking async file read returning a Prm.", "Prm")
            }
        },
        {
            "os", "std/os", "Process environment, paths, hardware info, and shell execution.",
            {
                prop("args", "os.args :: str[]", "Command-line arguments passed to the process.", "str[]"),
                prop("cwd", "os.cwd :: str", "Current working directory.", "str"),
                fn("env", "os.env key: str :: str", "Reads an environment variable.", "str"),
                fn("setenv", "setenv key: str, value: str :: num", "Sets an environment variable.", "num"),
                prop("typ", "os.typ :: str", "Operating system type name.", "str"),
                prop("rel", "os.rel :: str", "Operating system release version.", "str"),
                prop("arch", "os.arch :: str", "CPU architecture identifier.", "str"),
                prop("plt", "plt :: str", "Platform target triple.", "str"),
                prop("totMem", "os.totMem :: num", "Total physical RAM in bytes.", "num"),
                prop("freMem", "os.freMem :: num", "Free physical RAM in bytes.", "num"),
                prop("cpus", "os.cpus :: num", "CPU processor core count.", "num"),
                prop("par", "os.par :: num", "Recommended thread parallelism.", "num"),
                prop("host", "os.host :: str", "System hostname.", "str"),
                prop("uInfo", "os.uInfo :: str", "Current OS username.", "str"),
                prop("home", "os.home :: str", "Current user home directory.", "str"),
                prop("tmpDir", "os.tmpDir :: str", "System temporary directory.", "str"),
                prop("endian", "os.endian :: str", "System endianness.", "str"),
                prop("eol", "os.eol :: str", "Platform line ending sequence.", "str"),
                prop("devNull", "os.devNull :: str", "Platform null device path.", "str"),
                prop("uptm", "os.uptm :: num", "System uptime in seconds.", "num"),
                prop("getPri", "os.getPri :: num", "Current process scheduling priority.", "num"),
                fn("sh", "sh command: str :: str", "Executes a shell command.", "str")
            }
        },
        {
            "time", "std/time", "Epoch clocks, high-resolution monotonic timers, and sleep.",
            {
                prop("now", "time.now :: num", "Current Unix epoch time in milliseconds (alias: nw).", "num"),
                prop("unix", "time.unix :: num", "Current POSIX epoch time in seconds (alias: unx).", "num"),
                prop("mono", "time.mono :: num", "High-resolution monotonic timestamp in nanoseconds (alias: mono).", "num"),
                fn("sleep", "time.sleep ms: num :: void", "Pauses execution for ms milliseconds (alias: sl).", "void")
            }
        },
        {
            "mth", "std/mth", "Hardware math intrinsics and mathematical constants (also aliased as Math).",
            {
                fn("abs", "mth.abs x: num :: num", "Absolute value.", "num"),
                fn("ceil", "mth.ceil x: num :: num", "Rounds up to the nearest integer.", "num"),
                fn("floor", "mth.floor x: num :: num", "Rounds down to the nearest integer.", "num"),
                fn("round", "mth.round x: num :: num", "Rounds to the nearest integer.", "num"),
                fn("trunc", "mth.trunc x: num :: num", "Truncates the fractional part.", "num"),
                fn("sqrt", "mth.sqrt x: num :: num", "Square root.", "num"),
                fn("pow", "mth.pow base: num, exp: num :: num", "Raises base to the power exp.", "num"),
                fn("max", "mth.max a: num, b: num :: num", "Returns the larger of two values.", "num"),
                fn("min", "mth.min a: num, b: num :: num", "Returns the smaller of two values.", "num"),
                fn("sin", "mth.sin x: num :: num", "Sine of x (radians).", "num"),
                fn("cos", "mth.cos x: num :: num", "Cosine of x (radians).", "num"),
                fn("tan", "mth.tan x: num :: num", "Tangent of x (radians).", "num"),
                fn("asin", "mth.asin x: num :: num", "Arcsine of x.", "num"),
                fn("acos", "mth.acos x: num :: num", "Arccosine of x.", "num"),
                fn("atan", "mth.atan x: num :: num", "Arctangent of x.", "num"),
                fn("atan2", "mth.atan2 y: num, x: num :: num", "Two-argument arctangent.", "num"),
                fn("log", "mth.log x: num :: num", "Natural logarithm.", "num"),
                fn("exp", "mth.exp x: num :: num", "Exponential e^x.", "num"),
                fn("rand", "mth.rand :: num", "Returns a pseudo-random number.", "num"),
                cst("PI", "mth.PI :: num", "Ratio of circumference to diameter (~3.14159265).", "num"),
                cst("E", "mth.E :: num", "Euler's number (~2.71828182).", "num"),
                cst("SQRT2", "mth.SQRT2 :: num", "Square root of 2 (~1.41421356).", "num")
            }
        },
        {
            "debug", "std/debug", "Stack unwinding and diagnostic helpers.",
            {
                fn("backtrace", "debug.backtrace() :: any[]", "Captures the current runtime call stack.", "any[]"),
                fn("dumpStack", "debug.dumpStack() :: void", "Prints the current runtime stack trace.", "void")
            }
        },
        {
            "net", "std/net", "TCP/UDP sockets, listeners, and named pipes.",
            {
                fn("tcpSock", "net.tcpSock() :: num", "Creates a TCP socket descriptor.", "num"),
                fn("udpSock", "net.udpSock() :: num", "Creates a UDP socket descriptor.", "num"),
                fn("setTimeout", "net.setTimeout sock: num, ms: num :: num", "Configures socket timeout in milliseconds.", "num"),
                fn("setNonBlocking", "net.setNonBlocking sock: num, enabled: num :: num", "Enables or disables non-blocking mode.", "num"),
                fn("tcpSrv", "net.tcpSrv host: str, port: num :: num", "Creates and binds a TCP server socket.", "num"),
                fn("tcpCli", "net.tcpCli host: str, port: num :: num", "Connects a TCP client socket.", "num"),
                fn("send", "net.send sock: num, data: str :: num", "Sends data over a socket.", "num"),
                fn("accept", "net.accept srv: num :: num", "Accepts an incoming connection.", "num"),
                fn("recv", "net.recv sock: num, maxBytes: num :: str", "Receives data from a socket.", "str"),
                fn("close", "net.close sock: num :: num", "Closes a socket or pipe.", "num"),
                fn("listen", "net.listen kindOrAddr: str, ... :: num", "Starts listening on a socket or named pipe.", "num"),
                fn("conn", "net.conn addr: str :: num", "Connects to a listener or named pipe.", "num")
            }
        },
        {
            "dns", "std/net", "DNS forward and reverse lookup utilities.",
            {
                fn("lookup", "dns.lookup host: str :: str", "Resolves a hostname to an IP address.", "str"),
                fn("reverseLookup", "dns.reverseLookup ip: str :: str", "Resolves an IP address to a hostname.", "str")
            }
        },
        {
            "http", "std/net", "HTTP request parsing and response formatting.",
            {
                fn("fmtRes", "http.fmtRes status: num, contentType: str, body: str :: str", "Formats an HTTP response message.", "str"),
                fn("parseReq", "http.parseReq raw: str :: any", "Parses a raw HTTP request string.", "any")
            }
        },
        { "ws", "std/net", "WebSocket module exported from std/net.", {} },
        {
            "ipc", "ipc", "Named mutexes, semaphores, events, and shared memory.",
            {
                fn("mutex", "ipc.mutex name: str :: any", "Creates or opens a named cross-process mutex.", "any"),
                fn("lock", "ipc.lock handle: any :: num", "Acquires a named mutex.", "num"),
                fn("tryLock", "ipc.tryLock handle: any :: num", "Attempts to acquire a named mutex without blocking.", "num"),
                fn("unlock", "ipc.unlock handle: any :: num", "Releases a named mutex.", "num"),
                fn("close", "ipc.close handle: any :: num", "Closes an IPC handle.", "num"),
                fn("sem", "ipc.sem name: str, initial: num, max: num :: any", "Creates or opens a named semaphore.", "any"),
                fn("semWait", "ipc.semWait sem: any, timeoutMs: num :: num", "Waits on a semaphore.", "num"),
                fn("semPost", "ipc.semPost sem: any, count: num :: num", "Increments/posts a semaphore.", "num"),
                fn("semTryWait", "ipc.semTryWait sem: any :: num", "Non-blocking semaphore wait.", "num"),
                fn("event", "ipc.event name: str, manualReset: num, initialState: num :: any", "Creates or opens a named event.", "any"),
                fn("eventSet", "ipc.eventSet evt: any :: num", "Signals a named event.", "num"),
                fn("eventWait", "ipc.eventWait evt: any, timeoutMs: num :: num", "Waits for a named event.", "num"),
                fn("eventReset", "ipc.eventReset evt: any :: num", "Resets a named event.", "num"),
                fn("shm", "ipc.shm name: str, size: num :: any", "Creates a named shared memory mapping.", "any"),
                fn("openShm", "ipc.openShm name: str, size: num :: any", "Opens an existing shared memory mapping.", "any"),
                fn("write", "ipc.write shm: any, offset: num, data: str :: num", "Writes a string into shared memory.", "num"),
                fn("readStr", "ipc.readStr shm: any, offset: num :: str", "Reads a string from shared memory.", "str"),
                fn("flush", "ipc.flush shm: any, size: num :: num", "Flushes shared memory changes.", "num"),
                fn("unmap", "ipc.unmap shm: any :: num", "Unmaps a shared memory region.", "num")
            }
        },
        {
            "term", "term", "Raw terminal mode, dimensions, non-blocking input, and ANSI colors.",
            {
                fn("isRaw", "term.isRaw() :: bool", "Returns true if terminal is in raw mode.", "bool"),
                fn("makeRaw", "term.makeRaw() :: void", "Switches terminal to raw mode.", "void"),
                fn("restore", "term.restore() :: void", "Restores original terminal mode.", "void"),
                fn("width", "term.width() :: num", "Current terminal width in columns.", "num"),
                fn("height", "term.height() :: num", "Current terminal height in rows.", "num"),
                fn("size", "term.size() :: any", "Returns terminal dimensions.", "any"),
                fn("hasKey", "term.hasKey() :: bool", "Checks if a key event is available.", "bool"),
                fn("readKey", "term.readKey(timeoutMs: num): str", "Reads a key without blocking past timeoutMs.", "str"),
                fn("color", "term.color name: str, text: str :: str", "Wraps text in an ANSI color sequence.", "str"),
                fn("bold", "term.bold text: str :: str", "Formats text in bold ANSI style.", "str"),
                fn("red", "term.red text: str :: str", "Formats text in red ANSI color.", "str"),
                fn("green", "term.green text: str :: str", "Formats text in green ANSI color.", "str"),
                fn("yellow", "term.yellow text: str :: str", "Formats text in yellow ANSI color.", "str"),
                fn("blue", "term.blue text: str :: str", "Formats text in blue ANSI color.", "str"),
                fn("cyan", "term.cyan text: str :: str", "Formats text in cyan ANSI color.", "str"),
                fn("reset", "term.reset :: str", "ANSI reset escape sequence.", "str")
            }
        },
        {
            "pty", "pty", "Pseudo-terminal creation, spawning, resizing, and reading.",
            {
                fn("open", "pty.open cols: num, rows: num :: any", "Opens a PTY with given dimensions.", "any"),
                fn("resize", "pty.resize handle: any, cols: num, rows: num :: num", "Resizes a PTY.", "num"),
                fn("spawn", "pty.spawn cmd: str, cols: num, rows: num :: any", "Spawns a process attached to a PTY.", "any"),
                fn("read", "pty.read handle: any, maxBytes: num :: str", "Reads output from a PTY.", "str"),
                fn("close", "pty.close handle: any :: num", "Closes a PTY handle.", "num")
            }
        },
        {
            "signal", "os/signal", "OS signal handlers, raising, channel notification, ignore, and reset.",
            {
                fn("on", "signal.on name: str, handler :: void", "Registers a callback or lambda for an OS signal.", "void"),
                fn("raise", "signal.raise name: str :: void", "Raises a signal in the current process.", "void"),
                fn("notify", "signal.notify [chan,] name: str :: any", "Routes signal notifications into a channel.", "any"),
                fn("ignore", "signal.ignore name: str :: void", "Suppresses dispatch of the specified signal.", "void"),
                fn("reset", "signal.reset name: str :: void", "Resets a signal handler to default behavior.", "void")
            }
        },
        {
            "thrd", "thrd", "Multithreading, process IDs, mutexes, channels, and atomics.",
            {
                fn("pid", "thrd.pid() :: num", "Returns the current process ID.", "num"),
                fn("ppid", "thrd.ppid() :: num", "Returns the parent process ID.", "num")
            }
        },
        {
            "mtx", "thrd", "Thread mutex synchronization primitives.",
            {
                fn("create", "mtx.create() :: any", "Creates a mutex handle.", "any"),
                fn("lck", "mtx.lck(m) :: void", "Locks a mutex.", "void"),
                fn("unlck", "mtx.unlck(m) :: void", "Unlocks a mutex.", "void"),
                fn("destroy", "mtx.destroy(m) :: void", "Destroys a mutex handle.", "void")
            }
        },
        {
            "chan", "thrd", "Bounded message-passing channels.",
            {
                fn("create", "chan.create(capacity: num): any", "Creates a channel with buffer capacity.", "any"),
                fn("snd", "chan.snd(ch, value) :: void", "Sends a value into the channel.", "void"),
                fn("rcv", "chan.rcv(ch) :: any", "Receives a value from the channel.", "any"),
                fn("cls", "chan.cls(ch) :: void", "Closes the channel.", "void")
            }
        },
        {
            "atmc", "thrd", "Atomic memory operations.",
            {
                fn("store", "atmc.store(ptr, value) :: void", "Atomically stores value.", "void"),
                fn("load", "atmc.load(ptr) :: num", "Atomically loads value.", "num"),
                fn("add", "atmc.add(ptr, delta) :: num", "Atomically adds delta and returns previous value.", "num"),
                fn("sub", "atmc.sub(ptr, delta) :: num", "Atomically subtracts delta and returns previous value.", "num"),
                fn("cas", "atmc.cas(ptr, expected, desired) :: bool", "Atomic compare-and-swap.", "bool")
            }
        },
        {
            "mem", "mem", "Low-level unsafe memory allocation, fill, copy, and reallocation.",
            {
                fn("alloc", "mem.alloc bytes: num :: *byte", "Allocates raw heap memory.", "*byte"),
                fn("set", "mem.set ptr, byteVal: num, count: num :: void", "Fills memory with a byte value.", "void"),
                fn("realloc", "mem.realloc ptr, newBytes: num :: *byte", "Resizes a heap allocation.", "*byte"),
                fn("cp", "mem.cp dst, src, count: num :: void", "Copies count bytes from src to dst.", "void"),
                fn("free", "mem.free ptr :: void", "Frees a heap allocation.", "void")
            }
        },
        {
            "ffi", "ffi", "Dynamic runtime Foreign Function Interface.",
            {
                fn("ld", "ffi.ld libraryPath: str :: any", "Dynamically loads a shared library.", "any"),
                fn("sym", "ffi.sym handle: any, symbolName: str :: any", "Resolves an exported symbol address.", "any"),
                fn("call", "ffi.call fnPtr, ...args :: any", "Invokes a resolved foreign function pointer.", "any"),
                fn("cls", "ffi.cls handle: any :: void", "Closes a dynamically loaded library handle.", "void")
            }
        },
        {
            "Prm", "Prm", "First-class promise combinators (`new Prm res, rej => ...`).",
            {
                fn("all", "Prm.all promises: Prm[] :: Prm", "Resolves when all promises resolve.", "Prm"),
                fn("race", "Prm.race promises: Prm[] :: Prm", "Settles with the first settled promise.", "Prm"),
                fn("allSettled", "Prm.allSettled promises: Prm[] :: Prm", "Resolves once every promise has settled.", "Prm")
            }
        },
        {
            "glb", "glb", "Project-wide shared global object.",
            {}
        }
    };
    return kModules;
}

const std::vector<StdSymbol>& StdLib::builtins() {
    static const std::vector<StdSymbol> kBuiltins = {
        fn("prnt", "prnt expr...", "Prints a value to stdout with newline.", "void"),
        fn("lg", "lg expr...", "Logs a value to stdout with newline.", "void"),
        fn("inf", "inf expr...", "Logs an informational message.", "void"),
        fn("wrn", "wrn expr...", "Logs a warning message.", "void"),
        fn("err", "err expr...", "Logs an error message.", "void"),
        fn("panic", "panic msg: str :: void", "Aborts execution with a panic message and stack trace.", "void"),
        fn("exit", "exit code: num :: void", "Exits the process with status code.", "void"),
        fn("malloc", "malloc bytes: num :: *byte", "Allocates raw bytes (use inside unsafe blocks).", "*byte"),
        fn("free", "free ptr :: void", "Frees raw memory allocated via malloc.", "void"),
        fn("mmap", "mmap path: str, size: num :: any", "Maps a file into memory.", "any"),
        fn("munmap", "munmap handle: any :: num", "Unmaps a memory-mapped file.", "num"),
        fn("len", "len arr :: num", "Returns the length of an array or string.", "num"),
        fn("cap", "cap arr :: num", "Returns the allocated capacity of an array.", "num"),
        fn("pid", "pid() :: num", "Returns the current process ID.", "num"),
        fn("ppid", "ppid() :: num", "Returns the parent process ID.", "num"),
        fn("toStr", "toStr value :: str", "Converts a value to its string representation.", "str"),
        fn("args", "args :: str[]", "Global process command-line arguments.", "str[]"),
        fn("cwd", "cwd :: str", "Returns the current working directory.", "str"),
        fn("setenv", "setenv key: str, value: str :: num", "Sets an environment variable.", "num"),
        fn("plt", "plt :: str", "Returns the platform target triple.", "str"),
        fn("sh", "sh command: str :: str", "Runs a shell command.", "str"),
        fn("nw", "nw :: num", "Current Unix epoch time in milliseconds.", "num"),
        fn("unx", "unx :: num", "Current POSIX epoch time in seconds.", "num"),
        fn("mono", "mono :: num", "High-resolution monotonic timestamp in nanoseconds.", "num"),
        fn("sl", "sl ms: num :: void", "Sleeps for ms milliseconds.", "void"),
        fn("wF", "wF path: str, content: str :: num", "Writes content to a file.", "num"),
        fn("rF", "rF path: str :: str", "Reads a file as a string.", "str"),
        fn("fE", "fE path: str :: bool", "Checks if a file or directory exists.", "bool"),
        fn("appF", "appF path: str, content: str :: num", "Appends content to a file.", "num"),
        fn("cpF", "cpF src: str, dst: str :: num", "Copies a file.", "num"),
        fn("mvF", "mvF oldPath: str, newPath: str :: num", "Moves or renames a file.", "num"),
        fn("rmF", "rmF path: str :: num", "Removes a file or directory.", "num"),
        fn("realP", "realP path: str :: str", "Canonicalizes a filesystem path.", "str"),
        fn("acc", "acc path: str, mode: num :: bool", "Checks access permissions for a path.", "bool"),
        fn("truncF", "truncF path: str, len: num :: num", "Truncates a file to len bytes.", "num"),
        fn("utime", "utime path: str, atime: num, mtime: num :: num", "Sets file timestamps.", "num"),
        fn("chmod", "chmod path: str, mode: num :: num", "Sets file permissions.", "num"),
        fn("stat", "stat path: str :: Stat", "Returns file metadata object.", "Stat"),
        fn("mkD", "mkD dir: str :: num", "Creates a directory.", "num"),
        fn("mkTmp", "mkTmp :: str", "Creates a temporary file.", "str"),
        fn("symL", "symL target: str, linkPath: str :: num", "Creates a symbolic link.", "num"),
        fn("rLink", "rLink linkPath: str :: str", "Reads symbolic link target.", "str"),
        fn("opnDir", "opnDir path: str :: str[]", "Scans directory entries.", "str[]"),
        fn("wtch", "wtch path: str :: any", "Watches a directory for changes.", "any"),
        fn("opn", "opn path: str, flags: num :: num", "Opens a low-level file descriptor.", "num"),
        fn("wAt", "wAt fd: num, data: str, offset: num :: num", "Writes to a descriptor at offset.", "num"),
        fn("rAt", "rAt fd: num, len: num, offset: num :: str", "Reads from a descriptor at offset.", "str"),
        fn("cls", "cls fd: num :: num", "Closes a low-level file descriptor.", "num"),
        fn("rStrm", "rStrm path: str :: str", "Reads a file via stream.", "str"),
        fn("wStrm", "wStrm path: str, data: str :: num", "Writes a file via stream.", "num"),
        fn("wVec", "wVec fd: num, buffers: str[] :: num", "Vectored write.", "num"),
        fn("rVec", "rVec fd: num, count: num :: str[]", "Vectored read.", "str[]"),
        fn("abs", "abs x: num :: num", "Absolute value.", "num"),
        fn("ceil", "ceil x: num :: num", "Ceiling.", "num"),
        fn("floor", "floor x: num :: num", "Floor.", "num"),
        fn("round", "round x: num :: num", "Round to nearest integer.", "num"),
        fn("trunc", "trunc x: num :: num", "Truncate fractional part.", "num"),
        fn("sqrt", "sqrt x: num :: num", "Square root.", "num"),
        fn("pow", "pow base: num, exp: num :: num", "Exponentiation.", "num"),
        fn("max", "max a: num, b: num :: num", "Maximum of two values.", "num"),
        fn("min", "min a: num, b: num :: num", "Minimum of two values.", "num"),
        fn("sin", "sin x: num :: num", "Sine.", "num"),
        fn("cos", "cos x: num :: num", "Cosine.", "num"),
        fn("tan", "tan x: num :: num", "Tangent.", "num"),
        fn("asin", "asin x: num :: num", "Arcsine.", "num"),
        fn("acos", "acos x: num :: num", "Arccosine.", "num"),
        fn("atan", "atan x: num :: num", "Arctangent.", "num"),
        fn("atan2", "atan2 y: num, x: num :: num", "Two-argument arctangent.", "num"),
        fn("log", "log x: num :: num", "Natural logarithm.", "num"),
        fn("exp", "exp x: num :: num", "Exponential e^x.", "num"),
        cst("PI", "PI :: num", "Mathematical constant pi.", "num"),
        cst("E", "E :: num", "Euler's number.", "num")
    };
    return kBuiltins;
}

const std::vector<StdSymbol>& StdLib::attributes() {
    static const std::vector<StdSymbol> kAttrs = {
        attr("inline", "@inline / @inline(always)", "Hints or forces LLVM inlining of a function."),
        attr("noinline", "@noinline", "Prevents LLVM from inlining a function."),
        attr("test", "@test", "Marks a function as a test case."),
        attr("derive", "@derive(Debug, Clone)", "Derives trait/behavior metadata on an obj declaration."),
        attr("custom", "@custom(...args)", "Attaches custom metadata arguments to a declaration."),
        attr("st", "@st", "Marks an async function or block as single-threaded.")
    };
    return kAttrs;
}

const std::vector<StdSymbol>& StdLib::keywords() {
    static const std::vector<StdSymbol> kKeywords = {
        fn("if", "if cond { ... }", "Conditional branch (parentheses and single-statement braces optional)."),
        fn("els", "els { ... } / els if cond { ... }", "Else / else-if branch."),
        fn("wh", "wh cond { ... }", "While loop (single-statement braces optional)."),
        fn("fr", "fr i = 0; i < n; i++ { ... } / fr item of arr / fr k, v in obj", "C-style, value (`of`), or key/index (`in`) loop."),
        fn("in", "fr key[, val] in target", "Iterates keys or indices."),
        fn("of", "fr item[, idx] of target", "Iterates values of an array."),
        fn("brk", "brk", "Breaks out of the enclosing loop."),
        fn("cont", "cont", "Continues to the next loop iteration."),
        fn("sw", "sw value { pattern => body, _ => default }", "Pattern matching switch statement or expression."),
        fn("ret", "ret expr", "Returns a value from the current function (alias for `->`)."),
        fn("try", "try { ... } cth ex { ... } fin { ... }", "Structured exception handling block."),
        fn("cth", "cth ex { ... }", "Catches a thrown exception from `try`."),
        fn("fin", "fin { ... }", "Always executes cleanup after `try`/`cth`."),
        fn("thr", "thr expr", "Throws an exception value."),
        fn("asc", "asc fn { ... }", "Declares an async function on the multi-threaded pool."),
        fn("ascST", "ascST fn { ... }", "Declares a single-threaded async function."),
        fn("awt", "awt promise", "Awaits completion of an async function or `Prm`."),
        fn("spn", "spn workerTask", "Spawns a thread worker."),
        fn("jn", "jn handle", "Joins a spawned worker thread."),
        fn("wrk", "wrk task { ... }", "Declares a worker thread entry function."),
        fn("imp", "imp module / imp Sym1, Sym2 frm path", "Imports a standard library module or exported symbols from a local `.zv` module."),
        fn("frm", "imp Sym frm path", "Specifies the source module path for selective imports."),
        fn("pub", "pub extern \"C\" ...", "Exports C ABI symbols for cdylib builds."),
        fn("obj", "obj Name { field: type, method: => { ... } }", "Declares a structured object type with fields and methods."),
        fn("enum", "enum Name { VariantA, VariantB }", "Declares an enumeration backed by i8 discriminants."),
        fn("typ", "typ Alias = ... / typ expr", "Declares a type alias or inspects a value's runtime type string."),
        fn("type", "type Alias = A & B", "Declares a type alias (supports union `|` and intersection `&`)."),
        fn("let", "let NAME = value / &let x", "Declares a mutable binding (allows mutating `UPPER_CASE`) or mutable borrow (`&let`)."),
        fn("macro", "macro name a, b { ... #a ... }", "Declares a compile-time AST macro with `#param` stringification."),
        fn("extern", "extern \"lib.dll\" sym args :: ret", "Declares external C/FFI function imports or exports."),
        fn("unsafe", "unsafe { ... }", "Enables raw pointer operations (`malloc`, `free`, `*ptr`, `mem.*`)."),
        fn("size", "size Type", "Queries byte layout size of a type."),
        fn("as", "expr as Type", "Explicit type cast (e.g. `3.7 as i32`, `0 as *byte`)."),
        fn("new", "new Type(...) / new Type{...} / new Prm ...", "Instantiates an object type or `Prm` promise."),
        fn("self", "self", "References the current object instance inside a method."),
        fn("and", "a and b", "Logical AND (word form of `&&`)."),
        fn("or", "a or b", "Logical OR (word form of `||`)."),
        fn("not", "not a", "Logical NOT (word form of `!`).")
    };
    return kKeywords;
}

bool StdLib::isStdModule(const std::string& nameOrPath) {
    return findModule(nameOrPath) != nullptr;
}

const StdModule* StdLib::findModule(const std::string& nameOrPath) {
    const std::string key = normalizeModuleKey(nameOrPath);
    for (const auto& mod : modules()) {
        if (mod.name == key || mod.importPath == nameOrPath) {
            return &mod;
        }
    }
    return nullptr;
}

const StdSymbol* StdLib::findMember(const std::string& moduleName, const std::string& memberName) {
    const StdModule* mod = findModule(moduleName);
    if (!mod) return nullptr;
    for (const auto& member : mod->members) {
        if (member.name == memberName) {
            return &member;
        }
    }
    return nullptr;
}

const StdSymbol* StdLib::findBuiltin(const std::string& name) {
    for (const auto& b : builtins()) {
        if (b.name == name) return &b;
    }
    return nullptr;
}

const StdSymbol* StdLib::findKeyword(const std::string& name) {
    for (const auto& k : keywords()) {
        if (k.name == name) return &k;
    }
    return nullptr;
}

const StdSymbol* StdLib::findAttribute(const std::string& name) {
    std::string clean = name;
    if (!clean.empty() && clean[0] == '@') {
        clean.erase(clean.begin());
    }
    for (const auto& a : attributes()) {
        if (a.name == clean) return &a;
    }
    return nullptr;
}
