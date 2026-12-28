#include "katla/core/core.h"
#include "katla/core/posix-file.h"
#include "katla/core/string-utils.h"

#include "libbacker/backer.h"
#include "libbacker/dir-group-set.h"
#include "libbacker/file-data.h"
#include "libbacker/file-tree.h"
#include "libbacker/file-group-set.h"
#include "libbacker/file-index-database.h"
#include "libbacker/file-index-comparison.h"

#include "cxxopts.hpp"

#include <openssl/md5.h>

#include <vector>
#include <string>
#include <map>
#include <set>
#include <filesystem>

#include <cstdio>
#include <cstdint>
#include <cstddef>
#include <iostream>

#include <exception>

namespace {
    void printDuplicateDirectoryGroups(
        const std::map<std::string, std::vector<std::shared_ptr<backer::FileSystemEntry>>>& groups)
    {
        std::map<long long, std::vector<std::vector<std::shared_ptr<backer::FileSystemEntry>>>> sortedGroups;
        for (const auto& group : groups) {
            if (group.second.size() < 2) {
                continue;
            }

            auto size = group.second.front()->size;
            sortedGroups[size].push_back(group.second);
        }

        katla::printInfo("Duplicates:");
        for (const auto& sizeGroup : sortedGroups) {
            for (const auto& group : sizeGroup.second) {
                katla::printInfo("-");
                for (const auto& entry : group) {
                    katla::printInfo("  {:<20} {} {:<20}",
                                     katla::string::humanFileSize(entry->size),
                                     entry->relativePath,
                                     entry->hash.has_value()
                                         ? backer::Backer::formatHash(entry->hash.value())
                                         : "");
                }
            }
        }
    }
}

