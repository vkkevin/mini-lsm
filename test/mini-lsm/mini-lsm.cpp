#include <iostream>
#include <unordered_map>

#include "gtest/gtest.h"
#include "mini-lsm/skip_list.hpp"
#include "mini-lsm/mem_table.hpp"
#include "mini-lsm/iterators/merge_iterator.hpp"
#include "mini-lsm/table/builder.hpp"
#include "mini-lsm/table.hpp"
#include "mini-lsm/lsm_storage.hpp"
#include "mini-lsm/mini_lsm.hpp"

TEST(mini_lsm, case_skiplist1) {
    casual::skip_list<int, double> sklist(10);

    std::unordered_map<int, double> datas = {
        {1, 10}, {3, 30}, {5, 50}, {7, 70}, 
        {6, 60}, {4, 40}, {2, 20} 
    };

    for (auto&& data: datas) {
        auto res = sklist.insert(std::make_pair(data.first, data.second));
        ASSERT_TRUE(res.second && (*res.first).second == data.second);
    }

    auto res = sklist.emplace(3, 3.0);
    ASSERT_TRUE(res.second == false);

    for (auto&& data: datas) {
        auto iter = sklist.find(data.first);
        if (iter == sklist.end() || (*iter).second != data.second) {
            int a = 0;
        }
        ASSERT_TRUE(iter != sklist.end() && (*iter).second == data.second);
    }

    sklist.erase(3);
    auto iter = sklist.find(3);
    ASSERT_TRUE(iter == sklist.end());

    sklist.erase(6);
    iter = sklist.find(6);
    ASSERT_TRUE(iter == sklist.end());

    for (auto&& data: datas) {
        iter = sklist.find(data.first);
        if (data.first == 3 || data.first == 6) {
            ASSERT_TRUE(iter == sklist.end());
        } else {
            ASSERT_TRUE(iter != sklist.end() && (*iter).second == data.second);
        }
    }

    sklist.clear();
}

TEST(mini_lsm, case_skiplist2) {
    class value_t {
    public:
        value_t() { std::cout << "value_t()" << std::endl; }
        value_t(const value_t&) { std::cout << "value_t(const value_t&)" << std::endl; }
        value_t(value_t&&) { std::cout << "value_t(value_t&&)" << std::endl; }
        value_t& operator=(const value_t&) { std::cout << "operator=(const value_t&)" << std::endl; return *this; }
        value_t& operator=(value_t&&) { std::cout << "operator=(value_t&&)" << std::endl; return *this; }
    };

    casual::skip_list<int, value_t> sklist(10);
    value_t value;
    sklist.insert({1, value});

    sklist.clear();
}

TEST(mini_lsm, case_iterator) {
    auto table = casual::mem_table::create(0);
    std::unordered_map<std::string, std::string> datas = {
        {"1", "10"}, {"2", "20"}, {"3", "30"}, {"4", "40"}, 
        {"5", "50"}, {"6", "60"}, {"7", "70"}
    };
    for (auto&& data: datas) {
        auto res = table->put(data.first, data.second);
        ASSERT_TRUE(res);
    }

    for (auto&& data: datas) {
        auto iter = table->cfind(data.first);
        ASSERT_TRUE(
            !(*iter).second.is_deletion() && 
            (*iter).second.payload == data.second
        );
    }

    table->remove("3");
    auto iter = table->cfind("3");
    ASSERT_TRUE((*iter).second.is_deletion());

    table->remove("6");
    iter = table->cfind("6");
    ASSERT_TRUE((*iter).second.is_deletion());

    for (auto&& data: datas) {
        iter = table->cfind(data.first);
        if (data.first == "3" || data.first == "6") {
            ASSERT_TRUE((*iter).second.is_deletion());
        } else {
            ASSERT_TRUE(!(*iter).second.is_deletion() && (*iter).second.payload == data.second);
        }
    }

    iter = table->cfind("notexist");
    ASSERT_TRUE(iter == table->cend());
}

