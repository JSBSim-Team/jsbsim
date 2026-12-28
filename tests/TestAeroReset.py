# TestAeroReset.py
#
# Check that a reset keeps the settings that FGAerodynamics reads from the
# aircraft definition, so that an aircraft flies the same before and after a
# reset.
#
# Copyright (c) 2026 Kevin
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

from JSBSim_utils import JSBSimTestCase, RunTest


class TestAeroReset(JSBSimTestCase):
    def fly(self, fdm, properties, steps):
        trajectory = [[fdm[p] for p in properties]]
        for _ in range(steps):
            fdm.run()
            trajectory.append([fdm[p] for p in properties])
        return trajectory

    def check_reset(self, aircraft, ic, properties, steps):
        fdm = self.create_fdm()
        fdm.load_model(aircraft)
        for name, value in ic.items():
            fdm[name] = value
        fdm.run_ic()
        ref = self.fly(fdm, properties, steps)

        fdm.reset_to_initial_conditions(0)
        trajectory = self.fly(fdm, properties, steps)
        for step, (state, ref_state) in enumerate(zip(trajectory, ref)):
            self.assertEqual(state, ref_state, msg=f'step {step}')
        return ref

    def test_reference_point_shift(self):
        # <aero_ref_pt_shift_x> moves the aerodynamic reference point of the
        # Concorde back by more than half a chord.
        self.check_reset('Concorde', {'ic/h-sl-ft': 30000., 'ic/vc-kts': 350.},
                         ['moments/m-aero-lbsft', 'attitude/theta-deg',
                          'position/h-sl-ft'], 240)

    def test_stall_hysteresis(self):
        # <hysteresis_limits> keeps the Cessna 172 stalled from 0.36 rad until
        # its angle of attack is below 0.09 rad.
        ref = self.check_reset('c172p', {'ic/h-sl-ft': 5000., 'ic/vc-kts': 50.,
                                         'ic/alpha-deg': 25.},
                               ['aero/stall-hyst-norm', 'aero/alpha-rad',
                                'forces/fwz-aero-lbs'], 240)
        # Check that the aircraft has been stalled between the 2 limits.
        self.assertTrue(any(stalled == 1.0 and 0.09 < alpha < 0.36
                            for stalled, alpha, _ in ref))


RunTest(TestAeroReset)
