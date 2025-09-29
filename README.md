# HTTP Server (Winsock, non-blocking, select)

**Status:** Work in Progress (WIP)

A simple HTTP/1.1 server implemented in C++ on Windows using Winsock2.  
The server is non-blocking and multiplexed with `select()`, serves static files from a local folder, and supports several HTTP methods.

## Features

- **Non-blocking I/O** with `select()` over up to 60 sockets.
- **Timeouts:** idle connections are closed after 120 seconds.
- **Static file serving** from `./wwwroot`.
- **Language variants** via `?lang=en|he|fr` (e.g. `/index.html?lang=he` → `wwwroot/index_he.html`, with fallback to `index.html`).
- **Supported methods:**
  - `OPTIONS` — returns allowed methods.
  - `GET` / `HEAD` — serves files (language variant logic as above).
  - `POST` — creates a new resource (409 if already exists).
  - `PUT` — appends to an existing resource (creates if needed by path).
  - `DELETE` — deletes a resource.
  - `TRACE` — echoes the full request exactly as received.

## Build (Windows)

**Visual Studio**
1. Create a new Console C++ project.
2. Add your source file(s) (the file that contains `main`) to the project.
3. Ensure you link against `Ws2_32.lib` (Project → Properties → Linker → Input).
4. Define `_WINSOCK_DEPRECATED_NO_WARNINGS` and `_CRT_SECURE_NO_WARNINGS` if you want to suppress deprecation warnings.

## Run
The server listens on TCP port 27015.
.\server.exe

You should see:
Wait for clients


## Usage Examples (curl)
**GET / HEAD (with language variant)**
curl -i http://127.0.0.1:27015/              # serves ./wwwroot/index_en.html (via resolver) or ./wwwroot/index.html (fallback)
curl -i "http://127.0.0.1:27015/index.html?lang=he"   # serves ./wwwroot/index_he.html
curl -I "http://127.0.0.1:27015/about.html?lang=fr"   # HEAD only, no body

**POST (create resource)**
Creates a file at the resolved language path (409 if exists).
curl -i -X POST "http://127.0.0.1:27015/note.txt?lang=en" \
  --data "Hello from POST"

**PUT (append to resource)**
Appends the request body to the path (default path is /file.txt if /).
curl -i -X PUT "http://127.0.0.1:27015/log.txt" \
  --data "Appended line"

**DELETE (remove resource)**
curl -i -X DELETE "http://127.0.0.1:27015/log.txt"

**TRACE (echo request)**
curl -i -X TRACE "http://127.0.0.1:27015/trace"

**OPTIONS (allowed methods)**
curl -i -X OPTIONS "http://127.0.0.1:27015/"

## Behavior & Notes

Root directory: ./wwwroot. The server rejects path traversal attempts (..) with 400 Bad Request.

Language resolution: /path.ext?lang=he → /path_he.ext. If that variant doesn’t exist, the server falls back to /path.ext.

Content-Type: currently set to text/html in GET; helper enums for content types exist but can be expanded to detect by extension.

Non-pipelined: one request at a time per connection is processed.

Idle cleanup: sockets inactive for >120s are closed.
