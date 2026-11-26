#define BOOST_TEST_MODULE "SoundingDataTest"

#include "NFmiSoundingData.h"
#include "NFmiSoundingFunctions.h"
#include <boost/test/included/unit_test.hpp>
#include <newbase/NFmiGlobals.h>
#include <newbase/NFmiLocation.h>
#include <newbase/NFmiMetTime.h>
#include <newbase/NFmiParameterName.h>
#include <cmath>
#include <malloc.h>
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

namespace
{
// T, Td, P, height, wind speed and direction on nine levels from the ground to 7 km. The wind
// turns and strengthens with height unless a constant wind is asked for, and can be left out
// above the given height.
NFmiSoundingData wind_sounding(bool constantWind, double windTopHeight)
{
  const double z[] = {0, 500, 1000, 2000, 3000, 4000, 5000, 6000, 7000};
  const double p[] = {1000, 940, 890, 790, 700, 620, 540, 470, 410};
  std::string values;
  for (int i = 0; i < 9; i++)
  {
    std::string ws = constantWind ? "10" : std::to_string(5 + 3 * i);
    std::string wd = constantWind ? "270" : std::to_string(180 + 10 * i);
    if (z[i] > windTopHeight)
      ws = wd = "nan";
    values += std::to_string(15 - 6 * z[i] / 1000) + " " + std::to_string(10 - 7 * z[i] / 1000) +
              " " + std::to_string(p[i]) + " " + std::to_string(z[i]) + " " + ws + " " + wd + " ";
  }
  NFmiSoundingData sounding;
  const std::vector<FmiParameterName> params{kFmiTemperature,
                                             kFmiDewPoint,
                                             kFmiPressure,
                                             kFmiGeomHeight,
                                             kFmiWindSpeedMS,
                                             kFmiWindDirection};
  BOOST_REQUIRE(sounding.FillSoundingData(
      params, values, NFmiMetTime(2020, 1, 1, 12, 0, 0), NFmiLocation(25, 60), nullptr));
  return sounding;
}
}  // namespace

BOOST_AUTO_TEST_CASE(storm_relative_helicity)
{
  // A veering wind gives positive helicity
  auto veering = wind_sounding(false, 10000);
  const double srh = veering.CalcSRHIndex(0, 3);
  BOOST_CHECK(srh > 100 && srh < 200);

  // No shear: the storm moves with the mean wind and the helicity is zero, not NaN
  auto constant = wind_sounding(true, 10000);
  double u = kFloatMissing;
  double v = kFloatMissing;
  constant.Calc_U_and_V_IDs_right(u, v);
  BOOST_CHECK_SMALL(u - 10, 1e-3);
  BOOST_CHECK_SMALL(v, 1e-3);
  BOOST_CHECK_EQUAL(constant.CalcSRHIndex(0, 3), 0);

  // No wind at 6 km: the 0-6 km shear and so the storm motion are unknown
  auto low = wind_sounding(false, 5000);
  BOOST_CHECK_EQUAL(low.CalcBulkShearIndex(0, 6, kFmiWindUMS), kFloatMissing);
  low.Calc_U_and_V_IDs_right(u, v);
  BOOST_CHECK_EQUAL(u, kFloatMissing);
  BOOST_CHECK_EQUAL(v, kFloatMissing);
  low.Calc_U_and_V_IDs_left(u, v);
  BOOST_CHECK_EQUAL(u, kFloatMissing);
  BOOST_CHECK_EQUAL(v, kFloatMissing);
  BOOST_CHECK_EQUAL(low.CalcSRHIndex(0, 3), kFloatMissing);
}

