# TestPathOverrides.py
#
# Test the --aircraft-path, --engine-path, --systems-path and --init-path
# options of the JSBSim executable.
#
# The executable is given as the first command line argument.
#
# Copyright (c) 2026 Richard Harrison
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option) any
# later version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
# FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more
# details.
#
# You should have received a copy of the GNU General Public License along with
# this program.  If not, see <http://www.gnu.org/licenses/>
#

import os
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as et
from JSBSim_utils import JSBSimTestCase, RunTest

executable = sys.argv[1]


class TestPathOverrides(JSBSimTestCase):
    def setUp(self):
        JSBSimTestCase.setUp(self)

        # A root directory that has none of the standard subdirectories, so
        # that every file has to be found through the overrides. The aircraft
        # files are placed without the model name subdirectory.
        for source, target in ((('aircraft', 'c172x'), 'models'),
                               (('engine',), 'motors'),
                               (('systems',), 'subsystems')):
            shutil.copytree(self.sandbox.path_to_jsbsim_file(*source),
                            self.sandbox('root', target))

        # The initialization file of the --init-path directory has an altitude
        # that tells it apart from the one in the aircraft directory.
        os.makedirs(self.sandbox('root', 'conditions'))
        tree = et.parse(self.sandbox('root', 'models', 'reset01.xml'))
        tree.getroot().find('altitude').text = '7500.0'
        tree.write(self.sandbox('root', 'conditions', 'reset01.xml'))

        with open(self.sandbox('root', 'paths.xml'), 'w') as f:
            f.write('<?xml version="1.0"?>\n'
                    '<runscript name="Path overrides">\n'
                    '  <use aircraft="c172x" initialize="reset01"/>\n'
                    '  <run start="0.0" end="0.1" dt="0.0083333">\n'
                    '    <event name="report">\n'
                    '      <condition> simulation/sim-time-sec ge 0.0 </condition>\n'
                    '      <notify>\n'
                    '        <property>position/h-sl-ft</property>\n'
                    '      </notify>\n'
                    '    </event>\n'
                    '  </run>\n'
                    '</runscript>\n')

    def initial_altitude(self, *options):
        """Run the script and return the altitude it starts at."""
        root = os.path.abspath(self.sandbox('root'))
        result = subprocess.run(
            [executable, '--root=' + root + os.sep,
             '--aircraft-path=models', '--engine-path=motors',
             '--systems-path=subsystems', *options, '--script=paths.xml'],
            cwd=root, capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        altitude = re.search(r'position/h-sl-ft = (\S+)', result.stdout)
        self.assertIsNotNone(altitude, result.stdout + result.stderr)
        return float(altitude.group(1))

    def test_init_file_is_found_in_the_aircraft_path(self):
        self.assertAlmostEqual(self.initial_altitude(), 4000.0, delta=1.0)

    def test_init_path_names_the_init_file_directory(self):
        self.assertAlmostEqual(
            self.initial_altitude('--init-path=conditions'), 7500.0, delta=1.0)


RunTest(TestPathOverrides)
