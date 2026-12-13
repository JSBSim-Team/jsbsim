# TestTurbulenceWindAxes.py
#
# Check that the Milspec and Tustin turbulence is laid along the mean wind
# whatever way it blows: MIL-F-8785C takes u_g along the relative mean wind
# vector and w_g vertical, so the same random draws must give the same
# turbulence in wind axes for a wind toward any heading.
#
# Copyright (c) 2026 Alexander Kalmykov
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

import math

from JSBSim_utils import JSBSimTestCase, RunTest


class TestTurbulenceWindAxes(JSBSimTestCase):
    MILSPEC, TUSTIN = 3, 4  # enum tType in FGWinds.h
    SEVERITY = 6  # "severe" in the table of FGWinds.h
    WIND_FPS = 33  # chosen: as TestTurbulenceHeight
    H_AGL_FT = 500  # chosen: in the low altitude model, where u_g follows the mean wind
    SEED = 7  # chosen: the seed of JSBSim issue #1564
    # Chosen: 1 second at the default 120 Hz. Regression test: check that the wind is initialized prior to the turbulence computation.
    STEPS = 120
    OBLIQUE_TOWARD_DEG = (45, 225)  # chosen: along and across swap at 45 degrees off an axis
    EAST_DEG = 90
    # Measured: at most 1.5e-11 ft/s and 2.2e-12 rad/s apart once fixed, 0.04 ft/s at the first step before.
    TOLERANCE_FPS = 1e-9
    TOLERANCE_RAD_SEC = 1e-9

    def testTurbulenceFollowsTheWind(self):
        for turb_type in (self.MILSPEC, self.TUSTIN):
            toward_north = self.flyInWind(turb_type, 0, self.WIND_FPS, 0)
            for toward_deg in self.OBLIQUE_TOWARD_DEG:
                heading = math.radians(toward_deg)
                with self.subTest(turb_type=turb_type, toward_deg=toward_deg):
                    self.assertSameTrace(self.flyInWind(turb_type, toward_deg, self.WIND_FPS*math.cos(heading),
                                                        self.WIND_FPS*math.sin(heading)), toward_north)

    def testWindWithoutNorthComponent(self):
        # A wind with no north component sets the wind heading too.
        toward_north = self.flyInWind(self.MILSPEC, 0, self.WIND_FPS, 0)
        self.assertSameTrace(self.flyInWind(self.MILSPEC, self.EAST_DEG, 0.0, self.WIND_FPS), toward_north)

    def assertSameTrace(self, trace, expected):
        for axis in range(len(expected[0])):
            self.assertTrue(any(sample[axis] != 0.0 for sample in expected), f'no turbulence on axis {axis}')
        tolerances = (self.TOLERANCE_FPS,)*3 + (self.TOLERANCE_RAD_SEC,)*3
        for step, (sample, expected_sample) in enumerate(zip(trace, expected)):
            for axis, (value, expected_value, tolerance) in enumerate(zip(sample, expected_sample, tolerances)):
                self.assertAlmostEqual(value, expected_value, delta=tolerance, msg=f'step {step} axis {axis}')

    def flyInWind(self, turb_type, toward_deg, north_fps, east_fps):
        fdm = self.create_fdm()
        fdm.load_model('ball')
        fdm['ic/h-agl-ft'] = self.H_AGL_FT
        # The body aligns with the wind, so its turbulent rates must match too.
        fdm['ic/psi-true-deg'] = toward_deg
        fdm.run_ic()
        # Held still: the Earth's rotation pushes a falling ball east, which changes the airspeed the filters
        # see by a different amount for each wind heading.
        fdm['forces/hold-down'] = 1

        fdm['atmosphere/randomseed'] = self.SEED
        fdm['atmosphere/turbulence/milspec/severity'] = self.SEVERITY
        fdm['atmosphere/turbulence/milspec/windspeed_at_20ft_AGL-fps'] = self.WIND_FPS
        fdm['atmosphere/turb-type'] = turb_type
        fdm['atmosphere/wind-north-fps'] = north_fps
        fdm['atmosphere/wind-east-fps'] = east_fps

        heading = math.radians(toward_deg)
        cos_h, sin_h = math.cos(heading), math.sin(heading)
        trace = []
        for _ in range(self.STEPS):
            fdm.run()
            north, east = fdm['atmosphere/turb-north-fps'], fdm['atmosphere/turb-east-fps']
            trace.append((north*cos_h + east*sin_h, -north*sin_h + east*cos_h, fdm['atmosphere/turb-down-fps'],
                          *(fdm[f'atmosphere/{axis}-turb-rad_sec'] for axis in 'pqr')))
        return trace

RunTest(TestTurbulenceWindAxes)
