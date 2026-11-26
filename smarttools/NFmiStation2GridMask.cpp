#include "NFmiStation2GridMask.h"
#include "NFmiDrawParam.h"
#include "NFmiGriddingHelperInterface.h"
#include "NFmiGriddingProperties.h"
#include "NFmiIgnoreStationsData.h"
#include <boost/math/special_functions/round.hpp>
#include <newbase/NFmiAreaMask.h>
#include <newbase/NFmiCalculationCondition.h>
#include <newbase/NFmiDataIdent.h>
#include <newbase/NFmiFastInfoUtils.h>
#include <newbase/NFmiFastQueryInfo.h>
#include <newbase/NFmiGrid.h>
#include <newbase/NFmiParameterName.h>
#include <newbase/NFmiTimeDescriptor.h>
#include <cstddef>
#include <memory>
#include <stdexcept>

class NFmiLevel;

// ****************************************************************************
// ****************** NFmiStation2GridMask ************************************
// ****************************************************************************

NFmiStation2GridMask::GriddingFunctionCallBackType NFmiStation2GridMask::itsGridStationDataCallback;

NFmiStation2GridMask::NFmiStation2GridMask(Type theMaskType,
                                           NFmiInfoData::Type theDataType,
                                           const std::shared_ptr<NFmiFastQueryInfo>& theInfo,
                                           unsigned long thePossibleMetaParamId)
    : NFmiInfoAreaMask(NFmiCalculationCondition(),
                       theMaskType,
                       theDataType,
                       theInfo,
                       thePossibleMetaParamId,
                       NFmiAreaMask::kNoValue),
      itsGriddedStationData(new DataCache()),
      itsLastCalculatedTime(NFmiMetTime::gMissingTime),
      itsStation2GridSize(1, 1),
      itsObservationRadiusInKm(kFloatMissing),
      itsCacheMutex(new MutexType())
{
}

NFmiStation2GridMask::~NFmiStation2GridMask() = default;

NFmiStation2GridMask::NFmiStation2GridMask(const NFmiStation2GridMask& theOther)
    : NFmiInfoAreaMask(theOther),
      itsGriddedStationData(theOther.itsGriddedStationData),
      // osoittaa jaettuun cacheen, kuuluu yhteen itsLastCalculatedTime:n kanssa
      itsCurrentGriddedStationData(theOther.itsCurrentGriddedStationData),
      itsLastCalculatedTime(theOther.itsLastCalculatedTime),
      itsAreaPtr(theOther.itsAreaPtr.get() ? theOther.itsAreaPtr.get()->Clone() : nullptr),
      itsGriddingHelper(theOther.itsGriddingHelper),
      itsStation2GridSize(theOther.itsStation2GridSize),
      itsObservationRadiusInKm(theOther.itsObservationRadiusInKm),
      itsCacheMutex(theOther.itsCacheMutex),
      fUseCalculationPoints(theOther.fUseCalculationPoints)
{
}

NFmiAreaMask *NFmiStation2GridMask::Clone() const
{
  return new NFmiStation2GridMask(*this);
}

double NFmiStation2GridMask::Value(const NFmiCalculationParams &theCalculationParams,
                                   bool /* fUseTimeInterpolationAlways */)
{
  if (IsNearestPointCalculationUsed())
    return DoNearestPointCalculations(theCalculationParams);

  DoGriddingCheck(theCalculationParams);
  if (itsCurrentGriddedStationData)
    return itsCurrentGriddedStationData->GetValue(theCalculationParams.itsLocationIndex,
                                                  kFloatMissing);
  return kFloatMissing;
}

bool NFmiStation2GridMask::IsNearestPointCalculationUsed() const
{
  return itsObservationRadiusInKm != kFloatMissing && fUseCalculationPoints;
}

double NFmiStation2GridMask::GetFinalValueFromNearestLocationWithMetaParameterChecks(
    const std::shared_ptr<NFmiFastQueryInfo> &info)
{
  if (metaParamDataHolder.isMetaParameterCalculationNeeded())
  {
    return CalcMetaParamValueWithFunction([&]() { return info->FloatValue(); });
  }
  return info->FloatValue();
}

