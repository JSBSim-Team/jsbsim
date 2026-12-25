# TestFCSReset.py
#
# Check that a reset clears the internal states of actuators, sensors and linear
# actuators so that the same inputs give the same outputs before and after a
# reset.
#
# Copyright (c) 2026 alpargarib
#
# This program is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License as published by the Free Software
# Foundation; either version 3 of the License, or (at your option) any later
# version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
# FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more
# details.
#
# You should have received a copy of the GNU General Public License along with
# this program; if not, see <http://www.gnu.org/licenses/>
#

from JSBSim_utils import JSBSimTestCase, FlightModel, RunTest


class TestFCSReset(JSBSimTestCase):
    def setUp(self):
        JSBSimTestCase.setUp(self)
        tripod = FlightModel(self, 'tripod')
        tripod.include_system_test_file('fcs_reset.xml')
        self.fdm = tripod.start()

    def run_steps(self, prop):
        outputs = [self.fdm[prop]]
        for i in range(800):
            self.fdm['test/input'] = 1.0 if i < 400 else -1.0
            self.fdm['test/angle'] = i % 360
            self.fdm.run()
            outputs.append(self.fdm[prop])
        return outputs

    def check_reset(self, prop):
        ref = self.run_steps(prop)
        self.assertNotEqual(ref[0], ref[-1])

        self.fdm['test/input'] = 1.0
        self.fdm['test/angle'] = 0.0
        self.fdm.reset_to_initial_conditions(0)

        for step, (v, v_ref) in enumerate(zip(self.run_steps(prop), ref)):
            self.assertAlmostEqual(v, v_ref, msg=f'step {step}')

    def test_actuator_lag(self):
        self.check_reset('test/actuator-lag')

    def test_actuator_rate_limit(self):
        self.check_reset('test/actuator-rate-limit')

    def test_actuator_hysteresis(self):
        self.check_reset('test/actuator-hysteresis')

    def test_sensor_drift(self):
        self.check_reset('test/sensor-drift')

    def test_linear_actuator(self):
        self.check_reset('test/linear-actuator')

    def test_linear_actuator_lag(self):
        self.check_reset('test/linear-actuator-lag')


RunTest(TestFCSReset)
