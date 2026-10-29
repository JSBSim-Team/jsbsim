/*%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

 Module:       FGScript.cpp
 Author:       Jon S. Berndt
 Date started: 12/21/01
 Purpose:      Loads and runs JSBSim scripts.

 ------------- Copyright (C) 1999  Jon S. Berndt (jon@jsbsim.org) -------------

 This program is free software; you can redistribute it and/or modify it under
 the terms of the GNU Lesser General Public License as published by the Free
 Software Foundation; either version 2 of the License, or (at your option) any
 later version.

 This program is distributed in the hope that it will be useful, but WITHOUT
 ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 FOR A PARTICULAR PURPOSE.  See the GNU Lesser General Public License for more
 details.

 You should have received a copy of the GNU Lesser General Public License along
 with this program; if not, write to the Free Software Foundation, Inc., 59
 Temple Place - Suite 330, Boston, MA 02111-1307, USA.

 Further information about the GNU Lesser General Public License can also be
 found on the world wide web at http://www.gnu.org.

FUNCTIONAL DESCRIPTION
--------------------------------------------------------------------------------

This class wraps up the simulation scripting routines.

HISTORY
--------------------------------------------------------------------------------
12/21/01   JSB   Created

%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
COMMENTS, REFERENCES,  and NOTES
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
INCLUDES
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%*/

#include <algorithm>
#include <iomanip>
#include <cmath>

#include "FGScript.h"
#include "FGFDMExec.h"
#include "input_output/FGXMLFileRead.h"
#include "initialization/FGInitialCondition.h"
#include "models/FGInput.h"
#include "math/FGCondition.h"
#include "math/FGFunctionValue.h"
#include "input_output/string_utilities.h"

using namespace std;

namespace {
  // Portable glob matcher supporting '*' (any run, incl. empty) and '?' (one
  // char). Self-contained so this translation unit needs no OS-specific headers.
  bool pattern_match(const string& pattern, const string& str) {
    size_t p = 0, s = 0, star = string::npos, mark = 0;
    while (s < str.size()) {
      if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == str[s])) {
        ++p; ++s;
      } else if (p < pattern.size() && pattern[p] == '*') {
        star = p++; mark = s;
      } else if (star != string::npos) {
        p = star + 1; s = ++mark;
      } else {
        return false;
      }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
  }
}

