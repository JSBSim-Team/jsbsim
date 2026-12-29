#include <sstream>
#include <stdexcept>

#include <cxxtest/TestSuite.h>
#include <FGFDMExec.h>
#include <models/FGPropulsion.h>
#include <models/propulsion/FGTank.h>
#include "TestUtilities.h"

using namespace JSBSim;

class PropulsionFixture
{
public:
  PropulsionFixture()
    : element(readFromXML("<propulsion>"
                          "  <tank type=\"FUEL\">"
                          "    <location unit=\"IN\"><x>0</x><y>0</y><z>0</z></location>"
                          "    <capacity unit=\"LBS\">130</capacity>"
                          "    <contents unit=\"LBS\">100</contents>"
                          "    <density unit=\"LBS/GAL\">5</density>"
                          "  </tank>"
                          "  <tank type=\"FUEL\">"
                          "    <location unit=\"IN\"><x>0</x><y>0</y><z>0</z></location>"
                          "    <capacity unit=\"LBS\">130</capacity>"
                          "    <contents unit=\"LBS\">0</contents>"
                          "    <density unit=\"LBS/GAL\">5</density>"
                          "  </tank>"
                          "</propulsion>")),
      propulsion(fdmex.GetPropulsion())
  {
    if (!propulsion->Load(element.ptr()))
      throw std::runtime_error("Unable to load propulsion test fixture");
  }

  FGFDMExec fdmex;
  Element_ptr element;
  std::shared_ptr<FGPropulsion> propulsion;
};

class FGPropulsionTest : public CxxTest::TestSuite
{
public:
  ~FGPropulsionTest() {
    JSBSim::FGJSBBase::debug_lvl = 0;
  }

  void testConstructorAndTankSetup() {
    FGFDMExec fdmex;
    auto propulsion = fdmex.GetPropulsion();

    TS_ASSERT_EQUALS(propulsion->GetNumEngines(), 0);
    TS_ASSERT_EQUALS(propulsion->GetNumTanks(), 0);
    TS_ASSERT_EQUALS(propulsion->GetActiveEngine(), -1);
    TS_ASSERT(!propulsion->GetFuelFreeze());

    PropulsionFixture fixture;
    TS_ASSERT_EQUALS(fixture.propulsion->GetNumTanks(), 2);
    TS_ASSERT_EQUALS(fixture.propulsion->GetTank(0)->GetContents(), 100.0);
    TS_ASSERT_EQUALS(fixture.propulsion->GetTank(1)->GetContents(), 0.0);
    TS_ASSERT_EQUALS(fixture.propulsion->GetTank(0)->GetCapacity(), 130.0);
    TS_ASSERT_EQUALS(fixture.propulsion->GetTank(1)->GetCapacity(), 130.0);
  }

  void testTransferBetweenTanks() {
    PropulsionFixture fixture;
    auto propulsion = fixture.propulsion;
    auto source = propulsion->GetTank(0);
    auto target = propulsion->GetTank(1);

    TS_ASSERT_EQUALS(propulsion->Transfer(0, 1, 20.0), 0.0);
    TS_ASSERT_EQUALS(source->GetContents(), 80.0);
    TS_ASSERT_EQUALS(target->GetContents(), 20.0);
    TS_ASSERT_EQUALS(source->GetContents() + target->GetContents(), 100.0);
  }

  void testTransferZeroDoesNotChangeContents() {
    PropulsionFixture fixture;
    auto propulsion = fixture.propulsion;

    TS_ASSERT_EQUALS(propulsion->Transfer(0, 1, 0.0), 0.0);
    TS_ASSERT_EQUALS(propulsion->GetTank(0)->GetContents(), 100.0);
    TS_ASSERT_EQUALS(propulsion->GetTank(1)->GetContents(), 0.0);
  }

