#include <memory>
#include <sstream>

#include <cxxtest/TestSuite.h>
#include <FGFDMExec.h>
#include <models/FGFCS.h>
#include <models/flight_control/FGFCSComponent.h>
#include "TestUtilities.h"

using namespace JSBSim;

class DelayTestComponent : public FGFCSComponent
{
public:
  DelayTestComponent(FGFCS* fcs, Element* element)
    : FGFCSComponent(fcs, element)
  {}

  unsigned int GetDelayFrames() const { return delay; }

  double Step(double value) {
    Output = value;
    if (delay != 0) Delay();
    return GetOutput();
  }
};

class DelayFixture
{
public:
  explicit DelayFixture(const std::string& xml)
    : element(readFromXML(xml))
  {
    fdmex.Setdt(0.125);
    component = std::make_unique<DelayTestComponent>(fdmex.GetFCS().get(), element.ptr());
  }

  FGFDMExec fdmex;
  Element_ptr element;
  std::unique_ptr<DelayTestComponent> component;
};

class FGFCSComponentTest : public CxxTest::TestSuite
{
public:
  ~FGFCSComponentTest() {
    JSBSim::FGJSBBase::debug_lvl = 0;
  }

  void testConstructor() {
    DelayFixture noDelay("<switch name=\"test/no-delay\"/>");
    DelayFixture frames("<switch name=\"test/frames\"><delay type=\"frames\">2</delay></switch>");
    DelayFixture time("<switch name=\"test/time\"><delay type=\"time\">0.25</delay></switch>");
    DelayFixture defaultTime("<switch name=\"test/default\"><delay>0.25</delay></switch>");
    DelayFixture shortTime("<switch name=\"test/short\"><delay type=\"time\">0.0625</delay></switch>");

    TS_ASSERT_EQUALS(noDelay.component->GetName(), "test/no-delay");
    TS_ASSERT_EQUALS(noDelay.component->GetType(), "SWITCH");
    TS_ASSERT_EQUALS(noDelay.component->GetOutput(), 0.0);
    TS_ASSERT_EQUALS(noDelay.component->GetDelayFrames(), 0U);
    TS_ASSERT_EQUALS(frames.component->GetDelayFrames(), 2U);
    TS_ASSERT_EQUALS(time.component->GetDelayFrames(), 2U);
    TS_ASSERT_EQUALS(defaultTime.component->GetDelayFrames(), 2U);
    TS_ASSERT_EQUALS(shortTime.component->GetDelayFrames(), 0U);
  }

  void testNoDelay() {
    DelayFixture absent("<switch name=\"test/absent\"/>");
    DelayFixture zero("<switch name=\"test/zero\"><delay type=\"frames\">0</delay></switch>");
    DelayFixture shortTime("<switch name=\"test/short\"><delay type=\"time\">0.0625</delay></switch>");

    for (int frame = 1; frame <= 5; ++frame) {
      TS_ASSERT_EQUALS(absent.component->Step(frame), frame);
      TS_ASSERT_EQUALS(zero.component->Step(frame), frame);
      TS_ASSERT_EQUALS(shortTime.component->Step(frame), frame);
    }
  }

  void testFrameDelays() {
    DelayFixture one("<switch name=\"test/one\"><delay type=\"frames\">1</delay></switch>");
    DelayFixture two("<switch name=\"test/two\"><delay type=\"frames\">2</delay></switch>");
    DelayFixture three("<switch name=\"test/three\"><delay type=\"frames\">3</delay></switch>");

    // Issue #1573: each configured delay must be measured in complete frames.
    for (int frame = 1; frame <= 8; ++frame) {
      TS_ASSERT_EQUALS(one.component->Step(frame), frame > 1 ? frame - 1 : 0);
      TS_ASSERT_EQUALS(two.component->Step(frame), frame > 2 ? frame - 2 : 0);
      TS_ASSERT_EQUALS(three.component->Step(frame), frame > 3 ? frame - 3 : 0);
    }
  }

  void testTimeDelays() {
    DelayFixture explicitTime("<switch name=\"test/explicit\"><delay type=\"time\">0.25</delay></switch>");
    DelayFixture defaultTime("<switch name=\"test/default\"><delay>0.25</delay></switch>");

    for (int frame = 1; frame <= 5; ++frame) {
      const int expected = frame > 2 ? frame - 2 : 0;
      TS_ASSERT_EQUALS(explicitTime.component->Step(frame), expected);
      TS_ASSERT_EQUALS(defaultTime.component->Step(frame), expected);
    }
  }

  void testResetClearsDelayHistory() {
    DelayFixture fixture("<switch name=\"test/reset\"><delay type=\"frames\">2</delay></switch>");
    fixture.component->Step(10.0);
    fixture.component->Step(20.0);
    fixture.component->ResetPastStates();

    TS_ASSERT_EQUALS(fixture.component->Step(30.0), 0.0);
    TS_ASSERT_EQUALS(fixture.component->Step(40.0), 0.0);
    TS_ASSERT_EQUALS(fixture.component->Step(50.0), 30.0);
  }

  void testTrimBypassesDelayAndFillsHistory() {
    DelayFixture fixture("<switch name=\"test/trim\"><delay type=\"frames\">3</delay></switch>");
    fixture.component->Step(10.0);
    fixture.fdmex.SetTrimStatus(true);
    TS_ASSERT_EQUALS(fixture.component->Step(20.0), 20.0);
    TS_ASSERT_EQUALS(fixture.component->Step(30.0), 30.0);
    fixture.fdmex.SetTrimStatus(false);

    TS_ASSERT_EQUALS(fixture.component->Step(40.0), 30.0);
    TS_ASSERT_EQUALS(fixture.component->Step(50.0), 30.0);
    TS_ASSERT_EQUALS(fixture.component->Step(60.0), 30.0);
    TS_ASSERT_EQUALS(fixture.component->Step(70.0), 40.0);
  }
};
