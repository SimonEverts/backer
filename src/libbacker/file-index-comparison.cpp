#include "file-index-comparison.h"

#include <map>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <sys/stat.h>

namespace backer {
namespace {

using FileMap = std::map<std::string, const FileSystemEntry*>;
using ContentKey = std::pair<std::uint64_t, std::vector<std::byte>>;

std::string normalizePath(std::string path)
{
    for (auto& character : path) {
        if (character == '\\') {
            character = '/';
        }
    }
    return path;
}

FileMap filesByPath(const std::vector<FileSystemEntry>& entries)
{
    FileMap files;
    for (const auto& entry : entries) {
        if (entry.type != FileSystemEntryType::File) {
            continue;
        }
        if (!entry.hash.has_value() || entry.hash->empty()) {
            throw std::runtime_error("File index entry has no content hash: " + entry.relativePath);
        }
        if (!files.emplace(normalizePath(entry.relativePath), &entry).second) {
            throw std::runtime_error("File index contains duplicate normalized path: " + entry.relativePath);
        }
    }
    return files;
}

std::string changeKindName(IndexedFileChangeKind kind)
{
    switch (kind) {
    case IndexedFileChangeKind::Added:
        return "added";
    case IndexedFileChangeKind::Removed:
        return "removed";
    case IndexedFileChangeKind::Modified:
        return "modified";
    case IndexedFileChangeKind::Unchanged:
        return "unchanged";
    }
    throw std::logic_error("Unknown indexed file change kind");
}

std::string jsonString(const std::string& value)
{
    static constexpr char hex[] = "0123456789abcdef";
    std::ostringstream result;
    result << '"';
    for (unsigned char character : value) {
        switch (character) {
        case '"': result << "\\\""; break;
        case '\\': result << "\\\\"; break;
        case '\b': result << "\\b"; break;
        case '\f': result << "\\f"; break;
        case '\n': result << "\\n"; break;
        case '\r': result << "\\r"; break;
        case '\t': result << "\\t"; break;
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

template <typename Number>
void appendNumber(std::ostringstream& json, const std::optional<Number>& number)
{
    if (number.has_value()) {
        json << number.value();
    } else {
        json << "null";
    }
}

} // namespace

FileIndexComparison compareFileIndexes(const std::vector<FileSystemEntry>& candidate,
                                       const std::vector<FileSystemEntry>& keeper)
{
    const auto candidateFiles = filesByPath(candidate);
    const auto keeperFiles = filesByPath(keeper);

    FileIndexComparison comparison;
    comparison.candidateFileCount = candidateFiles.size();
    comparison.keeperFileCount = keeperFiles.size();

    std::map<ContentKey, std::size_t> keeperContents;
    for (const auto& file : keeperFiles) {
        keeperContents[{file.second->size, file.second->hash.value()}]++;
    }

    comparison.candidateIsStrictContentSubset =
        candidateFiles.size() < keeperFiles.size();
    for (const auto& file : candidateFiles) {
        const ContentKey content{file.second->size, file.second->hash.value()};
        auto found = keeperContents.find(content);
        if (found == keeperContents.end() || found->second == 0) {
            comparison.candidateIsStrictContentSubset = false;
            break;
        }
        --found->second;
    }

    auto candidateFile = candidateFiles.begin();
    auto keeperFile = keeperFiles.begin();
    while (candidateFile != candidateFiles.end() || keeperFile != keeperFiles.end()) {
        if (keeperFile == keeperFiles.end() ||
            (candidateFile != candidateFiles.end() &&
             candidateFile->first < keeperFile->first)) {
            comparison.changes.push_back({
                candidateFile->first, IndexedFileChangeKind::Removed,
                candidateFile->second->size, std::nullopt
            });
            ++comparison.removed;
            ++candidateFile;
        } else if (candidateFile == candidateFiles.end() ||
                   keeperFile->first < candidateFile->first) {
            comparison.changes.push_back({
                keeperFile->first, IndexedFileChangeKind::Added,
                std::nullopt, keeperFile->second->size
            });
            ++comparison.added;
            ++keeperFile;
        } else {
            const auto unchanged = candidateFile->second->size == keeperFile->second->size &&
                                   candidateFile->second->hash == keeperFile->second->hash;
            const auto kind = unchanged ? IndexedFileChangeKind::Unchanged
                                        : IndexedFileChangeKind::Modified;
            comparison.changes.push_back({
                candidateFile->first, kind,
                candidateFile->second->size, keeperFile->second->size
            });
            if (unchanged) {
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

std::optional<std::int64_t> fileIndexTime(const std::string& indexPath)
{
    // C++17 can't portably convert std::filesystem::file_time_type to Unix time
    struct stat status {};
    if (stat(indexPath.c_str(), &status) != 0) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(status.st_mtime);
}

std::string toJson(const FileIndexComparison& comparison)
{
    std::ostringstream json;
    json << "{\"candidateIndexTime\":";
    appendNumber(json, comparison.candidateIndexTime);
    json << ",\"keeperIndexTime\":";
    appendNumber(json, comparison.keeperIndexTime);
    json << ",\"candidateFileCount\":" << comparison.candidateFileCount
         << ",\"keeperFileCount\":" << comparison.keeperFileCount
         << ",\"candidateIsStrictContentSubset\":"
         << (comparison.candidateIsStrictContentSubset ? "true" : "false")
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
        appendNumber(json, change.candidateSize);
        json << ",\"keeperSize\":";
        appendNumber(json, change.keeperSize);
        json << '}';
    }
    json << "]}";
    return json.str();
}

} // namespace backer
