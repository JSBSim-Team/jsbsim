# TestTurboProp.py
#
# Regression tests for the turboprop engine model.
#
# Copyright (c) 2016 Bertrand Coconnier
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

import shutil
import xml.etree.ElementTree as et
import pandas as pd
from JSBSim_utils import JSBSimTestCase, RunTest, isDataMatching, FindDifferences


class TestTurboProp(JSBSimTestCase):
    def testEnginePowerVC(self):
        # Check that the same results are obtained whether the engine power
        # velocity correction is given in a <table> or <function>
        fdm = self.create_fdm()
        fdm.load_script(self.sandbox.path_to_jsbsim_file('scripts',
                                                         'L4102.xml'))
        fdm.run_ic()

        while fdm.run():
            pass

        # Kill the fdm so that Windows do not block further access to L410.csv.
        fdm = None
        self.delete_fdm()

        ref = pd.read_csv('L410.csv', index_col=0)

        tree = et.parse(self.sandbox.path_to_jsbsim_file('engine',
                                                         'engtm601.xml'))
        # Modify the engine definition to use a <function> rather than a
        # <table> component.
        root = tree.getroot()
        engPowVC_tag = root.find("table/[@name='EnginePowerVC']")
        root.remove(engPowVC_tag)
        del engPowVC_tag.attrib['name']
        func_engPowVC = et.SubElement(root, 'function')
        func_engPowVC.attrib['name'] = 'EnginePowerVC'
        func_engPowVC.append(engPowVC_tag)
        tree.write('engtm601.xml')

        # Copy the propeller file.
        shutil.copy(self.sandbox.path_to_jsbsim_file('engine', 'vrtule2.xml'),
                    '.')
        self.sandbox.delete_csv_files()

        fdm = self.create_fdm()
        fdm.set_engine_path('.')
        fdm.load_script(self.sandbox.path_to_jsbsim_file('scripts',
                                                         'L4102.xml'))
        fdm.run_ic()

        while fdm.run():
            pass

        current = pd.read_csv('L410.csv', index_col=0)

        # Check the data are matching i.e. the time steps are the same between
        # the two data sets and that the output data are also the same.
        self.assertTrue(isDataMatching(ref, current))

        # Find all the data that are differing by more than 1E-5 between the
        # two data sets.
        diff = FindDifferences(ref, current, 0.0)
        self.longMessage = True
        self.assertEqual(len(diff), 0, msg='\n'+diff.to_string())

    def testReset(self):
        # Check that a reset stops the engine and cools it down so that the same
        # start sequence gives the same results before and after a reset.
        outputs = [f'propulsion/engine/{name}'
                   for name in ('n1', 'itt-c', 'engtemp-c', 'power-hp',
                                'combustion_efficiency')]
        fdm = self.create_fdm()
        fdm.load_model('DHC6')
        fdm.run_ic()

        def start_engine():
            history = []
            fdm.run()
            fdm['propulsion/starter_cmd'] = 1
            while fdm.get_sim_time() < 30.0:
                # Open the fuel once the starter has brought N1 above 15%
                if fdm['propulsion/engine/n1'] > 15.5:
                    fdm['propulsion/cutoff_cmd'] = 0
                fdm.run()
                history.append([fdm[name] for name in outputs])
            self.assertEqual(fdm['propulsion/engine/set-running'], 1.0)
            return history

        ref = start_engine()
        fdm.reset_to_initial_conditions(0)
        self.assertEqual(fdm['propulsion/engine/n1'], 0.0)
        current = start_engine()
        self.assertEqual(len(current), len(ref))
        for step, (state, ref_state) in enumerate(zip(current, ref)):
            for name, value, ref_value in zip(outputs, state, ref_state):
                self.assertAlmostEqual(value, ref_value, delta=1E-4,
                                       msg=f'{name} at step {step}')

        # The engine does not start without the starter, hence neither does it
        # after a reset.
        fdm.reset_to_initial_conditions(0)
        fdm.run()
        fdm['propulsion/cutoff_cmd'] = 0
        while fdm.get_sim_time() < 5.0:
            fdm.run()
            self.assertEqual(fdm['propulsion/engine/set-running'], 0.0)

RunTest(TestTurboProp)
