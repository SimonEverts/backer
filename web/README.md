# Backer web UI

The web UI compares backup directories using the existing C++ hashing code.
It has no npm packages or frontend build step; Node.js is used only to serve
the static page and forward local API requests to the Backer executable.

Build Backer with CMake, then start the UI from the repository root:

```sh
node web/server.mjs --backer ./build/backer
```

Open the `http://127.0.0.1:8787/` address printed by the server. Enter a
directory containing one subdirectory per backup snapshot, then select a
detected subset pair to inspect its file changes.

The server binds only to loopback. The UI and API are read-only. A strict
subset is determined by file-content hashes, including duplicate-file
multiplicity, with matching hashes verified against file contents. The file
table compares relative paths, so a file moved between paths appears as one
removal and one addition.
