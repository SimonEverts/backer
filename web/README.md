# Backer web UI

The web UI compares existing SQLite file indexes using Backer's C++ index
comparison code. It does not recursively scan backup directories or read source
files while comparing. Node.js serves the static page and forwards local API
requests to the Backer executable; there are no npm packages or frontend build
steps.

Build Backer with CMake, then start the UI from the repository root:

```sh
node web/server.mjs --backer ./build/out/backer
```

Open the `http://127.0.0.1:8787/` address printed by the server. Enter two
directories that already contain `file-index.db.sqlite` files. Create those
indexes first with `backer create-file-index <directory>`. Index creation
scans and hashes the source tree; subsequent comparisons use the saved sizes
and hashes only.

The UI reports changes by relative path, so moved files appear as removals and
additions. It also checks whether the candidate's file-content multiset is a
strict subset of the keeper's, independent of relative path. This makes it
possible to compare indexes from different directory trees or computers.

The result is only as recent as the indexes: changes made after an index was
written are not noticed, and empty files and symbolic links are not in the
index. The UI shows when each index file was last written, which can be later
than its creation if the file was copied. Recreate the indexes and check the
files before deleting a backup.

The server binds only to loopback. The UI and API are read-only.