double NFmiStation2GridMask::GetFinalValueFromNearestLocation(
    const std::shared_ptr<NFmiFastQueryInfo> &info,
    NFmiIgnoreStationsData &ignoreStationData,
    const NFmiLocation &calculationLocation)
{
  if (!ignoreStationData.IsStationBlocked(*(info->Location()), true))
  {
    return GetFinalValueFromNearestLocationWithMetaParameterChecks(info);
  }
  else
  {
    // Jos datan lähin asema oli blokattu, etsitään n kpl lähintä asemaa ja katsotaan onko nekin
    // blokattu
    auto nearestLocationsInfo =
        info->NearestLocations(calculationLocation, 3, itsObservationRadiusInKm * 1000.);
    // skipataan se lähin paikka, koska jo tiedetään että se on blokattu
    for (size_t index = 1; index < nearestLocationsInfo.size(); index++)
    {
      if (info->Location(nearestLocationsInfo[index].first))
      {
        if (!ignoreStationData.IsStationBlocked(*(info->Location()), true))
        {
          return GetFinalValueFromNearestLocationWithMetaParameterChecks(info);
        }
      }
    }
  }
  return kFloatMissing;
}

double NFmiStation2GridMask::DoNearestPointCalculations(
    const NFmiCalculationParams &theCalculationParams)
{
  // Editorin ulkopuolella (esim. qdscript) ei ole hilausapuria, eikä siten havaintodatojakaan
  if (itsGriddingHelper == nullptr)
    return kFloatMissing;
  GetUsedObservationInfoVector();
  NFmiLocation calculationLocation(theCalculationParams.UsedLatlon());
  NFmiIgnoreStationsData &ignorestationdata = itsGriddingHelper->IgnoreStationsData();
  double nearestValue = kFloatMissing;
  double nearestValueDistanceInMeters = 99999999;
  for (const auto &info : itsUsedObservationInfoVector)
  {
    if (!NFmiFastInfoUtils::IsInfoShipTypeData(*info))
    {
      if (info->Time(theCalculationParams.itsTime))
      {
        if (metaParamDataHolder.isMetaParameterCalculationNeeded() ||
            info->Param(static_cast<FmiParameterName>(itsDataIdent.GetParamIdent())))
        {
          // HUOM! ei hanskaa blokattuja havaintoasemia
          if (info->NearestLocation(
                  calculationLocation, itsAreaPtr.get(), itsObservationRadiusInKm * 1000.))
          {
            double value =
                GetFinalValueFromNearestLocation(info, ignorestationdata, calculationLocation);
            double distanceInMeters = calculationLocation.Distance(info->LatLon());
            if (distanceInMeters < nearestValueDistanceInMeters)
            {
              nearestValue = value;
              nearestValueDistanceInMeters = distanceInMeters;
            }
          }
        }
      }
    }
  }
  return nearestValue;
}

void NFmiStation2GridMask::GetUsedObservationInfoVector()
{
  if (!fUsedObservationInfoVectorRetrieved)
  {
    fUsedObservationInfoVectorRetrieved = true;
    std::shared_ptr<NFmiDrawParam> drawParam = MakeUsedDataRetrievingDrawParam();
    itsGriddingHelper->MakeDrawedInfoVectorForMapView(
        itsUsedObservationInfoVector, drawParam, itsAreaPtr);
  }
}

std::shared_ptr<NFmiDrawParam> NFmiStation2GridMask::MakeUsedDataRetrievingDrawParam() const
{
  return std::make_shared<NFmiDrawParam>(itsDataIdent, itsLevel, 0, itsDataType);
}

void NFmiStation2GridMask::SetGriddingHelpers(NFmiArea *theArea,
                                              NFmiGriddingHelperInterface *theGriddingHelper,
                                              const NFmiPoint &theStation2GridSize,
                                              float theObservationRadiusInKm,
                                              bool useCalculationPoints)
{
  itsAreaPtr.reset(theArea->Clone());
  itsGriddingHelper = theGriddingHelper;
  itsStation2GridSize = theStation2GridSize;
  itsObservationRadiusInKm = theObservationRadiusInKm;
  fUseCalculationPoints = useCalculationPoints;
}

