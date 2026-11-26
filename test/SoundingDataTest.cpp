#define BOOST_TEST_MODULE "SoundingDataTest"

#include "NFmiSoundingData.h"
#include <boost/test/included/unit_test.hpp>
#include <newbase/NFmiGlobals.h>
#include <newbase/NFmiLocation.h>
#include <newbase/NFmiMetTime.h>
#include <newbase/NFmiParameterName.h>
#include <memory>
#include <string>
#include <vector>

// Sounding calculations on small profiles given as text: one line of values per level

namespace
{
// T, P, height, wind speed on four levels, the sounding ends at 700 hPa and 3000 m
NFmiSoundingData short_sounding()
{
  NFmiSoundingData sounding;
  const std::vector<FmiParameterName> params{
      kFmiTemperature, kFmiPressure, kFmiGeomHeight, kFmiWindSpeedMS};
  const std::string values = "10 1000 100 5  5 925 760 6  0 850 1450 7  -8 700 3000 8";
  BOOST_REQUIRE(sounding.FillSoundingData(
      params, values, NFmiMetTime(2020, 1, 1, 12, 0, 0), NFmiLocation(25, 60), nullptr));
  return sounding;
}
}  // namespace

BOOST_AUTO_TEST_CASE(value_at_pressure)
{
  auto sounding = short_sounding();
  // Exact levels and interpolation between them
  BOOST_CHECK_EQUAL(sounding.GetValueAtPressure(kFmiTemperature, 1000), 10);
  BOOST_CHECK_EQUAL(sounding.GetValueAtPressure(kFmiTemperature, 700), -8);
  const float t = sounding.GetValueAtPressure(kFmiTemperature, 900);
  BOOST_CHECK(t > 0 && t < 5);
  // Outside the sounding the nearest level is used only if it is closer than 10 hPa
  BOOST_CHECK_EQUAL(sounding.GetValueAtPressure(kFmiTemperature, 1005), 10);
  BOOST_CHECK_EQUAL(sounding.GetValueAtPressure(kFmiTemperature, 1050), kFloatMissing);
  BOOST_CHECK_EQUAL(sounding.GetValueAtPressure(kFmiTemperature, 695), -8);
  BOOST_CHECK_EQUAL(sounding.GetValueAtPressure(kFmiTemperature, 500), kFloatMissing);
}

BOOST_AUTO_TEST_CASE(value_at_height)
{
  auto sounding = short_sounding();
  BOOST_CHECK_EQUAL(sounding.GetValueAtHeightHardWay(kFmiWindSpeedMS, 1450), 7);
  const float ws = sounding.GetValueAtHeightHardWay(kFmiWindSpeedMS, 2000);
  BOOST_CHECK(ws > 7 && ws < 8);
  // Outside the sounding the nearest level is used only if it is closer than 50 m
  BOOST_CHECK_EQUAL(sounding.GetValueAtHeightHardWay(kFmiWindSpeedMS, 70), 5);
  BOOST_CHECK_EQUAL(sounding.GetValueAtHeightHardWay(kFmiWindSpeedMS, 0), kFloatMissing);
  BOOST_CHECK_EQUAL(sounding.GetValueAtHeightHardWay(kFmiWindSpeedMS, 3030), 8);
  BOOST_CHECK_EQUAL(sounding.GetValueAtHeightHardWay(kFmiWindSpeedMS, 6000), kFloatMissing);
}

BOOST_AUTO_TEST_CASE(indices_needing_500_hPa)
{
  // The sounding ends at 700 hPa: an index using the 500 hPa temperature is missing
  auto sounding = short_sounding();
  BOOST_CHECK_EQUAL(sounding.CalcVTOTIndex(), kFloatMissing);
}

BOOST_AUTO_TEST_CASE(gdi_needs_all_temperatures)
{
  const std::vector<FmiParameterName> params{
      kFmiTemperature, kFmiPressure, kFmiGeomHeight, kFmiHumidity};
  const NFmiMetTime time(2020, 1, 1, 12, 0, 0);
  const NFmiLocation location(25, 60);
  const std::string lower = "25 1000 100 80  22 950 540 80  16 850 1500 70  8 700 3100 50  ";

  NFmiSoundingData sounding;
  BOOST_REQUIRE(
      sounding.FillSoundingData(params, lower + "-20 500 5800 30", time, location, nullptr));
  const double gdi = sounding.CalcGDI();
  BOOST_CHECK(gdi > -100 && gdi < 100);

  // The humidity is known at 500 hPa but the temperature is not
  BOOST_REQUIRE(
      sounding.FillSoundingData(params, lower + "nan 500 5800 30", time, location, nullptr));
  BOOST_CHECK_EQUAL(sounding.GetValueAtPressure(kFmiHumidity, 500), 30);
  BOOST_CHECK_EQUAL(sounding.CalcGDI(), kFloatMissing);
}
