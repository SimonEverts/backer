#include "file-group-set.h"

#include "core/core.h"
#include "katla/core/posix-file.h"

#include "backer.h"
#include "file-tree.h"

#include <algorithm>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <memory>
#include <openssl/md5.h>

namespace backer {

    namespace {
        bool filesHaveSameContent(const std::shared_ptr<FileSystemEntry>& first,
                                  const std::shared_ptr<FileSystemEntry>& second)
        {
            std::ifstream firstStream(first->absolutePath, std::ios::binary);
            std::ifstream secondStream(second->absolutePath, std::ios::binary);
            if (!firstStream || !secondStream) {
                throw std::runtime_error("Unable to open files for content comparison");
            }

            std::istreambuf_iterator<char> firstIt(firstStream);
            std::istreambuf_iterator<char> secondIt(secondStream);
            std::istreambuf_iterator<char> end;
            return std::equal(firstIt, end, secondIt, end);
        }

        std::string findContentGroupKey(
            const std::map<std::string, std::vector<std::shared_ptr<FileSystemEntry>>>& groups,
            const std::string& baseKey,
            const std::shared_ptr<FileSystemEntry>& file)
        {
            for (const auto& group : groups) {
                if (group.first != baseKey &&
                    group.first.rfind(baseKey + "-collision-", 0) != 0) {
                    continue;
                }
                if (!group.second.empty() && filesHaveSameContent(group.second.front(), file)) {
                    return group.first;
                }
            }
            return {};
        }

        std::string collisionKey(const std::string& baseKey,
                                 const std::map<std::string, std::vector<std::shared_ptr<FileSystemEntry>>>& groups)
        {
            size_t collision = 1;
            while (true) {
                auto key = katla::format("{}-collision-{}", baseKey, collision++);
                if (groups.find(key) == groups.end()) {
                    return key;
                }
            }
        }
    }

    FileGroupSet::FileGroupSet() {
    }

    FileGroupSet FileGroupSet::createFromPath(std::string path, const std::set<std::string>& excludedDirNames) {
        
        katla::printInfo("Indexing files");
        auto rootEntry = std::shared_ptr<FileSystemEntry>(FileTree::create(path, excludedDirNames));

        katla::printInfo("Flatten file list");
        auto flatList = FileTree::flatten(rootEntry);

        FileGroupSet result;
        result.m_fileMap = result.listAndGroupDuplicateFiles(flatList);
        return result;
    }

    std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>> FileGroupSet::listAndGroupDuplicateFiles(const std::vector<std::shared_ptr<backer::FileSystemEntry>>& flattenedList) {

        katla::printInfo("Group files based on name and size");
        std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>> nameSizeGroup;
        for (auto &entry : flattenedList) {

            // Dont process directories at this time
            if (entry->type == FileSystemEntryType::Dir) {
                continue;
            }

            std::string key = katla::format("{}-{}", entry->name, entry->size);

            auto findIt = nameSizeGroup.find(key);
            if (findIt != nameSizeGroup.end()) {
                findIt->second.push_back(entry);
            } else {
                nameSizeGroup[key] = std::vector<std::shared_ptr<FileSystemEntry>>{entry};
            }
        }

        katla::printInfo("Count files");
        auto nrOfFiles = count(nameSizeGroup);

        katla::printInfo("Hash possible duplicate files");

        std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>> groupDuplicateFiles;
        int fileNr = 0;
        for (auto &pair : nameSizeGroup) {
            auto &&fileGroup = pair.second;

            for (auto &file : fileGroup) {
                // katla::print(stdout, "Hash possible duplicates: [{}/{}] {}\r", fileNr, nrOfFiles, file->absolutePath);
                fileNr++;

                if (file->name.empty()) {
                    continue;
                }

//                // TODO: ignore node_modules and .git for now
//                std::size_t found = file.absolutePath.find("node_modules");
//                if (found != std::string::npos) {
//                    continue;
//                }
//                found = file.absolutePath.find(".git");
//                if (found != std::string::npos) {
//                    continue;
//                }
//                //--

                if (fileGroup.size() < 2) {
                    groupDuplicateFiles[pair.first] = fileGroup;
                    continue;
                }

                if (!file->hash.has_value()) {
                    file->hash = Backer::sha256(file->absolutePath);
                }
                
                auto baseKey = katla::format("{}-{}", pair.first, backer::Backer::formatHash(file->hash.value()));
                auto newKey = findContentGroupKey(groupDuplicateFiles, baseKey, file);
                if (newKey.empty()) {
                    if (groupDuplicateFiles.find(baseKey) == groupDuplicateFiles.end()) {
                        newKey = baseKey;
                    } else {
                        newKey = collisionKey(baseKey, groupDuplicateFiles);
                    }
                }
                groupDuplicateFiles[newKey].push_back(file);
            }
        }

        return groupDuplicateFiles;
    }

    // slow version (hash everything)
    std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>>
    FileGroupSet::listAndGroupDuplicates(const std::vector<std::shared_ptr<backer::FileSystemEntry>>& flattenedList) {

        katla::printInfo("Group entries based on name and size");
        std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>> hashGroup;
        for (auto &entry : flattenedList) {

            FileTree::recursiveHash(*entry);

            if (!entry->hash.has_value()) {
                continue;
            }            
            std::string key = backer::Backer::formatHash(entry->hash.value());

            auto findIt = hashGroup.find(key);
            if (findIt != hashGroup.end()) {
                findIt->second.push_back(entry);
            } else {
                hashGroup[key] = std::vector<std::shared_ptr<FileSystemEntry>>{entry};
            }
        }

        return hashGroup;
    }

} // namespace backer