void NFmiStation2GridMask::DoGriddingCheck(const NFmiCalculationParams &theCalculationParams)
{
  if (itsLastCalculatedTime != theCalculationParams.itsTime)
  {
    WriteLock lock(*itsCacheMutex);  // tästä saa edetä vain yksi säie kerrallaan, eli joku joka
                                     // ehtii, laskee cache-matriisin ja asettaa sen
                                     // itsCurrentGriddedStationData:n arvoksi, muut sitten vain
                                     // käyttävät sitä

    // katsotaanko löytyykö valmiiksi laskettua hilaa halutulle ajalle
    auto it = itsGriddedStationData->find(theCalculationParams.itsTime);
    if (it != itsGriddedStationData->end())
      itsCurrentGriddedStationData = &((*it).second);
    else
    {
      // lasketaan halutun ajan hila
      if (itsGriddingHelper && itsAreaPtr.get())
      {
        std::shared_ptr<NFmiDrawParam> drawParam = MakeUsedDataRetrievingDrawParam();
        NFmiDataMatrix<float> griddedData(
            static_cast<NFmiDataMatrix<float>::size_type>(itsStation2GridSize.X()),
            static_cast<NFmiDataMatrix<float>::size_type>(itsStation2GridSize.Y()),
            kFloatMissing);
        if (itsGridStationDataCallback)
        {
          auto griddingProperties = itsGriddingHelper->GriddingProperties(false);
          griddingProperties.rangeLimitInKm(
              itsObservationRadiusInKm);  // overridataan käytetty km-rajoitin arvosta, joka saadaan
                                          // macroParam kaavasta
          itsGridStationDataCallback(itsGriddingHelper,
                                     itsAreaPtr,
                                     drawParam,
                                     griddedData,
                                     theCalculationParams.itsTime,
                                     griddingProperties);
        }
        std::pair<DataCache::iterator, bool> insertResult = itsGriddedStationData->insert(
            std::make_pair(theCalculationParams.itsTime, griddedData));
        if (insertResult.second)
          itsCurrentGriddedStationData = &((*insertResult.first).second);
        else
          itsCurrentGriddedStationData = nullptr;
      }
    }
    itsLastCalculatedTime = theCalculationParams.itsTime;
  }
}

// ****************************************************************************
// ****************** NFmiStation2GridMask ************************************
// ****************************************************************************

// ****************************************************************************
// *************** NFmiNearestObsValue2GridMask *******************************
// ****************************************************************************

NFmiNearestObsValue2GridMask::NFmiNearestObsValue2GridMask(
    Type theMaskType,
    NFmiInfoData::Type theDataType,
    const std::shared_ptr<NFmiFastQueryInfo>& theInfo,
    int theArgumentCount,
    unsigned long thePossibleMetaParamId)
    : NFmiInfoAreaMask(NFmiCalculationCondition(),
                       theMaskType,
                       theDataType,
                       theInfo,
                       thePossibleMetaParamId,
                       NFmiAreaMask::kNoValue),
      itsNearestObsValuesData(new DataCache()),
      itsLastCalculatedTime(NFmiMetTime::gMissingTime),
      itsResultGridSize(1, 1),
      itsCacheMutex(new MutexType())
{
  itsFunctionArgumentCount = theArgumentCount;
}

NFmiNearestObsValue2GridMask::~NFmiNearestObsValue2GridMask() = default;

NFmiNearestObsValue2GridMask::NFmiNearestObsValue2GridMask(
    const NFmiNearestObsValue2GridMask& theOther)
    : NFmiInfoAreaMask(theOther),
      itsNearestObsValuesData(theOther.itsNearestObsValuesData),
      // tämä laitetaan aina 0:ksi
      itsLastCalculatedTime(theOther.itsLastCalculatedTime),
      itsAreaPtr(theOther.itsAreaPtr.get() ? theOther.itsAreaPtr.get()->Clone() : nullptr),
      itsGriddingHelper(theOther.itsGriddingHelper),
      itsResultGridSize(theOther.itsResultGridSize),
      itsCacheMutex(theOther.itsCacheMutex)
{
}

NFmiAreaMask *NFmiNearestObsValue2GridMask::Clone() const
{
  return new NFmiNearestObsValue2GridMask(*this);
}

double NFmiNearestObsValue2GridMask::Value(const NFmiCalculationParams &theCalculationParams,
                                           bool /* fUseTimeInterpolationAlways */)
{
  DoNearestValueGriddingCheck(theCalculationParams);
  if (itsCurrentNearestObsValuesData)
    return itsCurrentNearestObsValuesData->GetValue(theCalculationParams.itsLocationIndex,
                                                    kFloatMissing);
  return kFloatMissing;
}

void NFmiNearestObsValue2GridMask::SetGriddingHelpers(
    NFmiArea *theArea,
    NFmiGriddingHelperInterface *theGriddingHelper,
    const NFmiPoint &theResultGridSize)
{
  itsAreaPtr.reset(theArea->Clone());
  itsGriddingHelper = theGriddingHelper;
  itsResultGridSize = theResultGridSize;
}

