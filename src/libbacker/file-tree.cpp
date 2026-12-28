#include "file-tree.h"

#include "core/core.h"
#include "katla/core/posix-file.h"

#include "backer.h"

#include <algorithm>
#include <filesystem>
#include <openssl/md5.h>
#include <optional>

namespace backer {

    namespace fs = std::filesystem;

    FileTree::FileTree() {
    }

    std::shared_ptr<FileSystemEntry> FileTree::create(std::string path, const std::set<std::string>& excludedDirNames) {
        if (!fs::is_directory(path)) {
            throw std::runtime_error(katla::format("Not a directory: {}", path));
        }
        return fileSystemEntryFromDir(fs::directory_entry(fs::path(path)), path, {}, excludedDirNames);
    }

    std::vector<std::shared_ptr<backer::FileSystemEntry>> FileTree::flatten(const std::shared_ptr<FileSystemEntry>& entry)
    {
        if(!entry) {
            return {};
        }

        std::vector<std::shared_ptr<FileSystemEntry>> files;
        files.push_back(entry);

        flattenChild(*entry, files);
        return files;
    }

    void FileTree::flattenChild(const FileSystemEntry& entry, std::vector<std::shared_ptr<backer::FileSystemEntry>>& list)
    {
        if (entry.children.has_value()) {
            for(auto& file : entry.children.value()) {
                list.push_back(file);

                if (file->type == FileSystemEntryType::Dir) {
                    flattenChild(*file, list);
                }
            }
        }
    }

    std::unique_ptr<FileSystemEntry> FileTree::fileSystemEntryFromFile(const std::filesystem::directory_entry& entry, std::string basePath, std::optional<std::weak_ptr<FileSystemEntry>> parent)
    {
        if (!entry.is_regular_file()) {
            return {};
        }

        auto fileData = std::make_unique<FileSystemEntry>();
        fileData->name = entry.path().filename().string();
        fileData->relativePath = fs::relative(entry.path(), basePath).string();

        auto absolutePathResult = katla::PosixFile::absolutePath(entry.path().string());
        if (!absolutePathResult) {
            throw std::runtime_error(absolutePathResult.error().message());
        }

        fileData->absolutePath = absolutePathResult.value();
        fileData->size = entry.file_size();
        fileData->modificationTime = entry.last_write_time().time_since_epoch().count();
        fileData->type = FileSystemEntryType::File;

        if (parent.has_value()) {
            fileData->parent = parent.value();
        }

        return fileData;
    }

    std::shared_ptr<FileSystemEntry> FileTree::fileSystemEntryFromDir(const std::filesystem::directory_entry& entry, std::string basePath, std::optional<std::weak_ptr<FileSystemEntry>> parent, const std::set<std::string>& excludedDirNames)
    {
        if (!entry.is_directory()) {
            return {};
        }

        auto dirData = std::make_shared<FileSystemEntry>();
        dirData->type = backer::FileSystemEntryType::Dir;
        dirData->name = entry.path().filename().string();
        dirData->relativePath = fs::relative(entry.path(), basePath).string();

        auto absolutePathResult = katla::PosixFile::absolutePath(entry.path().string());
        if (!absolutePathResult) {
            throw std::runtime_error(absolutePathResult.error().message());
        }

        dirData->absolutePath = absolutePathResult.value();

        if (parent.has_value()) {
            dirData->parent = parent.value();
        }

        fs::directory_iterator dirIter(entry.path());

        dirData->children = std::vector<std::shared_ptr<FileSystemEntry>>();

        size_t dirSize = 0;
        for (auto &entry : dirIter) {
            if (entry.is_symlink() || entry.is_other()) {
                continue;
            }

            if (entry.is_regular_file() ) {
                auto childFileData = fileSystemEntryFromFile(entry, basePath, dirData);
                dirSize += childFileData->size;
                dirData->children->push_back(std::move(childFileData));
            }
            if (entry.is_directory()) {
                if (excludedDirNames.count(entry.path().filename().string())) {
                    katla::printError("Skipped excluded directory: {}", entry.path().string());
                    continue;
                }

                auto childDirData = fileSystemEntryFromDir(entry, basePath, dirData, excludedDirNames);
                if (!childDirData) {
                    continue;
                }

                dirSize += childDirData->size;
                dirData->children->push_back(std::move(childDirData));
            }      
        }

        std::sort(dirData->children->begin(), dirData->children->end(),
                  [](const std::shared_ptr<FileSystemEntry>& lhs,
                     const std::shared_ptr<FileSystemEntry>& rhs) {
                      return lhs->relativePath < rhs->relativePath;
                  });

        dirData->size = dirSize;

        return dirData;
    }

    void FileTree::fillDataFromIndex(FileSystemEntry& entry, const std::vector<FileSystemEntry>& index)
    {
        // convert index to a map using relativePath
        std::map<std::string, FileSystemEntry> indexMap;
        for(const auto& it : index) {
            indexMap[it.relativePath] = it;
        } 

        fillDataFromIndexRecursive(entry, indexMap);
    }

    void FileTree::fillDataFromIndexRecursive(FileSystemEntry& entry, const std::map<std::string, FileSystemEntry>& index)
    {
        if (entry.type == FileSystemEntryType::File) {
            auto findIt = index.find(entry.relativePath);
            if (findIt != index.end() &&
                findIt->second.type == FileSystemEntryType::File &&
                findIt->second.size == entry.size &&
                findIt->second.modificationTime == entry.modificationTime) {
                entry.hash = findIt->second.hash;
            }
            return;
        }

        if (entry.children.has_value()) {
            for(auto& childEntry : entry.children.value()) {
                fillDataFromIndexRecursive(*childEntry, index);
            }
        }
    }

    void FileTree::recursiveHash(FileSystemEntry& entry) {

        if (entry.type == FileSystemEntryType::File) {
            if (!entry.hash) {
                auto sha256 = Backer::sha256(entry.absolutePath);
                entry.hash = std::move(sha256);
            }
            return;
        }

        if (entry.children.has_value()) {
            for (auto& childEntry : entry.children.value()) {
                recursiveHash(*childEntry);
            }
        }

        // also calculate empty hash for empty dirs
        if (!entry.hash.has_value()) {
            entry.hash = hashDirectory(entry);
        }
    }

    std::vector<std::byte> FileTree::hashDirectory(const FileSystemEntry& entry)
    {
        std::vector<std::vector<std::byte>> fileKeys;
        collectFileKeys(entry, fileKeys);

        // Sort, otherwise the names and nesting of directories influence the result
        std::sort(fileKeys.begin(), fileKeys.end());
        return Backer::sha256(fileKeys);
    }

    void FileTree::collectFileKeys(const FileSystemEntry& entry, std::vector<std::vector<std::byte>>& keys)
    {
        if (!entry.children.has_value()) {
            return;
        }

        for (const auto& child : entry.children.value()) {
            if (child->type == FileSystemEntryType::Dir) {
                collectFileKeys(*child, keys);
                continue;
            }

            // If a file is unique based on name and size it doesn't have a hash, use those instead
            auto contentHash = child->hash.has_value() && !child->hash->empty()
                ? child->hash.value()
                : Backer::sha256FromString(katla::format("{}-{}", child->name, child->size));

            // The name ends with a zero byte and the hash has a fixed size, so keys can't be confused
            auto name = reinterpret_cast<const std::byte*>(child->name.c_str());
            std::vector<std::byte> key(name, name + child->name.size() + 1);
            key.insert(key.end(), contentHash.begin(), contentHash.end());
            keys.push_back(std::move(key));
        }
    }

} // namespace backer
