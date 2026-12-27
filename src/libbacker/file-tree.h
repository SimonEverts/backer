/***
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

#ifndef FILE_TREE_H
#define FILE_TREE_H

#include "katla/core/core.h"

#include "file-data.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <filesystem>

namespace backer {
    
class FileTree {
public:
    FileTree();

    // Sub-directories whose name is in excludedDirNames are skipped, and reported on stderr.
    static std::shared_ptr<FileSystemEntry> create(std::string path, const std::set<std::string>& excludedDirNames = {});
    // Tree of the entries in an index, without looking at the files on disk. The result is
    // only as recent as the index, so don't use it to decide what can be removed.
    static std::shared_ptr<FileSystemEntry> createFromIndex(const std::vector<FileSystemEntry>& index);

    static std::vector<std::shared_ptr<backer::FileSystemEntry>> flatten(const std::shared_ptr<FileSystemEntry>& entry);

    static std::unique_ptr<backer::FileSystemEntry> fileSystemEntryFromFile(const std::filesystem::directory_entry& entry, std::string basePath, std::optional<std::weak_ptr<FileSystemEntry>> parent);
    static std::shared_ptr<backer::FileSystemEntry> fileSystemEntryFromDir(const std::filesystem::directory_entry& entry, std::string basePath, std::optional<std::weak_ptr<FileSystemEntry>> parent, const std::set<std::string>& excludedDirNames = {});

    // Reuses the indexed hash of files that did not change since indexing. All other
    // hashes, including those of directories, are left for recursiveHash to calculate.
    static void fillDataFromIndex(FileSystemEntry& entry, const std::vector<FileSystemEntry>& index);
    static void recursiveHash(FileSystemEntry& entry);

    // Fingerprint of a directory, based on the names and contents of all files in it, at
    // any depth. The names and nesting of its sub-directories do not count.
    static std::vector<std::byte> hashDirectory(const FileSystemEntry& entry);

private:
    static void collectFileKeys(const FileSystemEntry& entry, std::vector<std::vector<std::byte>>& keys);
    static void flattenChild(const FileSystemEntry& entry, std::vector<std::shared_ptr<backer::FileSystemEntry>>& list);
    static void fillDataFromIndexRecursive(FileSystemEntry& entry, const std::map<std::string, FileSystemEntry>& index);
};

} // namespace backer

#endif