void NFmiNearestObsValue2GridMask::SetArguments(std::vector<float> &theArgumentVector)
{
  // jokaiselle pisteelle ja ajanhetkelle annetaan eri argumentit tässä
  itsArgumentVector = theArgumentVector;
  if (static_cast<int>(itsArgumentVector.size()) !=
      itsFunctionArgumentCount - 1)  // -1 tarkoittaa että funktion 1. argumentti tulee suoraan
                                     // itsIfo:sta, eli sitä ei anneta argumentti-listassa
    throw std::runtime_error(
        "Internal SmartMet error: Probability function was given invalid number of arguments, "
        "cannot calculate the macro.");
}

namespace
{
// ----------------------------------------------------------------------
/*!
 * \brief Set the values of the stations inside the area to the nearest grid points, unless
 *        some other station is closer to the grid point
 */
// ----------------------------------------------------------------------

void SetNearestStationValues(const NFmiLevel &theLevel,
                             const std::shared_ptr<NFmiFastQueryInfo> &infoIter,
                             const std::shared_ptr<NFmiArea> &theAreaPtr,
                             NFmiGrid &grid,
                             NFmiDataMatrix<double> &distanceMatrix,
                             NFmiDataMatrix<float> &nearestValueMatrix)
{
  for (infoIter->ResetLocation(); infoIter->NextLocation();)
  {
    const NFmiLocation *location = infoIter->Location();
    const NFmiPoint &latlon(location->GetLocation());
    if (!theAreaPtr->IsInside(latlon))  // aseman pitää olla kartta-alueen sisällä
      continue;
    // Katsotaan mitä tuloshilan hilapistettä lähinnä tämä asema oli.
    if (!grid.NearestLatLon(latlon.X(), latlon.Y()))
      continue;
    double distance = infoIter->Location()->Distance(grid.LatLon());
    if (distance < distanceMatrix[grid.CurrentX()][grid.CurrentY()])
    {
      distanceMatrix[grid.CurrentX()][grid.CurrentY()] = distance;
      NFmiFastInfoUtils::SetSoundingDataLevel(
          theLevel, *infoIter);  // Tämä tehdään vain luotaus datalle: tämä level pitää
                                 // asettaa joka pisteelle erikseen, koska vakio
      // painepinnat eivät ole kaikille luotaus parametreille
      // samoilla leveleillä
      nearestValueMatrix[grid.CurrentX()][grid.CurrentY()] =
          infoIter->FloatValue();  // ei ole väliä onko lähimmän aseman arvo puuttuva
                                   // vai ei, se halutaan aina tulokseen!!!
    }
  }
}

NFmiDataMatrix<float> CalcNearestValueMatrix(
    const NFmiLevel &theLevel,
    const NFmiCalculationParams &theCalculationParams,
    const NFmiPoint &theResultGridSize,
    const std::vector<std::shared_ptr<NFmiFastQueryInfo> >& theInfoVector,
    const std::shared_ptr<NFmiArea>& theAreaPtr,
    float theTimePeekInHours)
{
  // Luodaan tulos matriisi täytettynä puuttuvilla arvoilla
  NFmiDataMatrix<float> nearestValueMatrix(
      static_cast<NFmiDataMatrix<float>::size_type>(theResultGridSize.X()),
      static_cast<NFmiDataMatrix<float>::size_type>(theResultGridSize.Y()),
      kFloatMissing);
  if (!theAreaPtr || theInfoVector.empty())
    return nearestValueMatrix;

  const double kMissingDistanceValue =
      9999999999.;  // etäisyys matriisi alustetaan tällä suurella luvulla, jolloin aina riittää
                    // yksi < -vertailu, kun etsitään lähintä asemaa
  NFmiDataMatrix<double> distanceMatrix(
      nearestValueMatrix.NX(), nearestValueMatrix.NY(), kMissingDistanceValue);
  NFmiGrid grid(theAreaPtr.get(),
                static_cast<unsigned long>(nearestValueMatrix.NX()),
                static_cast<unsigned long>(nearestValueMatrix.NY()));
  for (const auto& infoIter : theInfoVector)
  {
    // data ei saa olla hiladataa, eikä ns. laivadataa (lokaatio muuttuu ajan myötä ja lat/lon
    // arvot ovat erillisiä parametreja)
    if (infoIter->IsGrid() || NFmiFastInfoUtils::IsInfoShipTypeData(*infoIter))
      continue;
    NFmiMetTime wantedTime(theCalculationParams.itsTime);
    if (theTimePeekInHours)
    {  // jos halutaan kurkata ajassa eteen/taakse, tehdään ajan asetus tässä
      long changeByMinutesValue = FmiRound(theTimePeekInHours * 60);
      wantedTime.ChangeByMinutes(changeByMinutesValue);
    }
    if (infoIter->Time(wantedTime))
      SetNearestStationValues(
          theLevel, infoIter, theAreaPtr, grid, distanceMatrix, nearestValueMatrix);
  }
  return nearestValueMatrix;
}
}  // namespace

