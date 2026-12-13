# Test the C310 autopilot wing leveler.
#
# This program is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License as published by the Free Software
# Foundation; either version 3 of the License, or (at your option) any later
# version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
# FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License along with
# this program; if not, see <http://www.gnu.org/licenses/>.

from JSBSim_utils import JSBSimTestCase, CreateFDM, ExecuteUntil, RunTest


class TestC310WingLeveler(JSBSimTestCase):
    def test_levels_wings_in_both_directions(self):
        for bank in (-25.0, 25.0):
            with self.subTest(bank=bank):
                fdm = CreateFDM(self.sandbox)
                self.assertTrue(fdm.load_model('c310'))
                self.assertTrue(fdm.load_ic('reset00', True))
                fdm['ic/h-sl-ft'] = 5000.0
                fdm['ic/vc-kts'] = 150.0
                fdm['ic/phi-deg'] = bank
                self.assertTrue(fdm.run_ic())
                fdm['ap/attitude_hold'] = 1
                self.assertTrue(fdm.run())
                self.assertLess(bank * fdm['ap/aileron_cmd'], 0.0)
                ExecuteUntil(fdm, 2.0)
                self.assertLess(abs(fdm['attitude/phi-deg']), abs(bank))


RunTest(TestC310WingLeveler)