namespace JSBSim {

/*%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
CLASS IMPLEMENTATION
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%*/

// Constructor

FGScript::FGScript(FGFDMExec* fgex) : FDMExec(fgex),
  TolerancesLoaded(false), CheckFailCount(0), CheckPassCount(0),
  DefaultTolAbs(-1.0), DefaultTolRel(-1.0)
{
  PropertyManager=FDMExec->GetPropertyManager();
  PropertyManager->Tie("simulation/script/checks-passed", this,
                       &FGScript::GetCheckPassCount);
  PropertyManager->Tie("simulation/script/checks-failed", this,
                       &FGScript::GetCheckFailCount);
  PropertyManager->Tie("simulation/script/checks-not-run", this,
                       &FGScript::GetCheckNotRunCount);

  Debug(0);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

FGScript::~FGScript()
{
  unsigned int i, j;

  for (i=0; i<Events.size(); i++) {
    delete Events[i].Condition;
    for (j=0; j<Events[i].Functions.size(); j++)
      delete Events[i].Functions[j];
    for (j=0; j<Events[i].NotifyProperties.size(); j++)
      delete Events[i].NotifyProperties[j];
  }
  Events.clear();

  PropertyManager->Unbind(this);

  Debug(1);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

bool FGScript::LoadScript(const SGPath& script, double default_dT,
                          const SGPath& initfile)
{
  SGPath initialize;
  string aircraft="", prop_name="";
  string notifyPropertyName="";
  Element *element=0, *run_element=0, *event_element=0;
  Element *set_element=0;
  Element *notify_element = 0L, *notify_property_element = 0L;
  double dt = 0.0, value = 0.0;
  FGCondition *newCondition;

  FGXMLFileRead XMLFileRead;
  Element* document = XMLFileRead.LoadXMLDocument(script);

  if (!document) {
    FGLogging log(LogLevel::ERROR);
    log << "File: " << script << " could not be loaded.\n";
    return false;
  }

  if (document->GetName() != string("runscript")) {
    FGXMLLogging log(document, LogLevel::ERROR);
    log << "File: " << script << " is not a script file\n";
    return false;
  }

  ScriptName = document->GetAttributeValue("name");

 // First, find "run" element and set delta T

  run_element = document->FindElement("run");

  if (!run_element) {
    FGXMLLogging log(document, LogLevel::ERROR);
    log << "No \"run\" element found in script.\n";
    return false;
  }

  // Set sim timing

  if (run_element->HasAttribute("start"))
    StartTime = run_element->GetAttributeValueAsNumber("start");
  else
    StartTime = 0.0;
  FDMExec->Setsim_time(StartTime);
  if (run_element->HasAttribute("end")) {
    EndTime   = run_element->GetAttributeValueAsNumber("end");
  } else {
    FGXMLLogging log(run_element, LogLevel::ERROR);
    log << "An end time (duration) for the script must be specified in the script <run> element.\n";
    return false;
  }

  if (default_dT == 0.0)
    dt = run_element->GetAttributeValueAsNumber("dt");
  else {
    dt = default_dT;
    FGLogging log(LogLevel::INFO);
    log << "\nOverriding simulation step size from the command line. New step size is: "
        << default_dT << " seconds (" << 1/default_dT << " Hz)\n\n";
  }

  FDMExec->Setdt(dt);

  // Make sure that the desired time is reached and executed.
  EndTime += 0.99*FDMExec->GetDeltaT();

  // read aircraft and initialization files

  element = document->FindElement("use");
  if (element) {
    aircraft = element->GetAttributeValue("aircraft");
    if (!aircraft.empty()) {
      if (!FDMExec->LoadModel(aircraft))
        return false;
    } else {
      FGXMLLogging log(element, LogLevel::ERROR);
      log << "Aircraft must be specified in use element.\n";
      return false;
    }

    initialize = SGPath::fromLocal8Bit(element->GetAttributeValue("initialize").c_str());
    if (initfile.isNull()) {
      if (initialize.isNull()) {
        FGXMLLogging log(element, LogLevel::ERROR);
        log << "Initialization file must be specified in use element.\n";
        return false;
      }
    } else {
      FGLogging log(LogLevel::INFO);
      log << "\nThe initialization file specified in the script file ("
           << initialize << ") has been overridden with a specified file ("
           << initfile << ").\n";
      initialize = initfile;
    }

  } else {
    FGXMLLogging log(document, LogLevel::ERROR);
    log << "No \"use\" directives in the script file.\n";
    return false;
  }

  auto IC = FDMExec->GetIC();
  if ( ! IC->Load( initialize )) {
    FGLogging log(LogLevel::ERROR);
    log << "Initialization unsuccessful\n";
    return false;
  }

  // Now, read input spec if given.
  element = document->FindElement("input");
  while (element) {
    if (!FDMExec->GetInput()->Load(element))
      return false;

    element = document->FindNextElement("input");
  }

  // Now, read output spec if given.
  element = document->FindElement("output");
  SGPath scriptDir = SGPath(script.dir());
  if (scriptDir.isNull())
    scriptDir = SGPath(".");

  while (element) {
    if (!FDMExec->GetOutput()->Load(element, scriptDir))
      return false;

    element = document->FindNextElement("output");
  }

  // Read local property/value declarations
  int saved_debug_lvl = debug_lvl;
  debug_lvl = 0; // Disable messages
  LocalProperties.Load(run_element, PropertyManager.get(), true);
  debug_lvl = saved_debug_lvl;

  // Read "events" from script

  event_element = run_element->FindElement("event");
  while (event_element) { // event processing

    // Create the event structure
    struct event *newEvent = new struct event();

    // Retrieve the event name if given
    newEvent->Name = event_element->GetAttributeValue("name");

    // Is this event persistent? That is, does it execute every time the
    // condition triggers to true, or does it execute as a one-shot event, only?
    if (event_element->GetAttributeValue("persistent") == string("true")) {
      newEvent->Persistent = true;
    }

    // Does this event execute continuously when triggered to true?
    if (event_element->GetAttributeValue("continuous") == string("true")) {
      newEvent->Continuous = true;
    }

    // Process the conditions
    Element* condition_element = event_element->FindElement("condition");
    if (condition_element) {
      try {
        newCondition = new FGCondition(condition_element, PropertyManager);
      } catch(BaseException& e) {
        FGXMLLogging log(condition_element, LogLevel::ERROR);
        log << LogFormat::RED << e.what() << LogFormat::RESET << "\n\n";
        delete newEvent;
        return false;
      }
      newEvent->Condition = newCondition;
    } else {
      FGXMLLogging log(event_element, LogLevel::ERROR);
      log << "No condition specified in script event " << newEvent->Name << "\n";
      delete newEvent;
      return false;
    }

    // Is there a delay between the time this event is triggered, and when the
    // event actions are executed?

    Element* delay_element = event_element->FindElement("delay");
    if (delay_element)
      newEvent->Delay = event_element->FindElementValueAsNumber("delay");
    else
      newEvent->Delay = 0.0;

    // Notify about when this event is triggered?
    if ((notify_element = event_element->FindElement("notify")) != 0) {
      if (notify_element->HasAttribute("format")) {
        if (notify_element->GetAttributeValue("format") == "kml") newEvent->NotifyKML = true;
      }
      newEvent->Notify = true;
      // Check here for new <description> tag that gets echoed
      string notify_description = notify_element->FindElementValue("description");
      if (!notify_description.empty()) {
        newEvent->Description = notify_description;
      }
      notify_property_element = notify_element->FindElement("property");
      while (notify_property_element) {
        notifyPropertyName = notify_property_element->GetDataLine();

        if (notify_property_element->HasAttribute("apply")) {
          string function_str = notify_property_element->GetAttributeValue("apply");
          auto f = FDMExec->GetTemplateFunc(function_str);
          if (f)
            newEvent->NotifyProperties.push_back(new FGFunctionValue(notifyPropertyName, PropertyManager, f,
                                                                     notify_property_element));
          else {
            FGXMLLogging log(notify_property_element, LogLevel::WARN);
            log << LogFormat::RED << LogFormat::BOLD << "  No function by the name "
                << function_str << " has been defined. This property will "
                << "not be logged. You should check your configuration file.\n"
                << LogFormat::RESET;
          }
        }
        else
          newEvent->NotifyProperties.push_back(new FGPropertyValue(notifyPropertyName, PropertyManager,
                                                                   notify_property_element));

        string caption_attribute = notify_property_element->GetAttributeValue("caption");
        if (caption_attribute.empty()) {
          newEvent->DisplayString.push_back(notifyPropertyName);
        } else {
          newEvent->DisplayString.push_back(caption_attribute);
        }

        notify_property_element = notify_element->FindNextElement("property");
      }
    }

    // Checks are evaluated once per firing of the event, after the set actions.
    Element* check_element = event_element->FindElement("check");
    while (check_element) {
      check_spec cs;
      cs.Property = check_element->GetAttributeValue("property");
      if (cs.Property.empty()) {
        FGXMLLogging log(check_element, LogLevel::ERROR);
        log << "  <check> element requires a 'property' attribute.\n";
        delete newEvent;
        return false;
      }
      if (!check_element->GetAttributeValue("value").empty()) {
        cs.ExpectedValue = check_element->GetAttributeValueAsNumber("value");
      } else {
        FGXMLLogging log(check_element, LogLevel::ERROR);
        log << "  <check> element requires a 'value' attribute.\n";
        delete newEvent;
        return false;
      }
      if (!check_element->GetAttributeValue("tol_abs").empty())
        cs.TolAbs = check_element->GetAttributeValueAsNumber("tol_abs");
      if (!check_element->GetAttributeValue("tol_rel").empty())
        cs.TolRel = check_element->GetAttributeValueAsNumber("tol_rel");
      if (!check_element->GetAttributeValue("message").empty())
        cs.Message = check_element->GetAttributeValue("message");
      if (!check_element->GetAttributeValue("caption").empty())
        cs.DisplayString = check_element->GetAttributeValue("caption");
      else
        cs.DisplayString = cs.Property;

      newEvent->CheckSpecs.push_back(cs);
      check_element = event_element->FindNextElement("check");
    }

    // Read set definitions (these define the actions to be taken when the event
    // is triggered).
    set_element = event_element->FindElement("set");
    while (set_element) {
      prop_name = set_element->GetAttributeValue("name");
      if (PropertyManager->HasNode(prop_name)) {
        newEvent->SetParam.push_back( PropertyManager->GetNode(prop_name) );
      } else {
        newEvent->SetParam.push_back( 0L );
      }
      newEvent->SetParamName.push_back( prop_name );

      // Todo - should probably do some safety checking here to make sure one or
      // the other of value or function is specified.
      if (!set_element->GetAttributeValue("value").empty()) {
        value = set_element->GetAttributeValueAsNumber("value");
        newEvent->Functions.push_back(nullptr);
      } else if (set_element->FindElement("function")) {
        value = 0.0;
        newEvent->Functions.push_back(new FGFunction(FDMExec, set_element->FindElement("function")));
      }
      newEvent->SetValue.push_back(value);
      newEvent->OriginalValue.push_back(0.0);
      newEvent->newValue.push_back(0.0);
      newEvent->ValueSpan.push_back(0.0);
      string tempCompare = set_element->GetAttributeValue("type");
      if      (to_lower(tempCompare).find("delta") != string::npos) newEvent->Type.push_back(FG_DELTA);
      else if (to_lower(tempCompare).find("bool") != string::npos)  newEvent->Type.push_back(FG_BOOL);
      else if (to_lower(tempCompare).find("value") != string::npos) newEvent->Type.push_back(FG_VALUE);
      else                                newEvent->Type.push_back(FG_VALUE); // DEFAULT
      tempCompare = set_element->GetAttributeValue("action");
      if      (to_lower(tempCompare).find("ramp") != string::npos) newEvent->Action.push_back(FG_RAMP);
      else if (to_lower(tempCompare).find("step") != string::npos) newEvent->Action.push_back(FG_STEP);
      else if (to_lower(tempCompare).find("exp") != string::npos) newEvent->Action.push_back(FG_EXP);
      else                               newEvent->Action.push_back(FG_STEP); // DEFAULT

      if (!set_element->GetAttributeValue("tc").empty())
        newEvent->TC.push_back(set_element->GetAttributeValueAsNumber("tc"));
      else
        newEvent->TC.push_back(1.0); // DEFAULT

      newEvent->Transiting.push_back(false);

      set_element = event_element->FindNextElement("set");
    }
    Events.push_back(*newEvent);
    delete newEvent;

    event_element = run_element->FindNextElement("event");
  }

  // Tolerances for the <check> elements come from a file the script names in
  // a <tolerances src="..."/> element. The path is taken from the root
  // directory, like the aircraft, engine and systems paths. Without the
  // element, tolerances.xml in the root directory is used when it exists.
  bool hasChecks = false;
  for (unsigned int ev = 0; ev < Events.size(); ev++) {
    if (!Events[ev].CheckSpecs.empty()) { hasChecks = true; break; }
  }

  if (hasChecks) {
    Element* tolerances_element = document->FindElement("tolerances");
    if (tolerances_element) {
      string src = tolerances_element->GetAttributeValue("src");
      if (src.empty()) {
        FGXMLLogging log(tolerances_element, LogLevel::ERROR);
        log << "  <tolerances> element requires a 'src' attribute.\n";
        return false;
      }
      SGPath tolPath = SGPath::fromLocal8Bit(src.c_str());
      if (tolPath.isRelative()) tolPath = FDMExec->GetRootDir()/tolPath.utf8Str();
      if (!LoadTolerances(tolPath)) return false;
    } else {
      SGPath tolPath = FDMExec->GetRootDir()/"tolerances.xml";
      if (tolPath.exists() && !LoadTolerances(tolPath)) return false;
    }

    // Resolve tolerances for all check specs
    for (unsigned int ev = 0; ev < Events.size(); ev++) {
      for (unsigned int cs = 0; cs < Events[ev].CheckSpecs.size(); cs++) {
        ResolveCheckTolerance(Events[ev].CheckSpecs[cs]);
      }
    }
  }

  Debug(4);

  return true;
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void FGScript::ResetEvents(void)
{
  LocalProperties.ResetToIC();
  FDMExec->Setsim_time(StartTime);

  for (unsigned int i=0; i<Events.size(); i++)
    Events[i].reset();
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

bool FGScript::RunScript(void)
{
  unsigned i, j;
  unsigned event_ctr = 0;

  double currentTime = FDMExec->GetSimTime();
  double newSetValue = 0;

  if (currentTime > EndTime) return false;

  // Iterate over all events.
  for (unsigned int ev_ctr=0; ev_ctr < Events.size(); ev_ctr++) {

    struct event &thisEvent = Events[ev_ctr];

    // Determine whether the set of conditional tests for this condition equate
    // to true and should cause the event to execute. If the conditions evaluate
    // to true, then the event is triggered. If the event is not persistent,
    // then this trigger will remain set true. If the event is persistent, the
    // trigger will reset to false when the condition evaluates to false.
    if (thisEvent.Condition->Evaluate()) {
      if (!thisEvent.Triggered) {

        // The conditions are true, do the setting of the desired Event
        // parameters
        for (i=0; i<thisEvent.SetValue.size(); i++) {
          if (thisEvent.SetParam[i] == 0L) { // Late bind property if necessary
            if (PropertyManager->HasNode(thisEvent.SetParamName[i])) {
              thisEvent.SetParam[i] = PropertyManager->GetNode(thisEvent.SetParamName[i]);
            } else {
              LogException err;
              err << "No property, \"" << thisEvent.SetParamName[i] << "\" is defined.\n";
              throw err;
            }
          }
          thisEvent.OriginalValue[i] = thisEvent.SetParam[i]->getDoubleValue();
          if (thisEvent.Functions[i] != 0) { // Parameter should be set to a function value
            try {
              thisEvent.SetValue[i] = thisEvent.Functions[i]->GetValue();
            } catch (BaseException& e) {
              LogException err;
              err << "\nA problem occurred in the execution of the script. "
                  << e.what() << "\n";
              throw err;
            }
          }
          switch (thisEvent.Type[i]) {
          case FG_VALUE:
          case FG_BOOL:
            thisEvent.newValue[i] = thisEvent.SetValue[i];
            break;
          case FG_DELTA:
            thisEvent.newValue[i] = thisEvent.OriginalValue[i] + thisEvent.SetValue[i];
            break;
          default:
            FGLogging log(LogLevel::WARN);
            log << "Invalid Type specified\n";
            break;
          }
          thisEvent.StartTime = currentTime + thisEvent.Delay;
          thisEvent.ValueSpan[i] = thisEvent.newValue[i] - thisEvent.OriginalValue[i];
          thisEvent.Transiting[i] = true;
        }
      }
      thisEvent.Triggered = true;

    } else if (thisEvent.Persistent) { // If the event is persistent, reset the trigger.
      thisEvent.Triggered = false; // Reset the trigger for persistent events
      thisEvent.Notified = false;  // Also reset the notification flag
      thisEvent.Checked = false;
    } else if (thisEvent.Continuous) { // If the event is continuous, reset the trigger.
      thisEvent.Triggered = false; // Reset the trigger for persistent events
      thisEvent.Notified = false;  // Also reset the notification flag
      thisEvent.Checked = false;
    }

    if ((currentTime >= thisEvent.StartTime) && thisEvent.Triggered) {

      for (i=0; i<thisEvent.SetValue.size(); i++) {
        if (thisEvent.Transiting[i]) {
          thisEvent.TimeSpan = currentTime - thisEvent.StartTime;
          switch (thisEvent.Action[i]) {
          case FG_RAMP:
            if (thisEvent.TimeSpan <= thisEvent.TC[i]) {
              newSetValue = thisEvent.TimeSpan/thisEvent.TC[i] * thisEvent.ValueSpan[i] + thisEvent.OriginalValue[i];
            } else {
              newSetValue = thisEvent.newValue[i];
              if (thisEvent.Continuous != true) thisEvent.Transiting[i] = false;
            }
            break;
          case FG_STEP:
            newSetValue = thisEvent.newValue[i];

            // If this is not a continuous event, reset the transiting flag.
            // Otherwise, it is known that the event is a continuous event.
            // Furthermore, if the event is to be determined by a function,
            // then the function will be continuously calculated.
            if (thisEvent.Continuous != true)
              thisEvent.Transiting[i] = false;
            else if (thisEvent.Functions[i] != 0)
              newSetValue = thisEvent.Functions[i]->GetValue();

            break;
          case FG_EXP:
            newSetValue = (1 - exp( -thisEvent.TimeSpan/thisEvent.TC[i] )) * thisEvent.ValueSpan[i] + thisEvent.OriginalValue[i];
            break;
          default:
            FGLogging log(LogLevel::WARN);
            log << "Invalid Action specified\n";
            break;
          }
          thisEvent.SetParam[i]->setDoubleValue(newSetValue);
        }
      }

      // Print notification values after setting them
      if (thisEvent.Notify && !thisEvent.Notified) {
        LogLevel level = thisEvent.NotifyKML ? LogLevel::STDOUT : LogLevel::INFO;
        FGLogging out(level);
        if (thisEvent.NotifyKML) {
          out << "\n<Placemark>\n";
          out << "  <name> " << currentTime << " seconds" << " </name>\n";
          out << "  <description>\n";
          out << "  <![CDATA[\n";
          out << "  <b>" << thisEvent.Name << " (Event " << event_ctr << ")"
               << " executed at time: " << currentTime << "</b><br/>\n";
        } else  {
          out << "\n" << LogFormat::UNDERLINE_ON << LogFormat::BOLD
              << thisEvent.Name << LogFormat::NORMAL << LogFormat::UNDERLINE_OFF
              << " (Event " << event_ctr << ")"
              << " executed at time: " << LogFormat::BOLD << currentTime << LogFormat::NORMAL
              << "\n";
        }
        if (!thisEvent.Description.empty()) {
          out << "    " << thisEvent.Description << "\n";
        }
        for (j=0; j<thisEvent.NotifyProperties.size();j++) {
          out << "    " << thisEvent.DisplayString[j] << " = "
               << thisEvent.NotifyProperties[j]->getDoubleValue();
          if (thisEvent.NotifyKML) out << " <br/>";
          out << "\n";
        }
        if (thisEvent.NotifyKML) {
          out << "  ]]>\n";
          out << "  </description>\n";
          out << "  <Point>\n";
          out << "    <altitudeMode> absolute </altitudeMode>\n";
          out << "    <extrude> 1 </extrude>\n";
          out << "    <coordinates>"
               << FDMExec->GetPropagate()->GetLongitudeDeg() << ","
               << FDMExec->GetPropagate()->GetGeodLatitudeDeg() << ","
               << FDMExec->GetPropagate()->GetAltitudeASLmeters()
               << "</coordinates>\n";
          out << "  </Point>\n";
          out << "</Placemark>\n";
        }
        out << "\n";
        thisEvent.Notified = true;
      }

      // Evaluate the <check> elements once per firing, after the set actions.
      if (!thisEvent.CheckSpecs.empty() && !thisEvent.Checked) {
        FGLogging out(LogLevel::INFO);
        int eventCheckFails = 0;
        int eventCheckTotal = (int)thisEvent.CheckSpecs.size();

        for (unsigned int cs = 0; cs < thisEvent.CheckSpecs.size(); cs++) {
          check_spec& chk = thisEvent.CheckSpecs[cs];
          double actualValue = 0.0;

          if (PropertyManager->HasNode(chk.Property)) {
            actualValue = PropertyManager->GetNode(chk.Property)->getDoubleValue();
          } else {
            out << LogFormat::RED << "    CHECK ERROR: property '" << chk.Property
                << "' does not exist" << LogFormat::RESET << "\n";
            eventCheckFails++;
            CheckFailCount++;
            continue;
          }

          double delta = fabs(actualValue - chk.ExpectedValue);
          double refMag = fabs(chk.ExpectedValue);
          if (refMag < 1e-12) refMag = 1e-12;
          // The tolerance reported with the result, as an absolute value. Either
          // tolerance passes the check, so this is the wider of the two.
          double effectiveTol = std::max(chk.TolAbs, chk.TolRel * refMag);
          bool passed = false;

          // Check absolute tolerance
          if (chk.TolAbs >= 0.0 && delta <= chk.TolAbs) {
            passed = true;
          }
          // Check relative tolerance
          if (!passed && chk.TolRel >= 0.0) {
            if (delta / refMag <= chk.TolRel)
              passed = true;
          }

          if (passed) {
            out << "    CHECK PASS: " << chk.DisplayString
                << " = " << actualValue
                << " expected " << chk.ExpectedValue
                << " tol " << effectiveTol;
            if (!chk.Message.empty()) out << " : " << chk.Message;
            out << "\n";
            CheckPassCount++;
          } else {
            out << LogFormat::RED << "    CHECK FAIL: " << chk.DisplayString
                << " = " << actualValue
                << " expected " << chk.ExpectedValue
                << " tol " << effectiveTol;
            if (!chk.Message.empty()) out << " : " << chk.Message;
            out << LogFormat::RESET << "\n";
            eventCheckFails++;
            CheckFailCount++;
          }
        }

        // Print event-level result
        if (eventCheckFails == 0) {
          out << "  EVENT PASS: " << thisEvent.Name
              << " (" << eventCheckTotal << " of " << eventCheckTotal
              << " checks passed) at time: " << currentTime << "\n";
        } else {
          out << LogFormat::RED << "  EVENT FAIL: " << thisEvent.Name
              << " (" << eventCheckFails << " of " << eventCheckTotal
              << " checks failed) at time: " << currentTime
              << LogFormat::RESET << "\n";
        }

        out << "\n";
        thisEvent.Checked = thisEvent.ChecksRun = true;
      }

    }

    event_ctr++;
  }
  return true;
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

bool FGScript::LoadTolerances(const SGPath& path)
{
  if (TolerancesLoaded) return true;

  FGXMLFileRead XMLFileRead;
  Element* document = XMLFileRead.LoadXMLDocument(path);
  if (!document) {
    FGLogging log(LogLevel::ERROR);
    log << "Tolerances file could not be loaded: " << path << "\n";
    return false;
  }

  {
    FGLogging log(LogLevel::INFO);
    log << "Tolerances loaded from: " << path << "\n";
  }

  Element* gt_elem = document->FindElement("global-tolerances");
  if (gt_elem) {
    // Parse tolerance rules
    Element* tol_elem = gt_elem->FindElement("tolerance");
    while (tol_elem) {
      tolerance_rule rule;
      rule.Pattern = tol_elem->GetAttributeValue("match");
      if (!tol_elem->GetAttributeValue("tol_abs").empty())
        rule.TolAbs = tol_elem->GetAttributeValueAsNumber("tol_abs");
      if (!tol_elem->GetAttributeValue("tol_rel").empty())
        rule.TolRel = tol_elem->GetAttributeValueAsNumber("tol_rel");
      ToleranceRules.push_back(rule);
      tol_elem = gt_elem->FindNextElement("tolerance");
    }

    // Parse default
    Element* default_elem = gt_elem->FindElement("default");
    if (default_elem) {
      if (!default_elem->GetAttributeValue("tol_abs").empty())
        DefaultTolAbs = default_elem->GetAttributeValueAsNumber("tol_abs");
      if (!default_elem->GetAttributeValue("tol_rel").empty())
        DefaultTolRel = default_elem->GetAttributeValueAsNumber("tol_rel");
    }
  }

  TolerancesLoaded = true;
  return true;
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void FGScript::ResolveCheckTolerance(check_spec& cs)
{
  // If explicit tolerances are set on the <check> element, use those
  if (cs.TolAbs >= 0.0 || cs.TolRel >= 0.0) return;

  // Try pattern matching against tolerance rules
  if (TolerancesLoaded) {
    for (unsigned int i = 0; i < ToleranceRules.size(); i++) {
      if (pattern_match(ToleranceRules[i].Pattern, cs.Property)) {
        cs.TolAbs = ToleranceRules[i].TolAbs;
        cs.TolRel = ToleranceRules[i].TolRel;
        return;
      }
    }

    // Use file default if available
    if (DefaultTolRel >= 0.0 || DefaultTolAbs >= 0.0) {
      cs.TolAbs = DefaultTolAbs;
      cs.TolRel = DefaultTolRel;
      return;
    }
  }

  // Tight fallback default
  cs.TolAbs = 1e-6;
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

int FGScript::GetCheckNotRunCount(void) const
{
  int count = 0;
  for (const auto& ev : Events)
    if (!ev.ChecksRun) count += (int)ev.CheckSpecs.size();
  return count;
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void FGScript::PrintCheckSummary(void) const
{
  int notRun = GetCheckNotRunCount();
  int total = CheckPassCount + CheckFailCount + notRun;
  if (total == 0) return;

  FGLogging log(LogLevel::INFO);
  log << "\n"
      << "=====================================================================\n";
  for (const auto& ev : Events) {
    if (ev.ChecksRun || ev.CheckSpecs.empty()) continue;
    log << LogFormat::RED << "  EVENT NOT RUN: " << ev.Name << " ("
        << ev.CheckSpecs.size() << " checks)" << LogFormat::RESET << "\n";
  }
  log << "  CHECK SUMMARY: " << CheckPassCount << " passed, "
      << CheckFailCount << " failed, " << notRun << " not run, "
      << total << " total\n"
      << "=====================================================================\n";
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
//    The bitmasked value choices are as follows:
//    unset: In this case (the default) JSBSim would only print
//       out the normally expected messages, essentially echoing
//       the config files as they are read. If the environment
//       variable is not set, debug_lvl is set to 1 internally
//    0: This requests JSBSim not to output any messages
//       whatsoever.
//    1: This value explicity requests the normal JSBSim
//       startup messages
//    2: This value asks for a message to be printed out when
//       a class is instantiated
//    4: When this value is set, a message is displayed when a
//       FGModel object executes its Run() method
//    8: When this value is set, various runtime state variables
//       are printed out periodically
//    16: When set various parameters are sanity checked and
//       a message is printed out when they go out of bounds

void FGScript::Debug(int from)
{
  if (debug_lvl <= 0) return;

  if (debug_lvl & 1) { // Standard console startup message output
    if (from == 0) { // Constructor
    } else if (from == 3) {
    } else if (from == 4)  { // print out script data
      FGLogging log(LogLevel::DEBUG);
      log << "\nScript: \"" << ScriptName << "\"\n"
          << "  begins at " << StartTime << " seconds and runs to " << EndTime
          << " seconds with dt = " << setprecision(6) << FDMExec->GetDeltaT()
          << " (" << ceil(1.0/FDMExec->GetDeltaT()) << " Hz)\n\n";

      for (auto node: LocalProperties) {
        log << "Local property: " << node->getNameString()
            << " = " << node->getDoubleValue() << "\n";
      }

      if (LocalProperties.empty()) log << "\n";

      auto pm = FDMExec->GetPropertyManager();
      const SGPropertyNode* root_node = pm->GetNode();
      const string root_name = GetFullyQualifiedName(root_node) + "/";

      for (unsigned i=0; i<Events.size(); i++) {
        log << "Event " << i;
        if (!Events[i].Name.empty()) log << " (" << Events[i].Name << ")";
        log << ":\n";

        if (Events[i].Persistent)
          log << "  " << "Whenever triggered, executes once";
        else if (Events[i].Continuous)
          log << "  " << "While true, always executes";
        else
          log << "  " << "When first triggered, executes once";

        Events[i].Condition->PrintCondition();

        log << "\n  Actions taken";
        if (Events[i].Delay > 0.0)
          log << " (after a delay of " << Events[i].Delay << " secs)";
        log << ":\n" << "    {";
        for (unsigned j=0; j<Events[i].SetValue.size(); j++) {
          if (Events[i].SetValue[j] == 0.0 && Events[i].Functions[j] != 0L) {
            if (Events[i].SetParam[j] == 0) {
              if (Events[i].SetParamName[j].empty()) {
                LogException err;
                err << "  An attempt has been made to access a non-existent property\n"
                    << "  in this event. Please check the property names used, spelling, etc.\n";
                throw err;
              } else {
                log << "\n      set " << Events[i].SetParamName[j]
                    << " to function value (Late Bound)";
              }
            } else {
              log << "\n      set "
                  << GetRelativeName(Events[i].SetParam[j], root_name)
                  << " to function value";
            }
          } else {
            if (Events[i].SetParam[j] == 0) {
              if (Events[i].SetParamName[j].empty()) {
                LogException err;
                err << "  An attempt has been made to access a non-existent property\n"
                    << "  in this event. Please check the property names used, spelling, etc.\n";
                throw err;
              } else {
                log << "\n      set " << Events[i].SetParamName[j]
                    << " to function value (Late Bound)";
              }
            } else {
              log << "\n      set "
                  << GetRelativeName(Events[i].SetParam[j], root_name)
                  << " to " << Events[i].SetValue[j];
            }
          }

          switch (Events[i].Type[j]) {
          case FG_VALUE:
          case FG_BOOL:
            log << " (constant";
            break;
          case FG_DELTA:
            log << " (delta";
            break;
          default:
            log << " (unspecified type";
          }

          switch (Events[i].Action[j]) {
          case FG_RAMP:
            log << " via ramp";
            break;
          case FG_STEP:
            log << " via step)";
            break;
          case FG_EXP:
            log << " via exponential approach";
            break;
          default:
            log << " via unspecified action)";
          }

          if (Events[i].Action[j] == FG_RAMP || Events[i].Action[j] == FG_EXP)
            log << " with time constant " << Events[i].TC[j] << ")";
        }
        log << "\n    }\n";

        // Print notifications
        if (Events[i].Notify) {
          if (!Events[i].NotifyProperties.empty()) {
            if (Events[i].NotifyKML) {
              log << "  Notifications (KML Format):\n" << "    {\n";
            } else {
              log << "  Notifications:\n" << "    {\n";
            }
            for (unsigned j=0; j<Events[i].NotifyProperties.size();j++) {
              log << "      "
                  << Events[i].NotifyProperties[j]->GetPrintableName()
                  << "\n";
            }
            log << "    }" << "\n";
          }
        }
        log << "\n";
      }
    }
  }
  if (debug_lvl & 2 ) { // Instantiation/Destruction notification
    FGLogging log(LogLevel::DEBUG);
    if (from == 0) log << "Instantiated: FGScript\n";
    if (from == 1) log << "Destroyed:    FGScript\n";
  }
  if (debug_lvl & 4 ) { // Run() method entry print for FGModel-derived objects
  }
  if (debug_lvl & 8 ) { // Runtime state variables
  }
  if (debug_lvl & 16) { // Sanity checking
  }
  if (debug_lvl & 64) {
    if (from == 0) { // Constructor
    }
  }
}
}
