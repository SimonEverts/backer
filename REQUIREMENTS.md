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

### UT-DIR-01: Hash directories recursively

Directory hashing shall include the hashes of all child entries in a stable
order.

The directory hash shall be derived from the complete directory structure,
not only the directory name.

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

### UT-DIR-03: Top-level-only directory mode

The `GroupDuplicateTopDirTest` requires `onlyTopDirs=true` to produce exactly
6 groups. Only the `dup1`/`dup2` top-level group shall contain two entries;
every other group shall contain one entry.

<!-- ### UT-SUB-01: Find strict subset directories
TODO: does not need to be same relative path as files could have been reorganized

`filterSubsetDirs` shall find directories whose files are all contained in
another directory at the same relative path and with the same content hash.

The source directory shall be a strict subset: it shall not be equal to the
target directory. -->

### UT-SUB-03: Do not return ancestor targets

A directory shall not be reported as a subset of one of its own ancestors.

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

Equal-directory pairs is a supported result. Currently returning both directions.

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

### DS-SUB-03: Equal structures in the two roots

The corresponding directories in `subset-A` and `subset-B` shall be equal:

- `subset-A/dup1` and `subset-B/dup1`
- `subset-A/dup2` and `subset-B/dup2`
- `subset-A/dup1/dup-sub` and `subset-B/dup1/dup-sub`
- `subset-A/dup2/dup-sub` and `subset-B/dup2/dup-sub`
- `subset-A` and `subset-B`

