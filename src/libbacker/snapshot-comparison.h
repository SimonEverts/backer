/*
 * Copyright 2019 The Katla Authors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef SNAPSHOT_COMPARISON_H
#define SNAPSHOT_COMPARISON_H

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace backer {

struct SnapshotFile {
    std::string relativePath;
    std::string absolutePath;
    std::uint64_t size { 0 };
    std::string hash;
};

struct Snapshot {
    std::string name;
    std::string path;
    std::vector<SnapshotFile> files;
};

enum class FileChangeKind {
    Added,
    Removed,
    Modified,
    Unchanged
};

struct FileChange {
    std::string path;
    FileChangeKind kind { FileChangeKind::Unchanged };
    std::optional<std::uint64_t> candidateSize;
    std::optional<std::uint64_t> keeperSize;
};

struct SnapshotComparison {
    Snapshot candidate;
    Snapshot keeper;
    bool candidateIsStrictSubset { false };
    std::size_t added { 0 };
    std::size_t removed { 0 };
    std::size_t modified { 0 };
    std::size_t unchanged { 0 };
    std::vector<FileChange> changes;
};

struct BackupRootScan {
    std::string rootPath;
    std::vector<Snapshot> snapshots;
    std::vector<std::pair<std::size_t, std::size_t>> subsetPairs;
};

Snapshot scanSnapshot(const std::filesystem::path& path);
BackupRootScan scanBackupRoot(const std::filesystem::path& path);
SnapshotComparison compareSnapshots(const Snapshot& candidate, const Snapshot& keeper);
SnapshotComparison compareSnapshots(const std::filesystem::path& candidate,
                                     const std::filesystem::path& keeper);

std::string toJson(const BackupRootScan& scan);
std::string toJson(const SnapshotComparison& comparison);

} // namespace backer

#endif
