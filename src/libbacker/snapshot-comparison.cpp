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

#include "snapshot-comparison.h"

#include "backer.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace backer {

namespace fs = std::filesystem;

namespace {

std::string absolutePath(const fs::path& path)
{
    return fs::absolute(path).lexically_normal().generic_string();
}

std::string jsonString(const std::string& value)
{
    static constexpr char hex[] = "0123456789abcdef";
    std::ostringstream result;
    result << '"';

    for (unsigned char character : value) {
        switch (character) {
        case '"':
            result << "\\\"";
            break;
        case '\\':
            result << "\\\\";
            break;
        case '\b':
            result << "\\b";
            break;
        case '\f':
            result << "\\f";
            break;
        case '\n':
            result << "\\n";
            break;
        case '\r':
            result << "\\r";
            break;
        case '\t':
            result << "\\t";
            break;
        default:
            if (character < 0x20) {
                result << "\\u00" << hex[character >> 4] << hex[character & 0x0f];
            } else {
                result << static_cast<char>(character);
            }
            break;
        }
    }

    result << '"';
    return result.str();
}

std::string changeKindName(FileChangeKind kind)
{
    switch (kind) {
    case FileChangeKind::Added:
        return "added";
    case FileChangeKind::Removed:
        return "removed";
    case FileChangeKind::Modified:
        return "modified";
    case FileChangeKind::Unchanged:
        return "unchanged";
    }

    throw std::logic_error("Unknown file change kind");
}

bool filesHaveEqualContent(const SnapshotFile& leftFile, const SnapshotFile& rightFile);

bool contentIsSubset(const Snapshot& candidate, const Snapshot& keeper)
{
    if (candidate.files.size() >= keeper.files.size()) {
        return false;
    }

    std::unordered_map<std::string, std::vector<std::size_t>> keeperHashes;
    for (std::size_t index = 0; index < keeper.files.size(); ++index) {
        keeperHashes[keeper.files[index].hash].push_back(index);
    }

    std::vector<bool> matched(keeper.files.size(), false);
    for (const auto& file : candidate.files) {
        auto found = keeperHashes.find(file.hash);
        if (found == keeperHashes.end()) {
            return false;
        }

        bool hasMatch = false;
        for (auto index : found->second) {
            const auto& keeperFile = keeper.files[index];
            if (!matched[index] && file.size == keeperFile.size &&
                filesHaveEqualContent(file, keeperFile)) {
                matched[index] = true;
                hasMatch = true;
                break;
            }
        }
        if (!hasMatch) {
            return false;
        }
    }

    return true;
}

bool filesHaveEqualContent(const SnapshotFile& leftFile, const SnapshotFile& rightFile)
{
    if (leftFile.size != rightFile.size) {
        return false;
    }
    if (leftFile.absolutePath == rightFile.absolutePath) {
        return true;
    }

    std::ifstream left(leftFile.absolutePath, std::ios::binary);
    std::ifstream right(rightFile.absolutePath, std::ios::binary);
    if (!left || !right) {
        throw std::runtime_error("Unable to open files for content comparison");
    }

    std::array<char, 32768> leftBuffer {};
    std::array<char, 32768> rightBuffer {};
    while (true) {
        left.read(leftBuffer.data(), leftBuffer.size());
        right.read(rightBuffer.data(), rightBuffer.size());
        auto leftCount = left.gcount();
        auto rightCount = right.gcount();
        if (leftCount != rightCount ||
            !std::equal(leftBuffer.begin(), leftBuffer.begin() + leftCount, rightBuffer.begin())) {
            return false;
        }

        if (leftCount < static_cast<std::streamsize>(leftBuffer.size())) {
            if ((left.bad() || (!left.eof() && left.fail())) ||
                (right.bad() || (!right.eof() && right.fail()))) {
                throw std::runtime_error("Unable to read files for content comparison");
            }
            return true;
        }
    }
}

void appendSnapshotJson(std::ostringstream& json, const Snapshot& snapshot)
{
    json << "{\"name\":" << jsonString(snapshot.name)
         << ",\"path\":" << jsonString(snapshot.path)
         << ",\"fileCount\":" << snapshot.files.size() << '}';
}

} // namespace

