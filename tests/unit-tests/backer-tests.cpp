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

#include "gtest/gtest.h"

#include <gsl/span>

#include "katla/core/core.h"
#include "libbacker/backer.h"
#include "libbacker/file-tree.h"
#include "libbacker/snapshot-comparison.h"

#include <set>
#include <filesystem>
#include <fstream>
#include <variant>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace backer {

    std::set<std::pair<std::string, std::string>>
    subsetPairPaths(const std::vector<std::pair<std::weak_ptr<FileSystemEntry>, std::weak_ptr<FileSystemEntry>>>& pairs)
    {
        std::set<std::pair<std::string, std::string>> result;
        for (const auto& pair : pairs) {
            auto candidate = pair.first.lock();
            auto keeper = pair.second.lock();
            if (candidate && keeper) {
                result.insert({candidate->relativePath, keeper->relativePath});
            }
        }
        return result;
    }

/*
- duplicate file test
- different file test
- group potential file test
- group potential dir test
- only toplevel dir test
- toplevel with only duplicates
- subset dir
- top subset dir
- hash collision
*/
    TEST(BackerTests, DuplicateFileTest) {
        auto hash1 = Backer::sha256(katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/duplicate-test/dup1"));
        auto hash2 = Backer::sha256(katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/duplicate-test/dup2"));

        ASSERT_TRUE(hash1 == hash2) << "Hashes not the same!";
    }

    TEST(BackerTests, NotDuplicateFileTest) {
        auto hash1 = Backer::sha256(katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/duplicate-test/diff1"));
        auto hash2 = Backer::sha256(katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/duplicate-test/diff2"));

        ASSERT_TRUE(hash1 != hash2) << "Hashes the same!";
    }

    class TemporaryDirectory {
    public:
        TemporaryDirectory()
        {
            static std::uint64_t nextId = 0;
            m_path = std::filesystem::temp_directory_path() /
                     katla::format("backer-test-{}-{}", std::chrono::steady_clock::now().time_since_epoch().count(),
                                   nextId++);
            std::filesystem::create_directories(m_path);
        }

        ~TemporaryDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(m_path, error);
        }

        std::filesystem::path path() const
        {
            return m_path;
        }

    private:
        std::filesystem::path m_path;
    };

    void writeFile(const std::filesystem::path& path, const std::string& contents)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary);
        ASSERT_TRUE(file.good());
        file << contents;
        ASSERT_TRUE(file.good());
    }

    TEST(SnapshotComparisonTests, FindsStrictSubsetAndAddedFiles)
    {
        TemporaryDirectory temp;
        auto candidate = temp.path() / "backup-A";
        auto keeper = temp.path() / "backup-B";
        writeFile(candidate / "shared.txt", "same content");
        writeFile(keeper / "shared.txt", "same content");
        writeFile(keeper / "new.txt", "keeper only");

        auto scan = scanBackupRoot(temp.path());
        ASSERT_EQ(scan.snapshots.size(), 2u);
        ASSERT_EQ(scan.subsetPairs.size(), 1u);
        EXPECT_EQ(scan.snapshots[scan.subsetPairs[0].first].name, "backup-A");
        EXPECT_EQ(scan.snapshots[scan.subsetPairs[0].second].name, "backup-B");

        auto comparison = compareSnapshots(candidate, keeper);
        EXPECT_TRUE(comparison.candidateIsStrictSubset);
        EXPECT_EQ(comparison.added, 1u);
        EXPECT_EQ(comparison.removed, 0u);
        EXPECT_EQ(comparison.unchanged, 1u);
    }

    TEST(SnapshotComparisonTests, ReportsRemovedAddedAndModifiedPaths)
    {
        TemporaryDirectory temp;
        auto candidate = temp.path() / "candidate";
        auto keeper = temp.path() / "keeper";
        writeFile(candidate / "changed.txt", "old content");
        writeFile(candidate / "removed.txt", "removed content");
        writeFile(keeper / "changed.txt", "new content");
        writeFile(keeper / "added.txt", "added content");

        auto comparison = compareSnapshots(candidate, keeper);
        EXPECT_FALSE(comparison.candidateIsStrictSubset);
        EXPECT_EQ(comparison.added, 1u);
        EXPECT_EQ(comparison.removed, 1u);
        EXPECT_EQ(comparison.modified, 1u);
        EXPECT_EQ(comparison.unchanged, 0u);
    }

    TEST(SnapshotComparisonTests, ContentAtDifferentPathsStillCountsAsSubset)
    {
        TemporaryDirectory temp;
        auto candidate = temp.path() / "candidate";
        auto keeper = temp.path() / "keeper";
        writeFile(candidate / "old-name.txt", "same content");
        writeFile(keeper / "new-name.txt", "same content");
        writeFile(keeper / "extra.txt", "extra content");

        auto comparison = compareSnapshots(candidate, keeper);
        EXPECT_TRUE(comparison.candidateIsStrictSubset);
        EXPECT_EQ(comparison.added, 2u);
        EXPECT_EQ(comparison.removed, 1u);
    }

    TEST(SnapshotComparisonTests, EqualSnapshotsAreNotStrictSubsets)
    {
        TemporaryDirectory temp;
        auto candidate = temp.path() / "candidate";
        auto keeper = temp.path() / "keeper";
        writeFile(candidate / "same.txt", "same content");
        writeFile(keeper / "same.txt", "same content");

        auto comparison = compareSnapshots(candidate, keeper);
        EXPECT_FALSE(comparison.candidateIsStrictSubset);
        EXPECT_EQ(comparison.unchanged, 1u);
    }

    TEST(SnapshotComparisonTests, EqualHashesDoNotHideDifferentFileContents)
    {
        TemporaryDirectory temp;
        auto candidatePath = temp.path() / "candidate.txt";
        auto keeperPath = temp.path() / "keeper.txt";
        auto extraPath = temp.path() / "extra.txt";
        writeFile(candidatePath, "abc");
        writeFile(keeperPath, "xyz");
        writeFile(extraPath, "extra");

        Snapshot candidate;
        candidate.name = "candidate";
        candidate.path = (temp.path() / "candidate").string();
        candidate.files.push_back({"same.txt", candidatePath.string(), 3, "forced-collision"});

        Snapshot keeper;
        keeper.name = "keeper";
        keeper.path = (temp.path() / "keeper").string();
        keeper.files.push_back({"same.txt", keeperPath.string(), 3, "forced-collision"});
        keeper.files.push_back({"extra.txt", extraPath.string(), 5, "different"});

        auto comparison = compareSnapshots(candidate, keeper);
        EXPECT_FALSE(comparison.candidateIsStrictSubset);
        EXPECT_EQ(comparison.modified, 1u);
    }

    TEST(BackerTests, GroupPotentialDuplicateFileTest) {
        auto fileGroupSet = FileGroupSet::createFromPath((katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/group-potential-duplicate-files")));
        auto fileMap = fileGroupSet.fileMap();

        // for(auto& it : fileMap) {
        //     katla::printInfo("{}-{}", it.first, it.second.size());
        // }

        ASSERT_TRUE(fileMap.size() == 5) << "Expected 5 groups";
        ASSERT_TRUE(fileMap["diff1-6"].size() == 1);
        ASSERT_TRUE(fileMap["diff2-6"].size() == 1);
        ASSERT_TRUE(fileMap["dup-4-94DD9502B0AE09B64CD5A874E165EA17F002F71A3E6C88E9BA9F3A48ADFCF443"].size() == 2);

        int sameGroups = 0;
        for (const auto& group : fileMap) {
            if (group.first.rfind("same-6-", 0) == 0) {
                EXPECT_EQ(group.second.size(), 1);
                sameGroups++;
            }
        }
        EXPECT_EQ(sameGroups, 2);
    }

    TEST(BackerTests, HashCollisionDoesNotCreateFalseDuplicateGroupTest) {
        auto path = katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/group-potential-duplicate-files");
        auto rootEntry = FileTree::create(path);
        auto flatList = FileTree::flatten(rootEntry);

        std::vector<std::byte> collisionHash(32, std::byte{0x42});
        for (const auto& entry : flatList) {
            if (entry->name == "same") {
                entry->hash = collisionHash;
            }
        }

        FileGroupSet fileGroupSet;
        auto fileMap = fileGroupSet.listAndGroupDuplicateFiles(flatList);

        int sameGroups = 0;
        for (const auto& group : fileMap) {
            if (group.first.rfind("same-6-", 0) == 0) {
                EXPECT_EQ(group.second.size(), 1);
                sameGroups++;
            }
        }
        EXPECT_EQ(sameGroups, 2);
    }

    TEST(BackerTests, DirectoryHashIsStableAcrossChildOrderTest) {
        auto fileA = std::make_shared<FileSystemEntry>();
        fileA->name = "a";
        fileA->relativePath = "a";
        fileA->size = 1;

        auto fileB = std::make_shared<FileSystemEntry>();
        fileB->name = "b";
        fileB->relativePath = "b";
        fileB->size = 1;

        FileSystemEntry firstDir;
        firstDir.children = std::vector<std::shared_ptr<FileSystemEntry>>{fileA, fileB};

        FileSystemEntry secondDir;
        secondDir.children = std::vector<std::shared_ptr<FileSystemEntry>>{fileB, fileA};

        BaseGroupSet groupSet;
        groupSet.hashDir(firstDir);
        groupSet.hashDir(secondDir);

        EXPECT_EQ(firstDir.hash, secondDir.hash);
    }

    TEST(BackerTests, GroupPotentialDuplicateDirTest) {
        auto fileGroupSet = DirGroupSet::createFromPath((katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/group-potential-duplicate-dirs")), false);
        auto fileMap = fileGroupSet.fileMap();

        // for(auto& it : fileMap) {
        //     katla::printInfo("{}-{}", it.first, it.second.size());
        //     for(auto& x : it.second) {
        //         katla::printInfo(" - {}-{}", x->relativePath, backer::Backer::formatHash(x->hash.value()));
        //     }
        // }

        ASSERT_TRUE(fileMap.size() == 4) << "Expected 4 groups";

        // current
        ASSERT_TRUE(fileMap["dir-AA8A6830280994B8B29C78DB5F16F2417AF3AD05D85CE9712E6D7DAF3E74C3F0"].size() == 1);

        // diff 1 & 2
        ASSERT_TRUE(fileMap["dir-027D4AECC67114E5C298B36A445C1EE0DB0C9807B3223807A30E55A6172AA9B4"].size() == 1);
        ASSERT_TRUE(fileMap["dir-72ABD979B90E1D41ED223F4290F2EBF378DE3B369AC36520AF47DE955D0001FA"].size() == 1);

        // dup
        ASSERT_TRUE(fileMap["dir-6CF5EC50A829E050A6C996D426C6E5FC909794B517B5F588FBE7346447789D94"].size() == 2);

        // empty
        // TODO: generate dir as it is not stored in git repository
        // ASSERT_TRUE(fileMap["dir-E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855"].size() == 1);
    }

    TEST(BackerTests, GroupDuplicateTopDirTest) {
        auto fileGroupSet = DirGroupSet::createFromPath((katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/duplicate-top-dirs")), true);
        auto fileMap = fileGroupSet.fileMap();

        // for(auto& it : fileMap) {
        //     katla::printInfo("{}-{}", it.first, it.second.size());
        //     for(auto& x : it.second) {
        //         katla::printInfo(" - {}-{}", x->relativePath, backer::Backer::formatHash(x->hash.value()));
        //     }
        // }

        // Don't include the dup1/2/dup-sub dirs as they are not top level dirs
        ASSERT_TRUE(fileMap.size() == 6) << katla::format("Expected 6 groups instead of {}", fileMap.size());

        auto duplicateGroup = fileMap.find("dir-DC9AA83DDDF9368E758275ECFCC6839DD5AB0DC8471F14360CAF89FA542F3827");
        ASSERT_NE(duplicateGroup, fileMap.end()) << "Duplicate dir not found!";
        EXPECT_EQ(duplicateGroup->second.size(), 2);

        for (const auto& group : fileMap) {
            if (group.first != duplicateGroup->first) {
                EXPECT_EQ(group.second.size(), 1) << "Found false positive duplicate";
            }
        }
    }

    TEST(BackerTests, FilterSubsetDirTest) {
        auto path = katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/subset-dirs");

        katla::printInfo("Indexing files");
        auto rootEntry = FileTree::create(path);
        auto flatList = FileTree::flatten(rootEntry);
        
        auto dirGroupSet = DirGroupSet();
        auto pairs = dirGroupSet.filterSubsetDirs(flatList, false);

        auto pairPaths = subsetPairPaths(pairs);
        EXPECT_TRUE(pairPaths.count({"subset-A/dup1/dup-sub", "subset-B/dup1"}));
        EXPECT_TRUE(pairPaths.count({"subset-B/dup1/dup-sub", "subset-A/dup1"}));

        EXPECT_FALSE(pairPaths.count({"subset-A/dup1/dup-sub", "subset-A/dup1"}));
        EXPECT_FALSE(pairPaths.count({"subset-A/dup1", "subset-B/dup1"}));
        EXPECT_FALSE(pairPaths.count({"subset-B/dup1", "subset-A/dup1"}));

        for (const auto& pair : pairs) {
            auto candidate = pair.first.lock();
            auto keeper = pair.second.lock();
            ASSERT_TRUE(candidate);
            ASSERT_TRUE(keeper);
            EXPECT_FALSE(candidate->hash == keeper->hash)
                << candidate->relativePath << " and " << keeper->relativePath << " are equal";
        }
    }

    TEST(BackerTests, FilterSubsetBackupRootTest) {
        auto path = katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/backup-root-subset");

        auto rootEntry = FileTree::create(path);
        auto flatList = FileTree::flatten(rootEntry);

        auto dirGroupSet = DirGroupSet();
        auto pairs = dirGroupSet.filterSubsetDirs(flatList, false);

        auto pairPaths = subsetPairPaths(pairs);
        EXPECT_TRUE(pairPaths.count({"backup-A", "backup-B"}));
        EXPECT_FALSE(pairPaths.count({"backup-B", "backup-A"}));
        EXPECT_FALSE(pairPaths.count({"backup-A/docs", "backup-A"}));
    }

    TEST(BackerTests, FilterSubsetTopLevelOnlyTest) {
        auto path = katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/backup-root-subset");
        auto rootEntry = FileTree::create(path);
        auto flatList = FileTree::flatten(rootEntry);

        DirGroupSet dirGroupSet;
        auto pairs = dirGroupSet.filterSubsetDirs(flatList, true);
        auto pairPaths = subsetPairPaths(pairs);

        ASSERT_EQ(pairPaths.size(), 1);
        EXPECT_TRUE(pairPaths.count({"backup-A", "backup-B"}));
    }

    TEST(BackerTests, FilterSubsetDifferentRelativePathsTest) {
        auto path = katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/subset-different-paths");
        auto rootEntry = FileTree::create(path);
        auto flatList = FileTree::flatten(rootEntry);

        DirGroupSet dirGroupSet;
        auto pairs = dirGroupSet.filterSubsetDirs(flatList, false);
        auto pairPaths = subsetPairPaths(pairs);

        EXPECT_TRUE(pairPaths.count({"candidate", "keeper"}));
    }

    outcome::result<std::string> createTemporaryDir() {
        std::string dirTemplate = "/tmp/katla-test-XXXXXX";
        if (mkdtemp(dirTemplate.data()) == NULL) {
            return std::make_error_code(static_cast<std::errc>(errno));
        }
        return dirTemplate;
    }

    TEST(BackerTests, DirectoryChildrenAreSortedRegardlessOfCreationOrderTest) {
        namespace fs = std::filesystem;

        auto temporaryDirResult = createTemporaryDir();
        ASSERT_TRUE(temporaryDirResult);
        fs::path temporaryDir = temporaryDirResult.value();
        fs::path firstDir = temporaryDir / "first";
        fs::path secondDir = temporaryDir / "second";
        fs::create_directories(firstDir);
        fs::create_directories(secondDir);

        for (const auto& name : {"gamma", "beta", "alpha"}) {
            std::ofstream(firstDir / name) << name;
        }
        for (const auto& name : {"alpha", "beta", "gamma"}) {
            std::ofstream(secondDir / name) << name;
        }

        auto firstTree = FileTree::create(firstDir.string());
        auto secondTree = FileTree::create(secondDir.string());
        std::vector<std::string> firstOrder;
        std::vector<std::string> secondOrder;
        for (const auto& child : firstTree->children.value()) {
            firstOrder.push_back(child->name);
        }
        for (const auto& child : secondTree->children.value()) {
            secondOrder.push_back(child->name);
        }

        fs::remove_all(temporaryDir);

        EXPECT_EQ(firstOrder, (std::vector<std::string>{"alpha", "beta", "gamma"}));
        EXPECT_EQ(secondOrder, firstOrder);
    }

    TEST(BackerTests, CreateFileTreeFromIndexDoesNotRequireSourceDirectoryTest) {
        std::vector<FileSystemEntry> index;

        FileSystemEntry alphaFile;
        alphaFile.name = "alpha.txt";
        alphaFile.relativePath = "alpha/alpha.txt";
        alphaFile.size = 5;
        alphaFile.type = FileSystemEntryType::File;
        index.push_back(alphaFile);

        FileSystemEntry betaFile;
        betaFile.name = "beta.txt";
        betaFile.relativePath = "beta/beta.txt";
        betaFile.size = 5;
        betaFile.type = FileSystemEntryType::File;
        index.push_back(betaFile);

        FileSystemEntry alphaDir;
        alphaDir.name = "alpha";
        alphaDir.relativePath = "alpha";
        alphaDir.size = 5;
        alphaDir.type = FileSystemEntryType::Dir;
        index.push_back(alphaDir);

        const auto root = FileTree::createFromIndex(index);
        ASSERT_TRUE(root->children.has_value());
        ASSERT_EQ(root->children->size(), 2);

        EXPECT_EQ(root->children->at(0)->relativePath, "alpha");
        EXPECT_EQ(root->children->at(1)->relativePath, "beta");
        ASSERT_EQ(root->children->at(0)->children->size(), 1);
        EXPECT_EQ(root->children->at(0)->children->at(0)->relativePath, "alpha/alpha.txt");
        EXPECT_TRUE(root->children->at(0)->children->at(0)->parent.has_value());
    }
}

