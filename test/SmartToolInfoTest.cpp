#define BOOST_TEST_MODULE "SmartToolInfoTest"

#include "NFmiAreaMaskInfo.h"
#include "NFmiSmartToolInfo.h"
#include <boost/test/included/unit_test.hpp>

BOOST_AUTO_TEST_CASE(load_directory_separator)
{
  NFmiSmartToolInfo info;
  info.LoadDirectory("c:/data/", false);
  BOOST_CHECK_EQUAL(info.LoadDirectory(), "c:/data\\");
  info.LoadDirectory("c:\\data", false);
  BOOST_CHECK_EQUAL(info.LoadDirectory(), "c:\\data\\");
  BOOST_CHECK_EQUAL(info.RootLoadDirectory(), "c:\\data\\");
}

BOOST_AUTO_TEST_CASE(empty_load_directory)
{
  // The last character of an empty string was read at index size() - 1 (undefined); the result
  // was the root directory "\"
  NFmiSmartToolInfo info;
  info.LoadDirectory("", false);
  BOOST_CHECK_EQUAL(info.LoadDirectory(), "");
  BOOST_CHECK_EQUAL(info.RootLoadDirectory(), "");
}

BOOST_AUTO_TEST_CASE(area_mask_info_copy_keeps_simple_condition_rule)
{
  NFmiAreaMaskInfo info("T = 1");
  info.SimpleConditionRule(NFmiAreaMask::SimpleConditionRule::MustHave);
  NFmiAreaMaskInfo copy(info);
  BOOST_CHECK(copy.SimpleConditionRule() == NFmiAreaMask::SimpleConditionRule::MustHave);
}
