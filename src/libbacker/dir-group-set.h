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

#ifndef DIR_GROUP_SET_H
#define DIR_GROUP_SET_H

#include "katla/core/core.h"

#include "file-group-set.h"
#include "file-data.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <set>

namespace backer {

class DirGroupSet : public FileGroupSet {
public:
    DirGroupSet();

    static DirGroupSet createFromPath(std::string path, bool onlyTopDirs, const std::set<std::string>& excludedDirNames = {});
    static DirGroupSet createFromFlattenedList(const std::vector<std::shared_ptr<backer::FileSystemEntry>>& flattenedList, bool onlyTopDirs);  

    std::vector<std::pair<std::weak_ptr<FileSystemEntry>, std::weak_ptr<FileSystemEntry>>>
    filterSubsetDirs(const std::vector<std::shared_ptr<backer::FileSystemEntry>>& flattenedList, bool onlyTopDirs);

    // Groups with at least two directories, largest directories first
    std::vector<std::vector<std::shared_ptr<FileSystemEntry>>> duplicateGroups() const;

private:
    std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>>
    listAndGroupDuplicateDirs(const std::vector<std::shared_ptr<backer::FileSystemEntry>>& flattenedList, bool onlyTopDirs);

    // Suppress a group of duplicate subdirectories when it follows from their
    // parent directories being duplicates of each other.
    void removeSubdirMatchesWithDuplicateParents(std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>>& groupedDirectories);
};

} // namespace backer

#endif