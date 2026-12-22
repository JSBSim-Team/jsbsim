#include <sstream>

#include <cxxtest/TestSuite.h>
#include <FGFDMExec.h>
#include <models/propulsion/FGTank.h>
#include "TestUtilities.h"

using namespace JSBSim;

class TankFixture
{
public:
  TankFixture()
    : element(readFromXML("<tank type=\"FUEL\" name=\"test\">"
                          "  <location unit=\"IN\"><x>0</x><y>0</y><z>0</z></location>"
                          "  <capacity unit=\"LBS\">100</capacity>"
                          "  <contents unit=\"LBS\">60</contents>"
                          "  <density unit=\"LBS/GAL\">5</density>"
                          "  <unusable-volume unit=\"GAL\">2</unusable-volume>"
                          "  <radius unit=\"IN\">12</radius>"
                          "</tank>")),
      tank(&fdmex, element.ptr(), 0)
  {}

  FGFDMExec fdmex;
  Element_ptr element;
  FGTank tank;
};

class FGTankTest : public CxxTest::TestSuite
{
public:
  ~FGTankTest() {
    JSBSim::FGJSBBase::debug_lvl = 0;
  }

  void testConstructor() {
    TankFixture fixture;
    const auto& tank = fixture.tank;

    TS_ASSERT_EQUALS(tank.GetType(), FGTank::ttFUEL);
    TS_ASSERT_EQUALS(tank.GetCapacity(), 100.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 60.0);
    TS_ASSERT_EQUALS(tank.GetUnusable(), 10.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 60.0);
    TS_ASSERT(tank.GetIxx() > 0.0);
  }

  void testDrainWithinAvailableContents() {
    TankFixture fixture;
    auto& tank = fixture.tank;
    const double initialInertia = tank.GetIxx();

    TS_ASSERT_EQUALS(tank.Drain(0.0), 60.0);
    TS_ASSERT_EQUALS(tank.Drain(30.0), 30.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 30.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 30.0);
    TS_ASSERT_DELTA(tank.GetIxx(), initialInertia / 2.0, 1E-12);
    TS_ASSERT_DELTA(tank.GetIyy(), initialInertia / 2.0, 1E-12);
    TS_ASSERT_DELTA(tank.GetIzz(), initialInertia / 2.0, 1E-12);
  }

  void testDrainToUnusableContents() {
    TankFixture fixture;
    auto& tank = fixture.tank;

    TS_ASSERT_EQUALS(tank.Drain(50.0), 10.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 10.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 10.0);
    TS_ASSERT_EQUALS(tank.Drain(1.0), 10.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 10.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 10.0);
  }

  void testDrainBeyondAvailableContents() {
    TankFixture fixture;
    auto& tank = fixture.tank;
    const double initialInertia = tank.GetIxx();

    TS_ASSERT_EQUALS(tank.Drain(100.0), 10.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 10.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 10.0);
    TS_ASSERT_DELTA(tank.GetIxx(), initialInertia / 6.0, 1E-12);

    tank.SetContents(5.0);
    TS_ASSERT_EQUALS(tank.Drain(1.0), 5.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 5.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 5.0);
  }

  void testDrainEmptyWithoutUnusableFuel() {
    TankFixture fixture;
    auto& tank = fixture.tank;
    tank.SetUnusableVolume(0.0);

    TS_ASSERT_EQUALS(tank.Drain(60.0), 0.0);
    TS_ASSERT_EQUALS(tank.Drain(1.0), 0.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 0.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 0.0);
    TS_ASSERT_EQUALS(tank.GetIxx(), 0.0);
  }

  void testFillWithinCapacity() {
    TankFixture fixture;
    auto& tank = fixture.tank;
    const double initialInertia = tank.GetIxx();

    TS_ASSERT_EQUALS(tank.Fill(0.0), 0.0);
    TS_ASSERT_EQUALS(tank.Fill(30.0), 0.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 90.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 90.0);
    TS_ASSERT_DELTA(tank.GetIxx(), initialInertia * 1.5, 1E-12);
    TS_ASSERT_DELTA(tank.GetIyy(), initialInertia * 1.5, 1E-12);
    TS_ASSERT_DELTA(tank.GetIzz(), initialInertia * 1.5, 1E-12);
  }

  void testFillToAndBeyondCapacity() {
    TankFixture fixture;
    auto& tank = fixture.tank;
    const double initialInertia = tank.GetIxx();

    TS_ASSERT_EQUALS(tank.Fill(40.0), 0.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 100.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 100.0);
    TS_ASSERT_EQUALS(tank.Fill(15.0), 15.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 100.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 100.0);

    TS_ASSERT_EQUALS(tank.Drain(20.0), 80.0);
    TS_ASSERT_EQUALS(tank.Fill(30.0), 10.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 100.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 100.0);
    TS_ASSERT_DELTA(tank.GetIxx(), initialInertia * 100.0 / 60.0, 1E-12);
  }

  void testFillEmptyTank() {
    TankFixture fixture;
    auto& tank = fixture.tank;
    tank.SetUnusableVolume(0.0);
    tank.Drain(60.0);

    TS_ASSERT_EQUALS(tank.Fill(25.0), 0.0);
    TS_ASSERT_EQUALS(tank.GetContents(), 25.0);
    TS_ASSERT_EQUALS(tank.GetPctFull(), 25.0);
    TS_ASSERT(tank.GetIxx() > 0.0);
  }
};