Snapshot scanSnapshot(const fs::path& path)
{
    auto root = fs::path(absolutePath(path));
    if (!fs::is_directory(root)) {
        throw std::runtime_error("Snapshot path is not a directory: " + root.string());
    }

    Snapshot snapshot;
    snapshot.name = root.filename().string();
    if (snapshot.name.empty()) {
        snapshot.name = root.generic_string();
    }
    snapshot.path = root.generic_string();

    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        std::error_code statusError;
        if (entry.is_symlink(statusError)) {
            if (statusError) {
                throw std::runtime_error("Unable to inspect path: " + entry.path().string());
            }
            continue;
        }
        if (statusError) {
            throw std::runtime_error("Unable to inspect path: " + entry.path().string());
        }

        if (!entry.is_regular_file(statusError)) {
            if (statusError) {
                throw std::runtime_error("Unable to inspect path: " + entry.path().string());
            }
            continue;
        }

        auto size = entry.file_size(statusError);
        if (statusError) {
            throw std::runtime_error("Unable to read file size: " + entry.path().string());
        }

        SnapshotFile file;
        file.relativePath = entry.path().lexically_relative(root).generic_string();
        file.absolutePath = entry.path().generic_string();
        file.size = size;
        file.hash = Backer::formatHash(Backer::sha256(entry.path().string()));
        snapshot.files.push_back(std::move(file));
    }

    std::sort(snapshot.files.begin(), snapshot.files.end(),
              [](const SnapshotFile& left, const SnapshotFile& right) {
                  return left.relativePath < right.relativePath;
              });
    return snapshot;
}

BackupRootScan scanBackupRoot(const fs::path& path)
{
    auto root = fs::path(absolutePath(path));
    if (!fs::is_directory(root)) {
        throw std::runtime_error("Backup root is not a directory: " + root.string());
    }

    BackupRootScan scan;
    scan.rootPath = root.generic_string();

    for (const auto& entry : fs::directory_iterator(root)) {
        std::error_code statusError;
        if (entry.is_symlink(statusError)) {
            if (statusError) {
                throw std::runtime_error("Unable to inspect path: " + entry.path().string());
            }
            continue;
        }
        if (statusError) {
            throw std::runtime_error("Unable to inspect path: " + entry.path().string());
        }

        if (entry.is_directory(statusError)) {
            if (statusError) {
                throw std::runtime_error("Unable to inspect path: " + entry.path().string());
            }
            scan.snapshots.push_back(scanSnapshot(entry.path()));
        } else if (statusError) {
            throw std::runtime_error("Unable to inspect path: " + entry.path().string());
        }
    }

    std::sort(scan.snapshots.begin(), scan.snapshots.end(),
              [](const Snapshot& left, const Snapshot& right) {
                  return left.name < right.name;
              });

    for (std::size_t first = 0; first < scan.snapshots.size(); ++first) {
        for (std::size_t second = first + 1; second < scan.snapshots.size(); ++second) {
            if (contentIsSubset(scan.snapshots[first], scan.snapshots[second])) {
                scan.subsetPairs.emplace_back(first, second);
            } else if (contentIsSubset(scan.snapshots[second], scan.snapshots[first])) {
                scan.subsetPairs.emplace_back(second, first);
            }
        }
    }

    return scan;
}