BOOST_AUTO_TEST_CASE(server_data_without_height_and_wind)
{
  const NFmiMetTime time(2020, 1, 1, 12, 0, 0);
  const NFmiLocation location(25, 60);

  // Only temperature and pressure: there is no height to find the ground level from
  auto sounding = short_sounding();
  BOOST_CHECK_EQUAL(sounding.ZeroHeightIndex(), 0);
  BOOST_CHECK_EQUAL(sounding.ZeroHeight(), 100);
  BOOST_REQUIRE(sounding.FillSoundingData(
      {kFmiTemperature, kFmiPressure}, "5 1000 3 900", time, location, nullptr));
  BOOST_CHECK_EQUAL(sounding.ZeroHeightIndex(), -1);
  BOOST_CHECK_EQUAL(sounding.ZeroHeight(), 0);
  BOOST_CHECK_EQUAL(sounding.GetValueAtPressure(kFmiTemperature, 900), 3);
  BOOST_CHECK_EQUAL(sounding.GetParamData(kFmiGeomHeight).size(), 2U);
  BOOST_CHECK_EQUAL(sounding.GetParamData(kFmiGeomHeight)[0], kFloatMissing);

  // A reply cut in the middle of a level: the rest of the level is missing
  const std::vector<FmiParameterName> params{
      kFmiTemperature, kFmiPressure, kFmiGeomHeight, kFmiWindSpeedMS};
  BOOST_REQUIRE(sounding.FillSoundingData(
      params, "10 1000 100 5  5 925 760 6  0 850", time, location, nullptr));
  BOOST_CHECK_EQUAL(sounding.ZeroHeightIndex(), 0);
  BOOST_CHECK_EQUAL(sounding.GetParamData(kFmiPressure).size(), 3U);
  BOOST_CHECK_EQUAL(sounding.GetParamData(kFmiGeomHeight)[2], kFloatMissing);
  BOOST_CHECK_EQUAL(sounding.GetParamData(kFmiWindSpeedMS)[2], kFloatMissing);

  // Values but no parameters: nothing can be filled
  BOOST_CHECK(!sounding.FillSoundingData({}, "5 1000 3 900", time, location, nullptr));
}

BOOST_AUTO_TEST_CASE(lifted_parcel_cache_is_cleared)
{
  // One sounding object is filled again for every grid point when sounding indices are calculated
  // for gridded data. The lifted parcel temperatures cached for the earlier profiles must not
  // pile up: the heap may not keep growing with the number of profiles.
  const std::vector<FmiParameterName> params{
      kFmiTemperature, kFmiPressure, kFmiGeomHeight, kFmiWindSpeedMS};
  const NFmiMetTime time(2020, 1, 1, 12, 0, 0);
  const NFmiLocation location(25, 60);
  NFmiSoundingData sounding;

  auto profiles = [&](int first, int last) {
    for (int i = first; i < last; i++)
    {
      const double t = 10 + i * 0.001;
      const std::string values =
          std::to_string(t) + " 1000 100 5  5 925 760 6  0 850 1450 7  -8 700 3000 8";
      BOOST_REQUIRE(sounding.FillSoundingData(params, values, time, location, nullptr));
      for (int p = 900; p >= 500; p -= 100)
        BOOST_REQUIRE(sounding.CalcTOfLiftedAirParcel(t, t - 5, 1000, p) != kFloatMissing);
    }
  };

  profiles(0, 100);
  const auto before = mallinfo2().uordblks;
  profiles(100, 5100);
  const auto after = mallinfo2().uordblks;
  // 20000 cached values would take about 2 MB
  BOOST_CHECK_LT(after, before + 100000);
}

BOOST_AUTO_TEST_CASE(cut_empty_data_keeps_the_highest_valid_level)
{
  const std::vector<FmiParameterName> params{
      kFmiTemperature, kFmiPressure, kFmiGeomHeight, kFmiWindSpeedMS};
  const std::string values =
      "10 1000 100 5  5 925 760 6  0 850 1450 7  -8 700 3000 8  32700 32700 32700 32700";
  NFmiSoundingData sounding;
  BOOST_REQUIRE(sounding.FillSoundingData(
      params, values, NFmiMetTime(2020, 1, 1, 12, 0, 0), NFmiLocation(25, 60), nullptr));
  BOOST_REQUIRE_EQUAL(sounding.GetParamData(kFmiTemperature).size(), 5U);
  sounding.CutEmptyData();
  BOOST_CHECK_EQUAL(sounding.GetParamData(kFmiTemperature).size(), 4U);
  BOOST_CHECK_EQUAL(sounding.GetParamData(kFmiTemperature).back(), -8);

  // Nothing is cut when the highest level has data
  auto full = short_sounding();
  full.CutEmptyData();
  BOOST_CHECK_EQUAL(full.GetParamData(kFmiTemperature).size(), 4U);
}

