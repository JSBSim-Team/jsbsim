# Declare the tests to CTest so that they can be executed by 'make test'
set(PYTHON_TESTS ResetOutputFiles
                 TestOutputSocketName
                 TestICOverride
                 RunCheckCases
                 TestModelLoading
                 TestActuator
                 TestGustReset
                 TestPointMassInertia
                 CheckMomentsUpdate
                 TestFuelTanksInertia
                 TestInputSocket
                 TestInitialConditions
                 CheckScripts
                 CheckAircrafts
                 CheckOutputRate
                 TestAccelerometer
                 CheckDebugLvl
                 TestPythonDefaultLoggerFiltering
                 TestTurbulenceRandomSeed
                 TestCosineGust
                 TestTurbulenceGustStop
                 TestTurbulenceTustin
                 TestTurbulenceWindAxes
                 TestScriptOutput
                 TestScriptCheck
                 CheckSimTimeReset
                 TestHoldDown
                 CheckTrim
                 TestChannelRate
                 TestC310WingLeveler
                 TestWaypoint
                 TestSuspend
                 TestLGearSteer
                 TestAeroFuncOutput
                 TestKinematic
                 TestTurboProp
                 TestEngineIndexedProps
                 TestExternalReactions
                 TestTurbine
                 TestAeroFuncFrame
                 TestTemplateFunctions
                 TestDensityAltitude
                 TestPressureAltitude
                 test_fpectl
                 TestStdAtmosphere
                 TestMiscellaneous
                 TestGndReactions
                 TestIntegrators
                 TestSwitch
                 TestGain
                 TestDeadBand
                 TestFilter
                 TestFunctions
                 TestDistributor
                 TestMagnetometer
                 TestLinearization
                 TestLinearActuator
                 TestPlanet
                 TestLighterThanAir
                 TestUnusableFuel
                 TestSensorRandomSeed
                 TestPQRdot
                 TestThrusterReset
                 TestMassChangeOnGround
                 TestBrushlessDCMotor
                 TestTumblingBody)

foreach(test ${PYTHON_TESTS})
  add_test(NAME ${test}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/${test}.py)
endforeach()

# This test runs the JSBSim executable, whose location depends on the generator.
add_test(NAME TestPathOverrides
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/TestPathOverrides.py
    $<TARGET_FILE:JSBSim>)
