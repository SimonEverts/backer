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
#include "libbacker/file-index-database.h"
#include "libbacker/file-tree.h"

#include <set>
#include <filesystem>
#include <fstream>
#include <variant>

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

    // Creates the given files (relative path -> content) in a temporary directory
    // and returns the subset pairs that are found in it.
    std::set<std::pair<std::string, std::string>>
    findSubsetPairs(const std::map<std::string, std::string>& files, bool onlyTopDirs)
    {
        namespace fs = std::filesystem;

        fs::path temporaryDir = createTemporaryDir().value();
        for (const auto& file : files) {
            auto path = temporaryDir / file.first;
            fs::create_directories(path.parent_path());
            std::ofstream(path) << file.second;
        }

        auto flatList = FileTree::flatten(FileTree::create(temporaryDir.string()));
        DirGroupSet dirGroupSet;
        auto pairPaths = subsetPairPaths(dirGroupSet.filterSubsetDirs(flatList, onlyTopDirs));

        fs::remove_all(temporaryDir);
        return pairPaths;
    }

    TEST(BackerTests, SameFilesInDifferentLayoutAreNotSubsetsTest) {
        auto pairPaths = findSubsetPairs({
            {"backup-A/photos/one", "first"},
            {"backup-A/two", "second"},
            {"backup-B/one", "first"},
            {"backup-B/docs/two", "second"},
        }, true);

        // Reporting both directions would mark both backups as removable
        EXPECT_FALSE(pairPaths.count({"backup-A", "backup-B"}));
        EXPECT_FALSE(pairPaths.count({"backup-B", "backup-A"}));
    }

    TEST(BackerTests, DirectoryIsNotSubsetOfItsOwnDescendantTest) {
        auto pairPaths = findSubsetPairs({
            {"backup-A/child/file", "content"},
            {"backup-B/file", "content"},
        }, false);

        EXPECT_FALSE(pairPaths.count({"backup-A", "backup-A/child"}));
        EXPECT_FALSE(pairPaths.count({"backup-A/child", "backup-A"}));
    }

    TEST(BackerTests, ExtraCopyInCandidateIsNotSubsetTest) {
        auto pairPaths = findSubsetPairs({
            {"backup-A/file", "content"},
            {"backup-A/copy", "content"},
            {"backup-B/file", "content"},
            {"backup-B/other-1", "other 1"},
            {"backup-B/other-2", "other 2"},
        }, true);

        EXPECT_TRUE(pairPaths.empty());
    }

    TEST(BackerTests, UniqueFilesInGitDirPreventSubsetTest) {
        auto pairPaths = findSubsetPairs({
            {"backup-A/file", "content"},
            {"backup-A/.git/objects/unique", "only in A"},
            {"backup-B/file", "content"},
            {"backup-B/extra", "only in B"},
        }, true);

        EXPECT_TRUE(pairPaths.empty());
    }

    TEST(BackerTests, AllDirectoriesAreScannedByDefaultTest) {
        namespace fs = std::filesystem;

        fs::path temporaryDir = createTemporaryDir().value();
        for (const auto& name : {".git", ".github", "my.gitbackup", "node_modules"}) {
            fs::create_directories(temporaryDir / name);
        }

        auto tree = FileTree::create(temporaryDir.string());
        fs::remove_all(temporaryDir);

        EXPECT_EQ(tree->children->size(), 4);
    }

    TEST(BackerTests, ExcludedDirectoriesAreSkippedByExactNameAndReportedTest) {
        namespace fs = std::filesystem;

        fs::path temporaryDir = createTemporaryDir().value();
        for (const auto& name : {".git", ".github", "nested/.git"}) {
            fs::create_directories(temporaryDir / name);
        }

        testing::internal::CaptureStderr();
        auto flatList = FileTree::flatten(FileTree::create(temporaryDir.string(), {".git"}));
        auto output = testing::internal::GetCapturedStderr();
        fs::remove_all(temporaryDir);

        std::set<std::string> paths;
        for (const auto& entry : flatList) {
            paths.insert(entry->relativePath);
        }
        EXPECT_EQ(paths, (std::set<std::string>{".", ".github", "nested"}));
        EXPECT_NE(output.find((temporaryDir / ".git").string() + "\n"), std::string::npos);
        EXPECT_NE(output.find((temporaryDir / "nested/.git").string() + "\n"), std::string::npos);
    }

    class FileIndexTests : public ::testing::Test {
    protected:
        void SetUp() override
        {
            m_dir = createTemporaryDir().value();
            m_source = m_dir / "source";
            m_indexPath = (m_dir / "index.sqlite").string();
            write("changing", "old1");
            write("sub/stable", "stable");
        }

        void TearDown() override { std::filesystem::remove_all(m_dir); }

        void write(const std::string& relativePath, const std::string& content)
        {
            auto path = m_source / relativePath;
            std::filesystem::create_directories(path.parent_path());
            std::ofstream(path) << content;
        }

        void createIndex() { FileIndexDatabase::create(m_indexPath, m_source.string()); }

        std::vector<FileSystemEntry> readIndex() { return FileIndexDatabase::open(m_indexPath).getFileIndex(); }

        std::shared_ptr<FileSystemEntry> scan(const std::vector<FileSystemEntry>& index)
        {
            auto tree = FileTree::create(m_source.string());
            FileTree::fillDataFromIndex(*tree, index);
            FileTree::recursiveHash(*tree);
            return tree;
        }

        std::filesystem::path m_dir;
        std::filesystem::path m_source;
        std::string m_indexPath;
    };

    TEST_F(FileIndexTests, ChangedFileIsRehashedTest) {
        createIndex();

        // Same size, so only the modification time gives the change away
        write("changing", "new2");
        auto path = m_source / "changing";
        std::filesystem::last_write_time(path, std::filesystem::last_write_time(path) + std::chrono::seconds(1));

        EXPECT_EQ(scan(readIndex())->hash, scan({})->hash);
    }

    TEST_F(FileIndexTests, ChangedSizeIsRehashedTest) {
        createIndex();

        auto path = m_source / "changing";
        auto time = std::filesystem::last_write_time(path);
        write("changing", "longer content");
        std::filesystem::last_write_time(path, time);

        EXPECT_EQ(scan(readIndex())->hash, scan({})->hash);
    }

    TEST_F(FileIndexTests, AddedFileChangesDirectoryHashTest) {
        createIndex();
        write("sub/added", "added");

        EXPECT_EQ(scan(readIndex())->hash, scan({})->hash);
    }

    TEST_F(FileIndexTests, UnchangedFileUsesHashFromIndexTest) {
        createIndex();

        // A recognizable hash shows that the file itself was not read again
        std::vector<std::byte> markedHash(32, std::byte{0x42});
        auto index = readIndex();
        for (auto& entry : index) {
            if (entry.relativePath == "changing") {
                entry.hash = markedHash;
            }
        }

        EXPECT_EQ(scan(index)->children->front()->hash, markedHash);
    }

    TEST_F(FileIndexTests, IndexOfEmptyDirectoryIsEmptyTest) {
        std::filesystem::remove_all(m_source);
        std::filesystem::create_directories(m_source);
        createIndex();

        EXPECT_TRUE(readIndex().empty());
    }

    TEST_F(FileIndexTests, IndexWithoutModificationTimesIsRefusedTest) {
        katla::SqliteDatabase database;
        ASSERT_TRUE(database.create(m_indexPath));
        ASSERT_TRUE(database.open(m_indexPath));
        ASSERT_TRUE(database.exec("CREATE TABLE fileIndex (id INTEGER PRIMARY KEY, relativePath TEXT, isDir INTEGER, sha256 TEXT, size INTEGER);"));
        ASSERT_TRUE(database.exec("INSERT INTO fileIndex (relativePath, isDir, sha256, size) VALUES ('changing', 0, '42', 4);"));
        ASSERT_TRUE(database.close());

        EXPECT_THROW(readIndex(), std::runtime_error);
    }
}
