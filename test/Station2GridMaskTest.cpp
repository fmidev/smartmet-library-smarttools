#define BOOST_TEST_MODULE "Station2GridMaskTest"

#include "NFmiGriddingHelperInterface.h"
#include "NFmiGriddingProperties.h"
#include "NFmiIgnoreStationsData.h"
#include "NFmiStation2GridMask.h"
#include <boost/test/included/unit_test.hpp>
#include <newbase/NFmiArea.h>
#include <newbase/NFmiAreaMaskHelperStructures.h>
#include <newbase/NFmiDataMatrix.h>
#include <newbase/NFmiFastQueryInfo.h>
#include <newbase/NFmiGlobals.h>
#include <newbase/NFmiMetTime.h>
#include <newbase/NFmiPoint.h>
#include <newbase/NFmiQueryData.h>
#include <memory>
#include <vector>

// The masks that grid station data, used without the editor: the gridding itself is replaced by a
// callback that fills the grid with a constant.

namespace
{
const char* gridfile = "/usr/share/smartmet/test/data/qdtools/input/griddata.sqd.xz";
const char* pointfile =
    "/usr/share/smartmet/test/data/ecpiste/200808041914_ecmwf_maailma_piste96h.sqd";

// A gridding helper that knows no station data

class Helper : public NFmiGriddingHelperInterface
{
 public:
  void MakeDrawedInfoVectorForMapView(std::vector<std::shared_ptr<NFmiFastQueryInfo> >&,
                                      std::shared_ptr<NFmiDrawParam>&,
                                      const std::shared_ptr<NFmiArea>&) override
  {
  }
  NFmiIgnoreStationsData& IgnoreStationsData() override { return itsIgnoreStationsData; }
  const NFmiGriddingProperties& GriddingProperties(bool) override { return itsGriddingProperties; }

 private:
  NFmiIgnoreStationsData itsIgnoreStationsData;
  NFmiGriddingProperties itsGriddingProperties;
};

// Gives access to the protected parts of the mask

class Mask : public NFmiStation2GridMask
{
 public:
  explicit Mask(const std::shared_ptr<NFmiFastQueryInfo>& theInfo)
      : NFmiStation2GridMask(NFmiAreaMask::kInfo, NFmiInfoData::kObservations, theInfo, 0)
  {
  }
  using NFmiStation2GridMask::IsNearestPointCalculationUsed;
};

void fill_with_seven(NFmiGriddingHelperInterface*,
                     const std::shared_ptr<NFmiArea>&,
                     std::shared_ptr<NFmiDrawParam>&,
                     NFmiDataMatrix<float>& theValues,
                     const NFmiMetTime&,
                     const NFmiGriddingProperties&)
{
  theValues = 7;
}

}  // namespace

BOOST_AUTO_TEST_CASE(copy_keeps_the_gridding_settings)
{
  NFmiQueryData griddata(gridfile, false);
  NFmiQueryData pointdata(pointfile, false);
  std::shared_ptr<NFmiFastQueryInfo> info(new NFmiFastQueryInfo(&pointdata));
  info->First();
  std::unique_ptr<NFmiArea> area(NFmiFastQueryInfo(&griddata).Area()->Clone());
  Helper helper;
  NFmiStation2GridMask::SetGriddingStationDataCallback(fill_with_seven);

  // The grid calculated by the original is found by a copy made after the calculation
  {
    Mask mask(info);
    mask.SetGriddingHelpers(area.get(), &helper, NFmiPoint(3, 3), kFloatMissing, false);
    NFmiCalculationParams params(NFmiPoint(25, 60), 4, info->Time(), 0);
    BOOST_CHECK_EQUAL(mask.Value(params, false), 7);
    Mask copy(mask);
    BOOST_CHECK(!copy.IsNearestPointCalculationUsed());
    BOOST_CHECK_EQUAL(copy.Value(params, false), 7);
  }

  // A copy of a mask using the nearest observations with a search radius does the same
  {
    Mask mask(info);
    mask.SetGriddingHelpers(area.get(), &helper, NFmiPoint(3, 3), 20, true);
    BOOST_CHECK(mask.IsNearestPointCalculationUsed());
    Mask copy(mask);
    BOOST_CHECK(copy.IsNearestPointCalculationUsed());
  }
}

BOOST_AUTO_TEST_CASE(no_gridding_helper)
{
  // Outside the editor there is no gridding helper: station data gives missing values
  NFmiQueryData griddata(gridfile, false);
  NFmiQueryData pointdata(pointfile, false);
  std::shared_ptr<NFmiFastQueryInfo> info(new NFmiFastQueryInfo(&pointdata));
  info->First();
  BOOST_REQUIRE(!info->IsGrid());
  std::unique_ptr<NFmiArea> area(NFmiFastQueryInfo(&griddata).Area()->Clone());
  NFmiCalculationParams params(NFmiPoint(25, 60), 4, info->Time(), 0);

  // latestvalue
  NFmiLastTimeValueMask latest(NFmiAreaMask::kInfo, NFmiInfoData::kObservations, info, 1, 0);
  latest.SetGriddingHelpers(area.get(), nullptr, NFmiPoint(3, 3), kFloatMissing, false);
  BOOST_CHECK_EQUAL(latest.Value(params, false), kFloatMissing);

  // The nearest observation within a search radius
  Mask nearest(info);
  nearest.SetGriddingHelpers(area.get(), nullptr, NFmiPoint(3, 3), 20, true);
  BOOST_REQUIRE(nearest.IsNearestPointCalculationUsed());
  BOOST_CHECK_EQUAL(nearest.Value(params, false), kFloatMissing);
}
