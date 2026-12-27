#include "dir-group-set.h"

#include "core/core.h"
#include "file-data.h"
#include "katla/core/posix-file.h"
#include "katla/core/string-utils.h"

#include "backer.h"
#include "file-tree.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <openssl/md5.h>
#include <set>
#include <unistd.h>

namespace backer {

    namespace {
        bool isTopLevelDir(const std::shared_ptr<FileSystemEntry>& entry)
        {
            if (!entry->parent.has_value()) {
                return false;
            }

            auto parent = entry->parent.value().lock();
            return parent && !parent->parent.has_value();
        }

        bool isAncestorOf(const std::shared_ptr<FileSystemEntry>& ancestor,
                          const std::shared_ptr<FileSystemEntry>& entry)
        {
            auto parent = entry->parent;
            while (parent.has_value()) {
                auto current = parent.value().lock();
                if (!current) {
                    return false;
                }
                if (current == ancestor) {
                    return true;
                }
                parent = current->parent;
            }
            return false;
        }

        bool containsAllFiles(const std::shared_ptr<FileSystemEntry>& candidate,
                              const std::shared_ptr<FileSystemEntry>& keeper)
        {
            std::map<std::string, size_t> keeperHashes;
            for (const auto& entry : FileTree::flatten(keeper)) {
                if (entry->type == FileSystemEntryType::File && entry->hash.has_value()) {
                    keeperHashes[Backer::formatHash(entry->hash.value())]++;
                }
            }

            for (const auto& entry : FileTree::flatten(candidate)) {
                if (entry->type != FileSystemEntryType::File) {
                    continue;
                }
                if (!entry->hash.has_value()) {
                    return false;
                }

                auto hash = Backer::formatHash(entry->hash.value());
                auto findIt = keeperHashes.find(hash);
                if (findIt == keeperHashes.end() || findIt->second == 0) {
                    return false;
                }
                findIt->second--;
            }

            return true;
        }
    }

    DirGroupSet::DirGroupSet() = default;

    DirGroupSet DirGroupSet::createFromPath(std::string path, bool onlyTopDirs) {
        
        katla::printInfo("Indexing files");
        auto rootEntry = FileTree::create(path);

        katla::printInfo("Flatten file list");
        auto flatList = FileTree::flatten(rootEntry);
        
        DirGroupSet result;
        result.m_fileMap = result.listAndGroupDuplicateDirs(flatList, onlyTopDirs);
        return result;
    }

    DirGroupSet DirGroupSet::createFromFlattenedList(const std::vector<std::shared_ptr<backer::FileSystemEntry>>& flattenedList, bool onlyTopDirs) {
        DirGroupSet result;
        result.m_fileMap = result.listAndGroupDuplicateDirs(flattenedList, onlyTopDirs);
        return result;
    }

    std::vector<std::pair<std::weak_ptr<FileSystemEntry>, std::weak_ptr<FileSystemEntry>>>
    DirGroupSet::filterSubsetDirs(const std::vector<std::shared_ptr<backer::FileSystemEntry>>& flattenedList, bool onlyTopDirs)
    {
        // hashes duplicate files
        auto groupDuplicates = listAndGroupDuplicates(flattenedList);

        for(auto& groupIt : groupDuplicates) {
            if (groupIt.second.size() > 1) {
                katla::printInfo("Found {} duplicates:", groupIt.second.size());
                for(auto& dirIt : groupIt.second) {
                    katla::printInfo("- {} {}", dirIt->absolutePath, groupIt.first);
                }
            }
        }

        int total = groupDuplicates.size();
        int c = 0;


        bool isTerminal = isatty(fileno(stdin)) == 1;

        // get all parents from duplicate files as candidate dirs
        std::vector<std::pair<std::weak_ptr<FileSystemEntry>, std::weak_ptr<FileSystemEntry>>> resultList;
        std::set<std::pair<std::string, std::string>> resultPairs;
        for(const auto& groupIt : groupDuplicates) {
            if (groupIt.second.size() <= 1) {
                continue;
            }

            if (isTerminal) {
                katla::print(stdout, "Processing duplicate {}/{} - {:.2f}% \r", c, total, float(c*100.0)/total);
            }
            c++;

            std::map<std::string, std::weak_ptr<FileSystemEntry>> parents;
            for(const auto& dup : groupIt.second) {
                auto parent = dup->parent;
                while (parent.has_value()) {
                    auto parentEntry = parent.value().lock();
                    if (!parentEntry) {
                        break;
                    }
                    parents[parentEntry->relativePath] = parent.value();
                    parent = parentEntry->parent;
                }
            }

            // for (auto& it : parents) {
            //     katla::printInfo("parent: {} {} {}", groupIt.second[0]->relativePath, it.first, it.second.lock()->absolutePath);
            // }

            for(auto& parentItA : parents) {
                auto parentEntryA = parentItA.second.lock();
                if (parentEntryA->type == FileSystemEntryType::File) {
                    continue;
                }

                // // TODO set minimum dir size for now to improve speed
                // if (parentEntryA->size < 1024*1024*1024) {
                //     continue;
                // }

                for(auto& parentItB : parents) {
                    if (parentItB.first == parentItA.first) {
                        continue;
                    }
                    
                    auto parentEntryB = parentItB.second.lock();

                    if (onlyTopDirs && (!isTopLevelDir(parentEntryA) || !isTopLevelDir(parentEntryB))) {
                        continue;
                    }

                    if (isAncestorOf(parentEntryB, parentEntryA)) {
                        continue;
                    }

                    if (parentEntryA->hash == parentEntryB->hash) {
                        continue;
                    }

                    if (containsAllFiles(parentEntryA, parentEntryB)) {
                        auto pair = std::make_pair(parentEntryA->relativePath, parentEntryB->relativePath);
                        if (resultPairs.find(pair) != resultPairs.end()) {
                            continue;
                        }
                        resultPairs.insert(pair);
                        resultList.push_back({parentItA.second, parentItB.second});
                    }
                }
            }

        }

        //
        return resultList;
    }

