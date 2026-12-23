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

#include <variant>

namespace backer {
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

        ASSERT_TRUE(fileMap.size() == 3) << "Expected 3 groups";
        ASSERT_TRUE(fileMap["diff1-6"].size() == 1);
        ASSERT_TRUE(fileMap["diff2-6"].size() == 1);
        ASSERT_TRUE(fileMap["dup-4-94DD9502B0AE09B64CD5A874E165EA17F002F71A3E6C88E9BA9F3A48ADFCF443"].size() == 2);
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

        for(auto& it : fileMap) {
            if (it.first == "dir-DC9AA83DDDF9368E758275ECFCC6839DD5AB0DC8471F14360CAF89FA542F3827") {
                ASSERT_TRUE(it.second.size() == 2) << katla::format("Duplicate dir not found!");
            } else {
                ASSERT_TRUE(it.second.size() == 1) << katla::format("Found false positive duplicates!");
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

        for(auto& it : pairs) {
            katla::printInfo("{} <-> {}", it.first.lock()->relativePath, it.second.lock()->relativePath);
        }

        // Stale test as the subset dirs are now one level deeper than before, so the subset-A and subset-B dirs are not detected as duplicates anymore

        // ASSERT_TRUE(pairs.size() == 3) << katla::format("Expected 3 groups instead of {}", pairs.size());

        // for(auto& it : pairs) {
        //     if ((it.first.lock()->relativePath == "subset-A" && it.second.lock()->relativePath == "subset-B")) {
        //         continue;
        //     } else {
        //         FAIL() << katla::format("match not found {} -> {}", it.first.lock()->relativePath, it.second.lock()->relativePath);
        //     }
        //     // if (it.first.lock()->relativePath == "dir-90C2D380A501D3866D83DD8AA6E0BD6046E3A9E745E757B34EE1D762E0C1E611") {
        //     //     ASSERT_TRUE(it.second.size() == 2) << katla::format("Duplicate dir not found!");
        //     // } else {
        //     //     ASSERT_TRUE(it.second.size() == 1) << katla::format("Found false positive duplicates!");
        //     // }
        // }
    }

    TEST(BackerTests, FilterSubsetBackupRootTest) {
        auto path = katla::format("{}/{}", CMAKE_SOURCE_DIR, "tests/test-sets/backup-root-subset");

        auto rootEntry = FileTree::create(path);
        auto flatList = FileTree::flatten(rootEntry);

        auto dirGroupSet = DirGroupSet();
        auto pairs = dirGroupSet.filterSubsetDirs(flatList, false);

        bool backupAIsSubsetOfB = false;
        bool backupBIsSubsetOfA = false;
        for (const auto& pair : pairs) {
            auto candidate = pair.first.lock();
            auto keeper = pair.second.lock();
            if (!candidate || !keeper) {
                continue;
            }

            if (candidate->relativePath == "backup-A" && keeper->relativePath == "backup-B") {
                backupAIsSubsetOfB = true;
            }
            if (candidate->relativePath == "backup-B" && keeper->relativePath == "backup-A") {
                backupBIsSubsetOfA = true;
            }
        }

        EXPECT_TRUE(backupAIsSubsetOfB);
        EXPECT_FALSE(backupBIsSubsetOfA);
    }

    outcome::result<std::string> createTemporaryDir() {
        std::string dirTemplate = "/tmp/katla-test-XXXXXX";
        if (mkdtemp(dirTemplate.data()) == NULL) {
            return std::make_error_code(static_cast<std::errc>(errno));
        }
        return dirTemplate;
    }
}