BOOST_AUTO_TEST_CASE(moist_adiabat_temperature_resolution)
{
  // TSA halves its step from 60 K for 12 rounds as in the original FOR I = 1,12, which leaves
  // the result within 120 / 2^12 = 0.03 K of the temperature whose OS is the given value (it
  // ran 11 rounds, 0.06 K)
  double maxerror = 0;
  for (double os = -20; os <= 40; os += 0.37)
    for (double p = 300; p <= 1000; p += 37)
    {
      // OS takes Kelvins when the temperature is 100 or more and increases with the temperature
      double lo = 133.16;
      double hi = 373.16;
      for (int i = 0; i < 60; i++)
      {
        const double mid = (lo + hi) / 2;
        if (NFmiSoundingFunctions::OS(mid, p) < os)
          lo = mid;
        else
          hi = mid;
      }
      const double t = NFmiSoundingFunctions::TSA(os, p) + 273.16;
      maxerror = std::max(maxerror, std::abs(t - lo));
    }
  BOOST_CHECK_LE(maxerror, 120 / std::pow(2.0, 12) + 1e-6);
}

BOOST_AUTO_TEST_CASE(cape_between_temperatures_with_missing_parcel_temperature)
{
  // A very cold and dry parcel starting at 500 hPa: the lifted parcel temperature at 131 hPa
  // cannot be calculated (missing), and 32700 was taken as warmer than the environment
  const std::vector<FmiParameterName> params{
      kFmiTemperature, kFmiDewPoint, kFmiPressure, kFmiGeomHeight};
  const std::string values = "-60 -98.5 500 5500  -62 -99 400 7000  -64 -99 200 11500  "
                             "-65 -99 131 14000  -66 -99 100 16000";
  NFmiSoundingData sounding;
  BOOST_REQUIRE(sounding.FillSoundingData(
      params, values, NFmiMetTime(2020, 1, 1, 12, 0, 0), NFmiLocation(25, 60), nullptr));
  BOOST_REQUIRE_EQUAL(sounding.CalcTOfLiftedAirParcel(-60, -98.5, 500, 131), kFloatMissing);
  const double cape = sounding.CalcCAPE_TT_Index(kLCLCalcSurface, -10, -80);
  BOOST_CHECK_MESSAGE(cape >= 0 && cape < 1000, "CAPE " << cape);
}

BOOST_AUTO_TEST_CASE(wind_components_use_the_whole_direction)
{
  // The direction was truncated to whole degrees: 45.9 was turned as 45
  const std::vector<FmiParameterName> params{
      kFmiTemperature, kFmiPressure, kFmiGeomHeight, kFmiWindSpeedMS, kFmiWindDirection};
  const std::string values = "10 1000 100 10 45.9  5 925 760 10 359.5  0 850 1450 10 180";
  NFmiSoundingData sounding;
  BOOST_REQUIRE(sounding.FillSoundingData(
      params, values, NFmiMetTime(2020, 1, 1, 12, 0, 0), NFmiLocation(25, 60), nullptr));
  sounding.UpdateUandVParams();
  const auto& u = sounding.GetParamData(kFmiWindUMS);
  const auto& v = sounding.GetParamData(kFmiWindVMS);
  BOOST_REQUIRE_EQUAL(u.size(), 3U);
  BOOST_REQUIRE_EQUAL(v.size(), 3U);
  const double wd[] = {45.9, 359.5, 180};
  for (int i = 0; i < 3; i++)
  {
    const double rad = wd[i] * M_PI / 180;
    BOOST_CHECK_SMALL(u[i] + 10 * std::sin(rad), 1e-4);
    BOOST_CHECK_SMALL(v[i] + 10 * std::cos(rad), 1e-4);
  }
}

BOOST_AUTO_TEST_CASE(dew_point_of_supersaturated_air)
{
  // RH above 100.05 % gave a missing dew point (log table index out of range): slightly
  // supersaturated levels get the dew point of 100 %, which is the temperature
  BOOST_CHECK_CLOSE(NFmiSoundingFunctions::CalcDP(5, 100), 5, 1e-3);
  BOOST_CHECK_CLOSE(NFmiSoundingFunctions::CalcDP(5, 100.4), 5, 1e-3);
  BOOST_CHECK_CLOSE(NFmiSoundingFunctions::CalcDP(-10, 103), -10, 1e-3);
  BOOST_CHECK_EQUAL(NFmiSoundingFunctions::CalcDP(5, kFloatMissing), kFloatMissing);
}
