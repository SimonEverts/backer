# Backer Requirements

This document records requirements derived from:

1. The existing GoogleTest unit tests.
2. The files under `tests/test-sets`.
3. The prior discussion about building/running the tests, the fmt failure,
   and the subset-directory behavior.

It is intentionally descriptive. Where a test, fixture, and current
implementation disagree, the disagreement is recorded as an open conflict
rather than silently choosing one side.

## 1. Test and build requirements

### TEST-01: > 90% coverage using google test

## 2. Requirements derived from the existing unit tests

### UT-HASH-01: Equal files have equal hashes

`Backer::sha256` shall return the same hash for files with identical content.

The `DuplicateFileTest` requires `duplicate-test/dup1` and
`duplicate-test/dup2` to have equal hashes.

### UT-HASH-02: Different files have different hashes

`Backer::sha256` shall return different hashes for files with different
content.

The `NotDuplicateFileTest` requires `duplicate-test/diff1` and
`duplicate-test/diff2` to have different hashes.

### UT-HASH-03: Hash collisions shall not produce false duplicates

If two files have equal hashes but different content, the backup sorter shall
not classify them as duplicates.

Hash collisions are not expected in normal operation, but the behavior shall
be testable by injecting or simulating equal hashes for distinct content.
This requirement is important for old-backup sorting because a false duplicate
can cause a backup to be discarded or treated as a subset incorrectly.

### UT-FILE-01: Group files by name and size before hashing

`FileGroupSet` shall first group files by filename and file size.

Only files with the same filename and size shall be candidates for content
hash comparison.

This method is not used for comparing directory hierarchies.

### UT-FILE-02: Hash candidate files and group equal content

Candidate files shall be hashed. Files with the same name, size, and content
hash shall be placed in the same duplicate group.

The `GroupPotentialDuplicateFileTest` requires exactly three groups:

- `diff1-6`: one file.
- `diff2-6`: one file.
- `dup-4-<sha256>`: two files.

### UT-SCAN-01: Scan every directory by default

A scan shall include all sub-directories, including `.git` and `node_modules`,
because a backup may hold data there that exists nowhere else.

### UT-SCAN-02: Exclude directories only on request

Directories shall only be skipped when their exact name is given with
`--exclude`, at any depth. Every skipped directory shall be reported on stderr.

### UT-INDEX-01: Do not trust outdated index entries

The hash of a file in the index shall only be reused when both the size and the
modification time of the file are unchanged. Directory hashes shall always be
recalculated, so added and removed files are noticed.

### UT-INDEX-02: Refuse an index without modification times

Reading an index that does not contain modification times shall fail with a
message to recreate it.

### UT-DIR-01: Hash directories recursively

The directory hash shall be derived from the names and contents of all files in
the directory, at any depth.

The names and nesting of sub-directories shall not influence the hash, neither
directly nor through the order of the entries. Whether two directories match shall not depend
on whether an index is used.

### UT-DIR-02: Group directories by hash

`DirGroupSet` shall group directories by their computed directory hash.

The `GroupPotentialDuplicateDirTest` requires exactly four groups:

- One current/root directory group.
- One group for `diff1`.
- One group for `diff2`.
- One group containing `dup1` and `dup2`.
<!-- TODO: - One empty-directory group. -->

The test also requires the duplicate directory group to contain exactly two
entries.

A directory shall not be reported as a duplicate of its own sub-directory, which
has the same hash when it contains all the files. Only the outermost directory
shall be kept in that case.

### UT-DIR-03: Top-level-only directory mode

The `GroupDuplicateTopDirTest` requires `onlyTopDirs=true` to produce exactly
6 groups. One contains `dup1` and `dup2`, and one contains `diff1/diff-sub` and
the `dup-sub` directories. Every other group shall contain one entry.

A group of duplicate directories shall only be hidden when it follows from their
parent directories being duplicates of each other, at any depth. A group with
another copy elsewhere shall be shown completely. The result shall not depend on
the order in which directories are processed.

### UT-SUB-01: Find strict subset directories

`filterSubsetDirs` shall find directories whose files are all contained in
another directory at the same relative path and with the same content hash.

The source directory shall be a strict subset: it shall not be equal to the
target directory.

The source and target directory names need not be the same. A relative path is
relative to the source or target directory, so two backup roots can be compared
even when their root names differ.

