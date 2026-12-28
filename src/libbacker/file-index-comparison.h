#ifndef FILE_INDEX_COMPARISON_H
#define FILE_INDEX_COMPARISON_H

#include "file-data.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace backer {

enum class IndexedFileChangeKind {
    Added,
    Removed,
    Modified,
    Unchanged
};

struct IndexedFileChange {
    std::string path;
    IndexedFileChangeKind kind { IndexedFileChangeKind::Unchanged };
    std::optional<std::uint64_t> candidateSize;
    std::optional<std::uint64_t> keeperSize;
};

struct FileIndexComparison {
    bool candidateIsStrictContentSubset { false };
    // When the index files were last written, in seconds since the Unix epoch
    std::optional<std::int64_t> candidateIndexTime;
    std::optional<std::int64_t> keeperIndexTime;
    std::size_t candidateFileCount { 0 };
    std::size_t keeperFileCount { 0 };
    std::size_t added { 0 };
    std::size_t removed { 0 };
    std::size_t modified { 0 };
    std::size_t unchanged { 0 };
    std::vector<IndexedFileChange> changes;
};

FileIndexComparison compareFileIndexes(const std::vector<FileSystemEntry>& candidate,
                                       const std::vector<FileSystemEntry>& keeper);
// Last write time of an index file in seconds since the Unix epoch, empty if it can't be read
std::optional<std::int64_t> fileIndexTime(const std::string& indexPath);
std::string toJson(const FileIndexComparison& comparison);

} // namespace backer

#endif
