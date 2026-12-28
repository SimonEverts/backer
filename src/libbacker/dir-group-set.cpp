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
        bool isImmediateChildOfRoot(const std::shared_ptr<FileSystemEntry>& entry)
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

        // True when the keeper holds every file of the candidate, at any path, plus at
        // least one more. Without that extra file both directions would match, and both
        // directories would be reported as removable.
        bool isStrictSubset(const std::shared_ptr<FileSystemEntry>& candidate,
                            const std::shared_ptr<FileSystemEntry>& keeper)
        {
            size_t nrOfKeeperFiles = 0;
            size_t nrOfCandidateFiles = 0;
            std::map<std::string, size_t> keeperHashes;
            for (const auto& entry : FileTree::flatten(keeper)) {
                if (entry->type == FileSystemEntryType::File && entry->hash.has_value()) {
                    nrOfKeeperFiles++;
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
                nrOfCandidateFiles++;
            }

            return nrOfCandidateFiles < nrOfKeeperFiles;
        }
    }

    DirGroupSet::DirGroupSet() = default;

    DirGroupSet DirGroupSet::createFromPath(std::string path, bool onlyTopDirs, const std::set<std::string>& excludedDirNames) {
        
        katla::printInfo("Indexing files");
        auto rootEntry = FileTree::create(path, excludedDirNames);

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

                    if (onlyTopDirs &&
                        (!isImmediateChildOfRoot(parentEntryA) || !isImmediateChildOfRoot(parentEntryB))) {
                        continue;
                    }

                    // Never compare a directory with something inside itself
                    if (isAncestorOf(parentEntryB, parentEntryA) || isAncestorOf(parentEntryA, parentEntryB)) {
                        continue;
                    }

                    if (parentEntryA->hash == parentEntryB->hash) {
                        continue;
                    }

                    if (isStrictSubset(parentEntryA, parentEntryB)) {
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
            removeSubdirMatchesWithDuplicateParents(groupDirectories);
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

    void DirGroupSet::removeSubdirMatchesWithDuplicateParents(std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>>& groupDirectories)
    {
        // This mode deliberately suppresses subdirectory matches covered by
        // duplicate parent directories. It is separate from selecting only
        // directories that are immediate children of the scanned root.
        for(auto& flatIt : groupDirectories) {
            auto& childList = flatIt.second;
            
            if (childList.size() < 2) {
                continue;
            }

            std::vector<std::shared_ptr<FileSystemEntry>> removeList;
            for(auto& dubIt : childList) {
                if (!dubIt->parent.has_value()) {
                    continue;
                }

                auto parent = dubIt->parent->lock();
                if (!parent || !parent->hash.has_value()) {
                    continue;
                }

                auto parentHash = backer::Backer::formatHash(parent->hash.value());
                auto key = katla::format("dir-{}", parentHash);

                auto findIt = groupDirectories.find(key);
                if (findIt == groupDirectories.end() || findIt->second.size() < 2) {
                    continue;
                }

                removeList.push_back(dubIt);
            }

            for (auto& removeIt : removeList) {
                auto childIt = std::begin(childList);
                while (childIt != std::end(childList)) {
                    auto& parentOpt = (*childIt)->parent;
                    if (!parentOpt.has_value()) {
                        ++childIt;
                        continue;
                    }
                    auto parent = parentOpt.value().lock();
                    if (!parent || !parent->hash.has_value() ||
                        !(*childIt)->hash.has_value() || !removeIt->hash.has_value()) {
                        ++childIt;
                        continue;
                    }

                    auto childHash = backer::Backer::formatHash((*childIt)->hash.value());
                    auto parentHash = backer::Backer::formatHash(parent->hash.value());
                    
                    auto removeHash = backer::Backer::formatHash(removeIt->hash.value());
                    auto removeParent = removeIt->parent ? removeIt->parent->lock() : std::shared_ptr<FileSystemEntry>{};
                    if (!removeParent || !removeParent->hash.has_value()) {
                        ++childIt;
                        continue;
                    }
                    auto removeParentHash = backer::Backer::formatHash(removeParent->hash.value());

                    if (parentHash == removeParentHash && childHash == removeHash) {
                        childIt = childList.erase(childIt);
                    } else {
                        ++childIt;
                    }
                }                    
            }
        }
    }

} // namespace backer