SnapshotComparison compareSnapshots(const Snapshot& candidate, const Snapshot& keeper)
{
    SnapshotComparison comparison;
    comparison.candidate = candidate;
    comparison.keeper = keeper;
    comparison.candidateIsStrictSubset = contentIsSubset(candidate, keeper);

    std::map<std::string, const SnapshotFile*> candidateFiles;
    std::map<std::string, const SnapshotFile*> keeperFiles;
    for (const auto& file : candidate.files) {
        candidateFiles.emplace(file.relativePath, &file);
    }
    for (const auto& file : keeper.files) {
        keeperFiles.emplace(file.relativePath, &file);
    }

    auto candidateFile = candidateFiles.begin();
    auto keeperFile = keeperFiles.begin();
    while (candidateFile != candidateFiles.end() || keeperFile != keeperFiles.end()) {
        if (keeperFile == keeperFiles.end() ||
            (candidateFile != candidateFiles.end() &&
             candidateFile->first < keeperFile->first)) {
            comparison.changes.push_back({
                candidateFile->first, FileChangeKind::Removed,
                candidateFile->second->size, std::nullopt
            });
            ++comparison.removed;
            ++candidateFile;
        } else if (candidateFile == candidateFiles.end() ||
                   keeperFile->first < candidateFile->first) {
            comparison.changes.push_back({
                keeperFile->first, FileChangeKind::Added,
                std::nullopt, keeperFile->second->size
            });
            ++comparison.added;
            ++keeperFile;
        } else {
            auto kind = candidateFile->second->hash == keeperFile->second->hash
                        && candidateFile->second->size == keeperFile->second->size
                        && filesHaveEqualContent(*candidateFile->second, *keeperFile->second)
                            ? FileChangeKind::Unchanged
                            : FileChangeKind::Modified;
            comparison.changes.push_back({
                candidateFile->first, kind,
                candidateFile->second->size, keeperFile->second->size
            });
            if (kind == FileChangeKind::Unchanged) {
                ++comparison.unchanged;
            } else {
                ++comparison.modified;
            }
            ++candidateFile;
            ++keeperFile;
        }
    }

    return comparison;
}

SnapshotComparison compareSnapshots(const fs::path& candidate, const fs::path& keeper)
{
    return compareSnapshots(scanSnapshot(candidate), scanSnapshot(keeper));
}

std::string toJson(const BackupRootScan& scan)
{
    std::ostringstream json;
    json << "{\"rootPath\":" << jsonString(scan.rootPath) << ",\"snapshots\":[";
    for (std::size_t index = 0; index < scan.snapshots.size(); ++index) {
        if (index != 0) {
            json << ',';
        }
        appendSnapshotJson(json, scan.snapshots[index]);
    }

    json << "],\"subsetPairs\":[";
    for (std::size_t index = 0; index < scan.subsetPairs.size(); ++index) {
        if (index != 0) {
            json << ',';
        }
        const auto& pair = scan.subsetPairs[index];
        json << "{\"candidate\":" << pair.first << ",\"keeper\":" << pair.second << '}';
    }
    json << "]}";
    return json.str();
}

std::string toJson(const SnapshotComparison& comparison)
{
    std::ostringstream json;
    json << "{\"candidate\":";
    appendSnapshotJson(json, comparison.candidate);
    json << ",\"keeper\":";
    appendSnapshotJson(json, comparison.keeper);
    json << ",\"candidateIsStrictSubset\":"
         << (comparison.candidateIsStrictSubset ? "true" : "false")
         << ",\"summary\":{\"added\":" << comparison.added
         << ",\"removed\":" << comparison.removed
         << ",\"modified\":" << comparison.modified
         << ",\"unchanged\":" << comparison.unchanged
         << "},\"changes\":[";

    for (std::size_t index = 0; index < comparison.changes.size(); ++index) {
        if (index != 0) {
            json << ',';
        }
        const auto& change = comparison.changes[index];
        json << "{\"path\":" << jsonString(change.path)
             << ",\"kind\":" << jsonString(changeKindName(change.kind))
             << ",\"candidateSize\":";
        if (change.candidateSize) {
            json << *change.candidateSize;
        } else {
            json << "null";
        }
        json << ",\"keeperSize\":";
        if (change.keeperSize) {
            json << *change.keeperSize;
        } else {
            json << "null";
        }
        json << '}';
    }

    json << "]}";
    return json.str();
}

} // namespace backer