But also when files with the same content are present, but at a different relative path, then it's still considered a subset.

### UT-SUB-02: Report subset direction

For each subset pair returned by `filterSubsetDirs`, the first entry shall be
the candidate backup and the second entry shall be the keeper backup.

The candidate shall be the directory that is contained by the keeper. The
keeper shall be the directory that contains the candidate's files. This
direction is required so the sorter can identify an old backup that may be
removed while preserving a newer or more complete backup.

### UT-SUB-03: Do not return ancestor or descendant targets

A directory shall not be reported as a subset of one of its own ancestors or
descendants.

This prevents a nested directory from being paired with a parent directory
that merely contains it, and a directory from being marked as removable in
favour of a directory inside it.

### UT-SUB-04: Top-level-only subset mode

When `filterSubsetDirs` is called with `onlyTopDirs=true`, nested directories shall not be returned as subset candidates or targets in
this mode. This lets the sorter compare complete backup roots without also
reporting nested directories inside those roots. The complete nested directories are still checked, not only the direct children of the root dirs.

### UT-SUB-05: Equal directories are not strict subsets

Two equal directories shall not be returned as strict subset pairs.

Equal directories are duplicate backups and shall be handled by duplicate
directory grouping. A strict subset result is only valid when the candidate
contains fewer files than the keeper.

Directories that contain the same files in a different layout are not strict
subsets either, but duplicates when the file names are the same as well. Returning them would report both directions, marking both
backups as removable.

This requirement conflicts with the current `DS-DIR-02` note that equal
directory pairs are supported by subset filtering. The conflict is recorded
because the existing implementation currently returns both directions for
equal directories. For backup sorting, duplicate grouping and strict-subset
grouping should remain separate outcomes.

## 3. Requirements derived from the test dataset

### DS-DUP-01: `duplicate-test`

The fixture shall provide:

- Two files with identical content (`dup1`, `dup2`).
- Two files with different content (`diff1`, `diff2`).

This fixture supports the equal-hash and different-hash requirements.

### DS-FILE-01: `group-potential-duplicate-files`

The fixture shall provide:

- `src1/diff1` and `src2/diff2`, which have the same size but different
  content.
- `src1/dup` and `src2/dup`, which have the same name, size, and content.
- `src1/same` and `src2/same`, which have the same name and size but
  different content.

This fixture supports name/size grouping followed by content hashing.

### DS-DIR-01: `group-potential-duplicate-dirs`

The fixture shall provide:

- `diff1` and `diff2`, whose directory structures differ.
- `dup1` and `dup2`, whose directory structures and file contents are
  identical.
- A root directory whose hash represents all child directories.

The fixture currently contains no empty directory. Therefore it cannot
provide the empty-directory group asserted by `GroupPotentialDuplicateDirTest`
unless an empty directory is added through a non-Git placeholder mechanism.
TODO: create the dataset on the fly instead of checking it into git.

### DS-DIR-02: `equal dir pair`

Equal-directory pairs are supported by duplicate directory grouping.
They shall not be returned as strict subset pairs.

### DS-TOP-01: `duplicate-top-dirs`

The fixture shall provide four top-level directories:

- `diff1`
- `diff2`
- `dup1`
- `dup2`

`dup1` and `dup2` shall be identical. The other top-level directories shall
not be duplicates.

The fixture also contains nested directories and files to verify top-level-only grouping
behavior.

### DS-SUB-01: `subset-dirs` roots

The current fixture has two independent roots:

- `subset-A`
- `subset-B`

Both roots contain the same directory structure and content.

### DS-SUB-02: `subset-different-paths`

The fixture shall provide:

- `candidate/file.txt`
- `keeper/nested/file.txt`
- `keeper/extra.txt`

Both `file.txt` files shall have identical content, and `extra.txt` shall only
be present in the keeper. The fixture supports subset
comparison when the matching files occur at different relative paths.

### DS-SUB-03: Equal structures in the two roots

The corresponding directories in `subset-A` and `subset-B` shall be equal:

- `subset-A/dup1` and `subset-B/dup1`
- `subset-A/dup2` and `subset-B/dup2`
- `subset-A/dup1/dup-sub` and `subset-B/dup1/dup-sub`
- `subset-A/dup2/dup-sub` and `subset-B/dup2/dup-sub`
- `subset-A` and `subset-B`