TEST(mini_lsm, case_merge_iterator) {
    auto table1 = casual::mem_table::create(0);
    auto table2 = casual::mem_table::create(1);
    std::unordered_map<std::string, std::string> datas1 = {
        {"1", "10"}, {"2", "20"}, {"3", "30"}, {"4", "40"}, 
        {"5", "50"}, {"6", "60"}, {"7", "70"}
    };
    std::unordered_map<std::string, std::string> datas2 = {
        {"10", "10"}, {"20", "20"}, {"30", "30"}, {"40", "40"}, 
        {"50", "50"}, {"6", "100"}, {"70", "70"}
    };
    for (auto&& data: datas1) {
        auto res = table1->put(data.first, data.second);
        ASSERT_TRUE(res);
    }
    for (auto&& data: datas2) {
        auto res = table2->put(data.first, data.second);
        ASSERT_TRUE(res);
    }

    std::vector<std::pair<
        casual::mem_table::const_iterator,
        casual::mem_table::const_iterator
    >> iters;
    iters.emplace_back(table1->cbegin(), table1->cend());
    iters.emplace_back(table2->cbegin(), table2->cend());

    casual::merge_iterator<casual::mem_table::const_iterator> merge_iter(iters);
    while (merge_iter.is_valid()) {
        std::cout << (*merge_iter).first << ": " << (*merge_iter).second.payload << std::endl;
        ++merge_iter;
    }
}

TEST(mini_lsm, case_sstable) {
    casual::ss_table_builder builder(1024);

    builder.add("baidu", { .state = casual::lsm_data::PAYLOAD, .payload = "baidu.com" });
    builder.add("bing", { .state = casual::lsm_data::PAYLOAD, .payload = "bing.com" });
    builder.add("google", { .state = casual::lsm_data::PAYLOAD, .payload = "google.com" });

    casual::ss_table::block_cache_type block_cache(20);
    auto sstable = builder.build(0, &block_cache, "./test_data.sst");
    if (auto iter = sstable->cfind("bing"); iter != sstable->cend()) {
        ASSERT_TRUE((*iter).second.payload == "bing.com");
    } else {
        ASSERT_TRUE(false);
    }
}

TEST(mini_lsm, case_lsm_storage) {
    casual::lsm_storage lsm_db("./case_lsm_storage", casual::lsm_storage_options{
        .block_size = 4096,
        .target_sst_size = 2 << 20,
        .num_memtable_limit = 2,
        .compaction_options = casual::lsm_compaction_options{
            .strategy = casual::lsm_compaction_strategy::NONE, 
            .data = std::any()
        },
        .enable_wal = false,
    });

    {
        auto res = lsm_db.init();
        ASSERT_TRUE(res);
    }

    {
        auto res = lsm_db.put("google", "google.com");
        ASSERT_TRUE(res);
        res = lsm_db.put("baidu", "baidu.com");
        ASSERT_TRUE(res);
        res = lsm_db.put("bing", "bing.com");
        ASSERT_TRUE(res);
    }

    {
        auto res = lsm_db.force_freeze_memtable();
        ASSERT_TRUE(res);
        res = lsm_db.force_flush_next_imm_memtable();
        ASSERT_TRUE(res);
    }

    {
        auto res = lsm_db.put("github", "github.com");
        ASSERT_TRUE(res);
        res = lsm_db.put("duckduckgo", "duckduckgo.com");
        ASSERT_TRUE(res);
    }

    {
        auto res = lsm_db.get("duckduckgo");
        ASSERT_TRUE(res.has_value() && res.value().payload == "duckduckgo.com");
        res = lsm_db.get("bing");
        ASSERT_TRUE(res.has_value() && res.value().payload == "bing.com");
    }

    {
        auto res = lsm_db.force_freeze_memtable();
        ASSERT_TRUE(res);
    }

    {
        auto res = lsm_db.get("duckduckgo");
        ASSERT_TRUE(res.has_value() && res.value().payload == "duckduckgo.com");
        res = lsm_db.get("bing");
        ASSERT_TRUE(res.has_value() && res.value().payload == "bing.com");
    }

    {
        auto res = lsm_db.force_flush_next_imm_memtable();
        ASSERT_TRUE(res);
    }

    {
        auto res = lsm_db.get("duckduckgo");
        ASSERT_TRUE(res.has_value() && res.value().payload == "duckduckgo.com");
        res = lsm_db.get("bing");
        ASSERT_TRUE(res.has_value() && res.value().payload == "bing.com");
    }
}

