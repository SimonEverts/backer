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

#ifndef FILE_INDEX_DATABASE_H
#define FILE_INDEX_DATABASE_H

#include "katla/core/core.h"
#include "katla/sqlite/sqlite-database.h"

#include "file-data.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <set>

namespace backer {

class FileIndexDatabase {
public:
    FileIndexDatabase();

    static FileIndexDatabase create(std::string indexDatabasePath, std::string indexSource, const std::set<std::string>& excludedDirNames = {});
    static FileIndexDatabase open(std::string path, bool logOpening = true);

    std::vector<FileSystemEntry> getFileIndex();

private:
    void createSqliteDatabase(std::string path);
    void openSqliteDatabase(std::string path, bool logOpening);
    void fillDatabase(std::string path, const std::set<std::string>& excludedDirNames);

    katla::SqliteDatabase m_database;
};

} // namespace backer

#endif