void NFmiNearestObsValue2GridMask::DoNearestValueGriddingCheck(
    const NFmiCalculationParams &theCalculationParams)
{
  if (itsLastCalculatedTime != theCalculationParams.itsTime)
  {
    WriteLock lock(*itsCacheMutex);  // tästä saa edetä vain yksi säie kerrallaan, eli joku joka
                                     // ehtii, laskee cache-matriisin ja asettaa sen
                                     // itsCurrentGriddedStationData:n arvoksi, muut sitten vain
                                     // käyttävät sitä

    // katsotaanko löytyykö valmiiksi laskettua hilaa halutulle ajalle
    auto it = itsNearestObsValuesData->find(theCalculationParams.itsTime);
    if (it != itsNearestObsValuesData->end())
      itsCurrentNearestObsValuesData = &((*it).second);
    else
    {
      // lasketaan halutun ajan hila
      if (itsGriddingHelper && itsAreaPtr.get())
      {
        // otetaan argumenttina annettu arvo aika hyppäykseen
        float timePeekInHours = itsArgumentVector[0];  // kuinka paljon kurkataan ajassa
                                                       // eteen/taakse kun arvoa haetaan tähän
                                                       // ajanhetkeen

        std::shared_ptr<NFmiDrawParam> drawParam(
            new NFmiDrawParam(itsDataIdent, itsLevel, 0, itsDataType));
        std::vector<std::shared_ptr<NFmiFastQueryInfo> > infoVector;  // tähän haetaan
                                                                        // tarvittavat datat
                                                                        // (synopin tapauksessa
                                                                        // mahdollisesti lista)
        itsGriddingHelper->MakeDrawedInfoVectorForMapView(infoVector, drawParam, itsAreaPtr);
        NFmiDataMatrix<float> nearestValueData = ::CalcNearestValueMatrix(itsLevel,
                                                                          theCalculationParams,
                                                                          itsResultGridSize,
                                                                          infoVector,
                                                                          itsAreaPtr,
                                                                          timePeekInHours);
        std::pair<DataCache::iterator, bool> insertResult = itsNearestObsValuesData->insert(
            std::make_pair(theCalculationParams.itsTime, nearestValueData));
        if (insertResult.second)
          itsCurrentNearestObsValuesData = &((*insertResult.first).second);
        else
          itsCurrentNearestObsValuesData = nullptr;
      }
    }
    itsLastCalculatedTime = theCalculationParams.itsTime;
  }
}
// ****************************************************************************
// *************** NFmiNearestObsValue2GridMask *******************************
// ****************************************************************************

// ****************************************************************************
// *************** NFmiLastTimeValueMask **************************************
// ****************************************************************************

NFmiLastTimeValueMask::NFmiLastTimeValueMask(Type theMaskType,
                                             NFmiInfoData::Type theDataType,
                                             const std::shared_ptr<NFmiFastQueryInfo>& theInfo,
                                             int theArgumentCount,
                                             unsigned long thePossibleMetaParamId)
    : NFmiStation2GridMask(theMaskType, theDataType, theInfo, thePossibleMetaParamId),
      itsLastTimeOfData(NFmiMetTime::gMissingTime)
{
  itsFunctionArgumentCount = theArgumentCount;
}

NFmiLastTimeValueMask::~NFmiLastTimeValueMask() = default;

NFmiLastTimeValueMask::NFmiLastTimeValueMask(const NFmiLastTimeValueMask& theOther) = default;

NFmiAreaMask *NFmiLastTimeValueMask::Clone() const
{
  return new NFmiLastTimeValueMask(*this);
}