  void testTransferExactlyAvailableFuelAndThenFromEmptyTank() {
    PropulsionFixture fixture;
    auto propulsion = fixture.propulsion;
    auto source = propulsion->GetTank(0);
    auto target = propulsion->GetTank(1);

    TS_ASSERT_EQUALS(propulsion->Transfer(0, 1, 100.0), 0.0);
    TS_ASSERT_EQUALS(source->GetContents(), 0.0);
    TS_ASSERT_EQUALS(target->GetContents(), 100.0);
    TS_ASSERT_EQUALS(propulsion->Transfer(0, 1, 20.0), 0.0);
    TS_ASSERT_EQUALS(source->GetContents(), 0.0);
    TS_ASSERT_EQUALS(target->GetContents(), 100.0);
  }

  void testTransferLimitedByUnusableFuel() {
    PropulsionFixture fixture;
    auto propulsion = fixture.propulsion;
    auto source = propulsion->GetTank(0);
    auto target = propulsion->GetTank(1);
    source->SetContents(25.0);
    source->SetUnusableVolume(2.0);

    TS_ASSERT_EQUALS(propulsion->Transfer(0, 1, 40.0), 0.0);
    TS_ASSERT_EQUALS(source->GetContents(), 10.0);
    TS_ASSERT_EQUALS(target->GetContents(), 15.0);
    TS_ASSERT_EQUALS(source->GetContents() + target->GetContents(), 25.0);

    TS_ASSERT_EQUALS(propulsion->Transfer(0, 1, 5.0), 0.0);
    TS_ASSERT_EQUALS(source->GetContents(), 10.0);
    TS_ASSERT_EQUALS(target->GetContents(), 15.0);
  }

  void testTransferWhenSourceBelowUnusableFuel() {
    PropulsionFixture fixture;
    auto propulsion = fixture.propulsion;
    auto source = propulsion->GetTank(0);
    source->SetContents(5.0);
    source->SetUnusableVolume(2.0);

    TS_ASSERT_EQUALS(propulsion->Transfer(0, 1, 10.0), 0.0);
    TS_ASSERT_EQUALS(source->GetContents(), 5.0);
    TS_ASSERT_EQUALS(propulsion->GetTank(1)->GetContents(), 0.0);
  }

  void testTransferReturnsTargetOverage() {
    PropulsionFixture fixture;
    auto propulsion = fixture.propulsion;
    auto source = propulsion->GetTank(0);
    auto target = propulsion->GetTank(1);
    target->SetContents(125.0);

    const double overage = propulsion->Transfer(0, 1, 30.0);
    TS_ASSERT_EQUALS(overage, 25.0);
    TS_ASSERT_EQUALS(source->GetContents(), 70.0);
    TS_ASSERT_EQUALS(target->GetContents(), 130.0);
    TS_ASSERT_EQUALS(source->GetContents() + target->GetContents() + overage, 225.0);
  }

  void testRefuelFromExternalSource() {
    PropulsionFixture fixture;
    auto propulsion = fixture.propulsion;

    TS_ASSERT_EQUALS(propulsion->Transfer(-1, 1, 150.0), 20.0);
    TS_ASSERT_EQUALS(propulsion->GetTank(0)->GetContents(), 100.0);
    TS_ASSERT_EQUALS(propulsion->GetTank(1)->GetContents(), 130.0);
  }

  void testDumpToExternalTarget() {
    PropulsionFixture fixture;
    auto propulsion = fixture.propulsion;
    auto source = propulsion->GetTank(0);
    source->SetUnusableVolume(2.0);

    TS_ASSERT_EQUALS(propulsion->Transfer(0, -1, 20.0), 0.0);
    TS_ASSERT_EQUALS(source->GetContents(), 80.0);
    TS_ASSERT_EQUALS(propulsion->Transfer(0, -1, 100.0), 0.0);
    TS_ASSERT_EQUALS(source->GetContents(), 10.0);
    TS_ASSERT_EQUALS(propulsion->GetTank(1)->GetContents(), 0.0);
  }

  void testTransferBetweenExternalEndpoints() {
    PropulsionFixture fixture;
    auto propulsion = fixture.propulsion;

    TS_ASSERT_EQUALS(propulsion->Transfer(-1, -1, 20.0), 0.0);
    TS_ASSERT_EQUALS(propulsion->GetTank(0)->GetContents(), 100.0);
    TS_ASSERT_EQUALS(propulsion->GetTank(1)->GetContents(), 0.0);
  }
};
