#include <iostream>

#include "gtest/gtest.h"
#include "mini-lsm/table/bloom.hpp"

TEST(mini_lsm, case_bloom) {
    casual::ss_table_bloom bloom;
    ASSERT_TRUE(bloom.build({1,3,8}, casual::ss_table_bloom::bits_per_key(3, 0.1)));

    ASSERT_TRUE(bloom.may_contain(1));
    std::cout << "2: " << std::boolalpha << bloom.may_contain(2) << std::endl;
    ASSERT_TRUE(bloom.may_contain(3));
    std::cout << "4: " << std::boolalpha << bloom.may_contain(4) << std::endl;
    std::cout << "7: " << std::boolalpha << bloom.may_contain(7) << std::endl;
    ASSERT_TRUE(bloom.may_contain(8));
    std::cout << "9: " << std::boolalpha << bloom.may_contain(9) << std::endl;
}