int main(int argc, char* argv[])
{
    try {
        cxxopts::Options options("Backer", R"(Backup toolkit

Commands:
  list
      List duplicate files in the current directory.
  find-duplicate-dirs [path]
      Find duplicate directories under path (default: .).
  create-file-index [path]
      Create path/file-index.db.sqlite (default path: .).
  list-file-index [path]
      List entries in path/file-index.db.sqlite (default path: .).
  compare-file-index <path1> <path2>
      Compare the file indexes in both paths.
  find-duplicate-dirs-from-index [path]
      Find duplicate directories using path/file-index.db.sqlite (default path: .).
  find-duplicates-from-index [path]
      Find subset directories using path/file-index.db.sqlite (default path: .).
  compare-file-index-json --candidate <directory> --keeper <directory>
      Compare the file indexes in both directories and print the result as JSON.

For commands that accept [path], --source <path> can be used instead.
Use --output <file> to select an output file where supported.
Use --help to show this help.)");

        options.add_options()
                ("h,help", "Print help")
                ("s,source", "Source directory or file-index directory", cxxopts::value<std::string>())
                ("c,command", "Command to run (see command list above)", cxxopts::value<std::string>())
                ("o,output", "Output file path", cxxopts::value<std::string>())
                ("candidate", "Candidate file-index directory", cxxopts::value<std::string>())
                ("keeper", "Keeper file-index directory", cxxopts::value<std::string>())
                ("t,top-level", "Group only top-level directories (default: true)",
                 cxxopts::value<bool>()->default_value("true"))
                ("exclude", "Name of a directory to skip when scanning, at any depth (repeat, or separate with commas)",
                 cxxopts::value<std::vector<std::string>>())
                ("a,args", "Positional arguments for the command", cxxopts::value<std::vector<std::string>>());
        options.parse_positional({"command", "args"});

        auto optionsResult = options.parse(argc, argv);

        if (optionsResult.count("help")) {
            katla::print(stdout, options.help());
            return EXIT_SUCCESS;
        }

        auto command = optionsResult["command"].as<std::string>();

        std::set<std::string> excludedDirNames;
        if (optionsResult.count("exclude")) {
            for (auto name : optionsResult["exclude"].as<std::vector<std::string>>()) {
                while (name.size() > 1 && name.back() == '/') {
                    name.pop_back();
                }
                if (name.empty() || name.find('/') != std::string::npos) {
                    katla::printError("--exclude takes a directory name, not a path: '{}'", name);
                    return EXIT_FAILURE;
                }
                excludedDirNames.insert(name);
            }
        }

        if (command == "compare-file-index-json") {
            if (!optionsResult.count("candidate") || !optionsResult.count("keeper")) {
                katla::print(stderr, "compare-file-index-json requires --candidate <directory> and --keeper <directory>.\n");
                return EXIT_FAILURE;
            }

            try {
                const auto candidatePath = std::filesystem::path(
                    optionsResult["candidate"].as<std::string>()) / "file-index.db.sqlite";
                const auto keeperPath = std::filesystem::path(
                    optionsResult["keeper"].as<std::string>()) / "file-index.db.sqlite";
                std::error_code statusError;
                if (!std::filesystem::is_regular_file(candidatePath, statusError) || statusError) {
                    throw std::runtime_error("Candidate file index does not exist: " + candidatePath.string());
                }
                if (!std::filesystem::is_regular_file(keeperPath, statusError) || statusError) {
                    throw std::runtime_error("Keeper file index does not exist: " + keeperPath.string());
                }

                auto candidateIndex = backer::FileIndexDatabase::open(candidatePath.string(), false);
                auto keeperIndex = backer::FileIndexDatabase::open(keeperPath.string(), false);
                auto comparison = backer::compareFileIndexes(
                    candidateIndex.getFileIndex(), keeperIndex.getFileIndex());
                comparison.candidateIndexTime = backer::fileIndexTime(candidatePath.string());
                comparison.keeperIndexTime = backer::fileIndexTime(keeperPath.string());
                std::cout << backer::toJson(comparison) << '\n';
                return EXIT_SUCCESS;
            } catch (const std::runtime_error& ex) {
                katla::printError(ex.what());
                return EXIT_FAILURE;
            }
        }

        backer::FileGroupSet fileGroupSet;

        if (command == "list") {
            std::string path = ".";
            if (optionsResult.count("args")) {
                auto arguments = optionsResult["args"].as<std::vector<std::string>>();
                if (arguments.size()) {
                    path = arguments.front();
                }
            }

            fileGroupSet = backer::FileGroupSet::createFromPath(".", excludedDirNames);
            auto fileMap = fileGroupSet.fileMap();
            for (auto &pair : fileMap) {
                for (auto &file : pair.second) {
                    katla::printInfo("{}", file->absolutePath);
                }
            }

            return EXIT_SUCCESS;
        }

        if (command == "find-duplicate-dirs") {
            std::string path = ".";
            if (optionsResult.count("args")) {
                auto arguments = optionsResult["args"].as<std::vector<std::string>>();
                if (!arguments.empty()) {
                    path = arguments.front();
                }
            }
            if (optionsResult.count("source")) {
                path = optionsResult["source"].as<std::string>();
            }

            auto onlyTopDirs = optionsResult["top-level"].as<bool>();
            auto dirGroup = backer::DirGroupSet::createFromPath(path, onlyTopDirs, excludedDirNames);
            printDuplicateDirectoryGroups(dirGroup.fileMap());
            return EXIT_SUCCESS;
        }

        if (command == "create-file-index") {
            std::string path = ".";
            if (optionsResult.count("args")) {
                auto arguments = optionsResult["args"].as<std::vector<std::string>>();
                if (arguments.size()) {
                    path = arguments.front();
                }
            }
            if (optionsResult.count("source")) {
                path = optionsResult["source"].as<std::string>();
            }

            auto fileIndexPath = katla::format("{}/file-index.db.sqlite", path);
            if (optionsResult.count("output")) {
                fileIndexPath = optionsResult["output"].as<std::string>();
            }

            if (std::filesystem::exists(fileIndexPath)) {
                std::filesystem::remove(fileIndexPath);
            }

            auto fileIndex = backer::FileIndexDatabase::create(fileIndexPath, path, excludedDirNames);

            return EXIT_SUCCESS;
        }

        if (command == "list-file-index") {
            try {
                std::string path = ".";
                if (optionsResult.count("args")) {
                    auto arguments = optionsResult["args"].as<std::vector<std::string>>();
                    if (arguments.size()) {
                        path = arguments.front();
                    }
                }
                if (optionsResult.count("source")) {
                    path = optionsResult["source"].as<std::string>();
                }

                auto fileIndexPath = katla::format("{}/file-index.db.sqlite", path);

                auto fileIndex = backer::FileIndexDatabase::open(fileIndexPath);
                auto fileList = fileIndex.getFileIndex();

                for (auto &it : fileList) {
                    katla::printInfo("{:<20} {}", backer::Backer::formatHash(it.hash.value()), it.relativePath);
                }

            } catch (std::runtime_error ex) {
                katla::printError(ex.what());
            }
        }

        if (command == "compare-file-index") {
            try {
                std::string path1 = ".";
                std::string path2 = ".";
                if (optionsResult.count("args") >= 2) {
                    auto arguments = optionsResult["args"].as<std::vector<std::string>>();
                    if (arguments.size()) {
                        path1 = arguments[0];
                        path2 = arguments[1];
                    }
                }

                auto fileIndexPath1 = katla::format("{}/file-index.db.sqlite", path1);
                auto fileIndexPath2 = katla::format("{}/file-index.db.sqlite", path2);

                auto fileIndex1 = backer::FileIndexDatabase::open(fileIndexPath1);
                auto fileIndex2 = backer::FileIndexDatabase::open(fileIndexPath2);
                const auto comparison = backer::compareFileIndexes(
                    fileIndex1.getFileIndex(), fileIndex2.getFileIndex());

                katla::printInfo("Different:");
                for (const auto& change : comparison.changes) {
                    if (change.kind == backer::IndexedFileChangeKind::Modified) {
                        katla::printInfo("  {} ({} -> {})",
                                         change.path,
                                         change.candidateSize.value(),
                                         change.keeperSize.value());
                    }
                }

                katla::printInfo("\nOnly in 1:");
                for (const auto& change : comparison.changes) {
                    if (change.kind == backer::IndexedFileChangeKind::Removed) {
                        katla::printInfo("  {}", change.path);
                    }
                }

                katla::printInfo("\nOnly in 2:");
                for (const auto& change : comparison.changes) {
                    if (change.kind == backer::IndexedFileChangeKind::Added) {
                        katla::printInfo("  {}", change.path);
                    }
                }
                katla::printInfo("\nCandidate content is{} a strict subset of keeper content.",
                                 comparison.candidateIsStrictContentSubset ? "" : " not");

            } catch (std::runtime_error ex) {
                katla::printError(ex.what());
            }
        }


        if (command == "find-duplicate-dirs-from-index") {
            try {
                std::string path = ".";
                if (optionsResult.count("args")) {
                    auto arguments = optionsResult["args"].as<std::vector<std::string>>();
                    if (arguments.size()) {
                        path = arguments.front();
                    }
                }
                if (optionsResult.count("source")) {
                    path = optionsResult["source"].as<std::string>();
                }

                std::optional<std::string> outPath;
                if (optionsResult.count("output")) {
                    outPath = optionsResult["output"].as<std::string>();
                }

                auto fileIndexPath = katla::format("{}/file-index.db.sqlite", path);

                auto fileIndex = backer::FileIndexDatabase::open(fileIndexPath);
                auto fileList = fileIndex.getFileIndex();

                auto fileTree = backer::FileTree::create(path, excludedDirNames);
                backer::FileTree::fillDataFromIndex(*fileTree, fileList);
                backer::FileTree::recursiveHash(*fileTree);

                auto flatList = backer::FileTree::flatten(fileTree);

                auto onlyTopDirs = optionsResult["top-level"].as<bool>();
                auto dirGroup = backer::DirGroupSet::createFromFlattenedList(flatList, onlyTopDirs);
                auto dupList = dirGroup.fileMap();

                if (!outPath.has_value()) {
                    printDuplicateDirectoryGroups(dupList);
                } else {
                    // outPath
                }

                // std::function<void(backer::FileSystemEntry&)> printRecursiveTree;
                // printRecursiveTree = [&printRecursiveTree](backer::FileSystemEntry& entry) {
                //     katla::printInfo("{:<20} {}", entry.hash.has_value() ? backer::Backer::formatHash(entry.hash.value()) : "", entry.relativePath);
                //     if(entry.type == backer::FileSystemEntryType::Dir) {
                //         for(auto& it : entry.children.value()) {
                //             printRecursiveTree(*it);
                //         }
                //     }
                // };

                // printRecursiveTree(*fileTree);

            } catch (std::runtime_error ex) {
                katla::printError(ex.what());
            }
        }

        if (command == "find-duplicates-from-index") {
            try {
                std::string path = ".";
                if (optionsResult.count("args")) {
                    auto arguments = optionsResult["args"].as<std::vector<std::string>>();
                    if (arguments.size()) {
                        path = arguments.front();
                    }
                }
                if (optionsResult.count("source")) {
                    path = optionsResult["source"].as<std::string>();
                }

                std::optional<std::string> outPath;
                if (optionsResult.count("output")) {
                    outPath = optionsResult["output"].as<std::string>();
                }

                auto fileIndexPath = katla::format("{}/file-index.db.sqlite", path);

                auto fileIndex = backer::FileIndexDatabase::open(fileIndexPath);
                auto fileList = fileIndex.getFileIndex();

                auto fileTree = backer::FileTree::create(path, excludedDirNames);
                backer::FileTree::fillDataFromIndex(*fileTree, fileList);
                backer::FileTree::recursiveHash(*fileTree);

                auto flatList = backer::FileTree::flatten(fileTree);
            
                auto dirGroupSet = backer::DirGroupSet();
                auto pairs = dirGroupSet.filterSubsetDirs(flatList, false);

                std::map<std::string, std::pair<std::weak_ptr<backer::FileSystemEntry>, std::map<std::string, std::weak_ptr<backer::FileSystemEntry>>>> ordering;
                for(auto& it : pairs) {
                    auto relPathA = it.first.lock()->relativePath;
                    auto findAIt = ordering.find(relPathA);
                    if (findAIt == ordering.end()) {
                        ordering[relPathA] = {it.first, {}};
                    }

                    auto relPathB = it.second.lock()->relativePath;
                    ordering[relPathA].second[relPathB] = it.second;
                }

                std::vector<std::string> orderingKeys;
                for(auto& it : ordering) {
                    orderingKeys.push_back(it.first);
                }

                std::sort(orderingKeys.begin(), orderingKeys.end(), [&ordering](const auto& a, const auto& b) {
                    const auto entryA = ordering[a].first.lock();
                    const auto entryB = ordering[b].first.lock();
                    return (entryA->size < entryB->size);
                });

                std::vector<std::string> output;
                for(auto it : orderingKeys) {
                    auto entryA = ordering[it].first.lock();
                    output.push_back(katla::format("[{}] {}:", katla::string::humanFileSize(entryA->size), entryA->relativePath));
                    for(auto& itB : ordering[it].second) {
                        output.push_back(katla::format(" - {}", itB.first));
                    }
                }

                if (!outPath.has_value()) {
                    for (auto& it : output) {
                        katla::printInfo("{}", it);
                    }
                } else {
                    backer::Backer::writeToFile(outPath.value(), output);
                }

                katla::printInfo("done!");

            } catch (std::runtime_error ex) {
                katla::printError(ex.what());
            }
        }

    } catch (const std::runtime_error& ex) {
        katla::printError("Exception caught: {}", ex.what());
    }
}
