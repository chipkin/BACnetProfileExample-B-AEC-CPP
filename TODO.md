# TODO - known gaps

At v1.4.0, CAS BACnet Stack `6.x` @ `1e7dffe2b` (6.0.23). Re-check every entry
whenever the stack version changes.

Everything B-AEC requires works: a landing call moves the simulated car, and
CreateObject/DeleteObject, the Schedule over TimeSynchronization, the Event Log
over ReadRange and backup/restore are Wire Tests, each with the ways it fails
(`tests/README.md`). Items 1 and 2 below are stack limits; each is a
`[KNOWN GAP]` line in a Wire Test - reported on every run, not counted as a
failure.

## 1. No way to start an Event Log enabled

Tracked by the stack team as stack #3301.
Wire Test: `tests/event_log_test.py`, `[KNOWN GAP] Event Log 1 is enabled at
start-up` (it reads FALSE on Windows and Linux).

`Enable` (cl. 12.27.8) defaults to FALSE and `BACnetStack_AddEventLogObject`
takes no enable argument; the stack's API has no other call that sets it
(Trend Logs have `BACnetStack_SetTrendLogTypeTo*(..., enable, ...)`). So Beige
logs **nothing** until a client writes `Enable` TRUE. Checked on the wire: with
`Enable` FALSE, `Record_Count` stays 0 across a Passenger_Alarm transition;
after a WriteProperty of `Enable` TRUE (SimpleACK) it logs. L.13.1 asks for
"Logging of event notifications of the local device in an Event Log object";
today that needs an operator's write first. The README says so.

## 2. A refused landing call cannot name its error

Tracked by the stack team as stack #3966.

`CallbackSetElevatorGroupLandingCallControl`
(`BACnetStack_RegisterCallbackSetElevatorGroupLandingCallControl`, `CASBACnetStackDLL.h`)
has no `errorCode` out-parameter, unlike every `CallbackSetProperty*`. When the
application refuses a call for a floor the installation does not have, the
client gets **PROPERTY / WRITE_ACCESS_DENIED** (class 2, code 40). 135-2024
cl. 15.9.1.3.1 names PROPERTY / VALUE_OUT_OF_RANGE for "The value provided is
outside the range of values that the property can take on", and
WRITE_ACCESS_DENIED means the property "is currently not writable by the
requestor" - the wrong message to the management station. Wire Test:
`tests/elevator_test.py`, `[KNOWN GAP] The refusal of floor 11 / floor 0 is PROPERTY
/ VALUE_OUT_OF_RANGE`; the refusal itself (an Error, and the car not moving) is a
checked requirement. The console shows:

```
WriteProperty: Elevator Group 1 (Maroon) Landing_Call_Control REFUSED - floor 11 is not served (floors 1..10)
[KNOWN GAP] The refusal of floor 11 is PROPERTY / VALUE_OUT_OF_RANGE (cl. 15.9.1.3.1) - ... (got Error class=2 code=40)
```

## Not done

- Calendar 1 (Cream) is a generic `AddObject` Calendar whose
  `Present_Value` always answers FALSE; Saffron's one exception uses the inline
  calendar-entry form. Moving Cream to `BACnetStack_AddCalendarObject` (a
  Calendar the stack holds, with a `Date_List`) is open work, not blocked.
- A restore is applied after the stack has finished it: `CompleteRestore` can
  only check the image, because a callback must not add or remove objects. If
  the stack then refused to add or remove an Analog Value, the console names
  the object, but the client has already been told the restore succeeded.
  `main.cpp` section 11.
- By default the Lift's EventNotifications go to Notification Class 1's one
  recipient, the local subnet **broadcast**, which a Python client bound to
  127.0.0.1 cannot hear on Windows. The Recipient_List is writable, so
  `tests/recipient_list_test.py` writes the client into it and receives the
  alarm and its return to normal on the wire.
- The Lift's simulated `Passenger_Alarm` flips on a timer (every 30 s, or the
  `BAEC_TEST_PASSENGER_ALARM_SECONDS` test variable). The command-line option
  `--no-simulated-alarms` turns the timer off; it cannot be switched from BACnet
  or the console while the example runs.
- Notification Class 1's `Recipient_List` is writable (cl. 12.21) but is not kept across a
  restart: the seeded broadcast recipient returns.