double NFmiLastTimeValueMask::Value(const NFmiCalculationParams &theCalculationParams,
                                    bool fUseTimeInterpolationAlways)
{
  NFmiCalculationParams calculationParams(theCalculationParams);
  calculationParams.itsTime = itsLastTimeOfData;
  if (itsInfo->IsGrid())
  {
    // Hiladatan laskut hoidataan NFmiInfoAreaMask::Value:ssa, joka hanskaa mm. tuulen
    // meta-parametrit
    return NFmiInfoAreaMask::Value(calculationParams, fUseTimeInterpolationAlways);
  }

  // Havainto data menee hilaus-funktioiden kautta ja niille ei laiteta toistaiseksi tuulen
  // meta-parametri tukea
  return NFmiStation2GridMask::Value(calculationParams, fUseTimeInterpolationAlways);
}

void NFmiLastTimeValueMask::SetGriddingHelpers(NFmiArea *theArea,
                                               NFmiGriddingHelperInterface *theGriddingHelper,
                                               const NFmiPoint &theStation2GridSize,
                                               float theObservationRadiusInKm,
                                               bool useCalculationPoints)
{
  NFmiStation2GridMask::SetGriddingHelpers(theArea,
                                           theGriddingHelper,
                                           theStation2GridSize,
                                           theObservationRadiusInKm,
                                           useCalculationPoints);
  itsLastTimeOfData = FindLastTime();
}

NFmiMetTime NFmiLastTimeValueMask::FindLastTime()
{
  if (itsInfo->IsGrid())
  {
    // Asetetaan info viimeiseen aikaa ja otetaan sen aikaindeksi talteen
    itsInfo->LastTime();
    itsLastTimeIndex = itsInfo->TimeIndex();
    return itsInfo->Time();
  }

  // Editorin ulkopuolella (esim. qdscript) ei ole hilausapuria, eikä siten havaintodatojakaan
  if (itsGriddingHelper == nullptr)
    return NFmiMetTime::gMissingTime;

  std::shared_ptr<NFmiDrawParam> drawParam(
      new NFmiDrawParam(itsDataIdent, itsLevel, 0, itsDataType));
  // tähän haetaan tarvittavat datat (synopin tapauksessa mahdollisesti lista)
  std::vector<std::shared_ptr<NFmiFastQueryInfo> > infoVector;
  itsGriddingHelper->MakeDrawedInfoVectorForMapView(infoVector, drawParam, itsAreaPtr);
  if (!infoVector.empty())
  {
    // Käytetään prioriteetti 1 infoa (se mikä on ensimmäisena vektorissa) pohjadatatna ja siitä
    // otetaan haluttu aika
    return infoVector[0]->TimeDescriptor().LastTime();
  }
  return NFmiMetTime::gMissingTime;
}

// ****************************************************************************
// *************** NFmiLastTimeValueMask **************************************
// ****************************************************************************

// ****************************************************************************
// *************** NFmiStation2GridTimeShiftMask ******************************
// ****************************************************************************

NFmiStation2GridTimeShiftMask::NFmiStation2GridTimeShiftMask(
    Type theMaskType,
    NFmiInfoData::Type theDataType,
    const std::shared_ptr<NFmiFastQueryInfo>& theInfo,
    float theTimeOffsetInHours,
    unsigned long thePossibleMetaParamId)
    : NFmiStation2GridMask(theMaskType, theDataType, theInfo, thePossibleMetaParamId),
      itsTimeOffsetInHours(theTimeOffsetInHours),
      itsChangeByMinutesValue(boost::math::lround(theTimeOffsetInHours * 60.F))
{
}

NFmiStation2GridTimeShiftMask::~NFmiStation2GridTimeShiftMask() = default;

NFmiStation2GridTimeShiftMask::NFmiStation2GridTimeShiftMask(
    const NFmiStation2GridTimeShiftMask& theOther) = default;

NFmiAreaMask *NFmiStation2GridTimeShiftMask::Clone() const
{
  return new NFmiStation2GridTimeShiftMask(*this);
}

double NFmiStation2GridTimeShiftMask::Value(const NFmiCalculationParams &theCalculationParams,
                                            bool fUseTimeInterpolationAlways)
{
  return NFmiStation2GridMask::Value(GetUsedCalculationParams(theCalculationParams),
                                     fUseTimeInterpolationAlways);
}

NFmiCalculationParams NFmiStation2GridTimeShiftMask::GetUsedCalculationParams(
    const NFmiCalculationParams& theCalculationParams) const
{
  NFmiCalculationParams usedCalculationParams = theCalculationParams;
  usedCalculationParams.itsTime.ChangeByMinutes(itsChangeByMinutesValue);
  return usedCalculationParams;
}

// ****************************************************************************
// *************** NFmiStation2GridTimeShiftMask ******************************
// ****************************************************************************