TEST(mini_lsm, case_mini_lsm) {
    auto db = casual::mini_lsm::open(".", casual::lsm_storage_options{
        .block_size = 4096,
        .target_sst_size = 2 << 20,
        .num_memtable_limit = 2,
        .compaction_options = casual::lsm_compaction_options{
            .strategy = casual::lsm_compaction_strategy::NONE, 
            .data = std::any()
        },
        .enable_wal = true,
    });

    {
        auto res = db->put("google", "google.com");
        ASSERT_TRUE(res);
        res = db->put("baidu", "baidu.com");
        ASSERT_TRUE(res);
        res = db->put("bing", "bing.com");
        ASSERT_TRUE(res);
    }

    {
        auto res = db->force_flush();
        ASSERT_TRUE(res);
    }

    {
        auto res = db->put("github", "github.com");
        ASSERT_TRUE(res);
        res = db->put("duckduckgo", "duckduckgo.com");
        ASSERT_TRUE(res);
    }

    {
        auto res = db->get("duckduckgo");
        ASSERT_TRUE(res.has_value() && res.value().payload == "duckduckgo.com");
        res = db->get("bing");
        ASSERT_TRUE(res.has_value() && res.value().payload == "bing.com");
    }

    {
        auto res = db->force_flush();
        ASSERT_TRUE(res);
    }

    {
        auto res = db->get("duckduckgo");
        ASSERT_TRUE(res.has_value() && res.value().payload == "duckduckgo.com");
        res = db->get("bing");
        ASSERT_TRUE(res.has_value() && res.value().payload == "bing.com");
    }

    {
        auto res = db->force_flush();
        ASSERT_TRUE(res);
        res = db->force_full_compaction();
        ASSERT_TRUE(res);
    }

    {
        auto res = db->get("duckduckgo");
        ASSERT_TRUE(res.has_value() && res.value().payload == "duckduckgo.com");
        res = db->get("bing");
        ASSERT_TRUE(res.has_value() && res.value().payload == "bing.com");
    }

    db->close();
}

TEST(mini_lsm, case_mini_lsm_iter) {
    auto db = casual::mini_lsm::open(".", casual::lsm_storage_options{
        .block_size = 4096,
        .target_sst_size = 2 << 20,
        .num_memtable_limit = 2,
        .compaction_options = casual::lsm_compaction_options{
            .strategy = casual::lsm_compaction_strategy::NONE, 
            .data = std::any()
        },
        .enable_wal = true,
    });

    {
        auto res = db->put("google", "google.com");
        ASSERT_TRUE(res);
        res = db->put("baidu", "baidu.com");
        ASSERT_TRUE(res);
        res = db->put("bing", "bing.com");
        ASSERT_TRUE(res);
    }

    {
        auto res = db->force_flush();
        ASSERT_TRUE(res);
    }

    {
        auto res = db->put("github", "github.com");
        ASSERT_TRUE(res);
        res = db->put("duckduckgo", "duckduckgo.com");
        ASSERT_TRUE(res);
    }

    {
        for (auto iter = db->cbegin(); iter.is_valid(); ++iter) {
            std::cout << (*iter).first << ":" << (*iter).second.payload << std::endl;
        }
    }

    db->close();
}