    std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>>
    DirGroupSet::listAndGroupDuplicateDirs(const std::vector<std::shared_ptr<backer::FileSystemEntry>>& flattenedList, bool onlyTopDirs)
    {
        // hashes duplicate files
        listAndGroupDuplicateFiles(flattenedList);
        
        std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>> groupDirectories;

        katla::printInfo("Hash and group directories");
        for (auto &entry : flattenedList) {

            // Dont process files at this time
            if (entry->type == FileSystemEntryType::File) {
                continue;
            }

            hashDir(*entry);

            std::string key = katla::format("{}-{}", "dir", backer::Backer::formatHash(entry->hash.value()));
            if (groupDirectories.find(key) == groupDirectories.end()) {
                groupDirectories[key] = {};
            }
            groupDirectories[key].push_back(entry);
        }

        if (onlyTopDirs) {
            removeDuplicateEntriesWithDuplicateParent(groupDirectories);
        }

        for(auto& groupIt : groupDirectories) {
            if (groupIt.second.size() > 1) {
                katla::printInfo("Found {} duplicates:", groupIt.second.size());
                for(auto& dirIt : groupIt.second) {
                    katla::printInfo("- {} {}", dirIt->absolutePath, groupIt.first);
                }
            }
        }

        return groupDirectories;
    }

    void DirGroupSet::removeDuplicateEntriesWithDuplicateParent(std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>>& groupDirectories)
    {
        // for(auto& it : groupDirectories) {
        //     katla::printInfo("{}-{}", it.first, it.second.size());
        //     for(auto& x : it.second) {
        //         katla::printInfo(" - {}-{}", x->relativePath, backer::Backer::formatHash(x->hash));
        //     }
        // }

        // Remove subdir's with same parent hash
        // TODO own method
        for(auto& flatIt : groupDirectories) {
            auto& childList = flatIt.second;
            
            // Don't interested if current entry is not a duplicate
            if (childList.size() < 2) {
                continue;
            }

            std::vector<std::shared_ptr<FileSystemEntry>> removeList;
            for(auto& dubIt : childList) {
                if (!dubIt->parent.has_value()) {
                    continue;
                }

                auto parentHash = backer::Backer::formatHash(dubIt->parent->lock()->hash.value());
                auto key = katla::format("dir-{}", parentHash);

                // if parent is not in groupdirs and not a duplicate, skip to next
                auto findIt = groupDirectories.find(key);
                if (findIt == groupDirectories.end() || findIt->second.size() < 2) {
                    continue;
                }

                // katla::printInfo("remove child 1: {}", dubIt->absolutePath);
                removeList.push_back(dubIt);
            }

            for (auto& removeIt : removeList) {
                auto childIt = std::begin(childList);
                while (childIt != std::end(childList)) {
                    auto& parentOpt = (*childIt)->parent;
                    if (!parentOpt.has_value()) {
                        continue;
                    }
                    auto parent = parentOpt.value().lock();

                    auto childHash = backer::Backer::formatHash((*childIt)->hash.value());
                    auto parentHash = backer::Backer::formatHash(parent->hash.value());
                    
                    auto removeHash = backer::Backer::formatHash(removeIt->hash.value());
                    auto removeParentHash = backer::Backer::formatHash(removeIt->parent->lock()->hash.value());

                    // Remove childs with the same parent, but only for that parent
                    if (parentHash == removeParentHash && childHash == removeHash) {
                        // katla::printInfo("remove child 2: {}", (*childIt)->absolutePath);
                        childIt = childList.erase(childIt);
                    } else {
                        ++childIt;
                    }
                }                    
            }
        }
    }

} // namespace backer