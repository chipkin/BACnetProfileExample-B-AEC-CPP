# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed

- Updated to CAS BACnet Stack 6.x `1cafa459` (6.4.0, 2026-12-25); no example code
  changed. The PICS Firmware Revision is now 6.4.0.0.
- **VeriBACnet project** refreshed on stack 6.4.0: 294 tests selected, was 284. The run on 2026-12-25 (VeriBACnet 0.22.0, unattended): 137 PASS, 157 SKIP, 0 FAIL.
  `tests/veribacnet/RESULTS.md` still describes an earlier run.

## [1.5.0] - 2026-12-09

### Added

- **`tests/dcc_test.py`**: a Wire Test of DeviceCommunicationControl with
  `--dcc-password` - a wrong or missing password is refused (SECURITY /
  PASSWORD_FAILURE), the deprecated DISABLE is refused, `disable-initiation` and
  `enable` with the right password are accepted while the device keeps
  answering, and without `--dcc-password` no password is required. The test
  runner runs it.

### Changed

- **Vendored `common/` updated to 3.7.0.** DeviceCommunicationControl and
  ReinitializeDevice check the password with `CASExampleHelper::PasswordMatches`;
  the local `PasswordAccepted()` is removed. `--help` lists
  `--no-simulated-alarms` through `CASExampleHelper::SetExampleOptionsHelp`
  (`PrintExampleOptions()`), instead of scanning the arguments for `--help` a
  second time. README names helper 3.7.0; AGENTS.md's Run line lists
  `--dcc-password`, `--no-simulated-alarms` and `--xml`, and describes the device
  clock as the clock offset it is.
- **`tests/discovery_test.py`** describes the Network Port checks instead of
  citing tracker issue numbers.

- Updated to CAS BACnet Stack 6.x `343774c8` (6.3.0, 2026-12-09). The PICS
  Firmware Revision is now 6.3.0.0, and the VeriBACnet project (device snapshot,
  EPICS and IUT description) is re-captured from the 6.3.0 build. Stack 6.1.2's
  fixes to the AtomicWriteFile acknowledgement (it reports the requested
  position, stack #4740) and to `Database_Revision` during a restore (stack
  #4730) touch backup and restore; `tests/backup_restore_test.py` passes at
  6.1.2.
- **README in the series order:** "What is the B-AEC profile?", the device, the
  scenario (with what is simulated, alarms and scheduling, and object creation,
  backup and restore under it), what the example supports, and the rest. The
  intro no longer describes the repository's place in the series, and the
  pointer to a status note that did not exist now points to `TODO.md` (#9).
- **Links to the stack documentation on bacnetstack.com:** the B-AEC and B-EC
  profile pages, every BIBB in the table, building the examples and presets
  (with what `STACK_OPTION_PROFILE_B_AEC` leaves out), troubleshooting and debug
  logging, the new-device checklist, object types, serving property values, the
  property callbacks, the Network Port, the `BACnetStack_Tick()` lifecycle,
  DeviceCommunicationControl, ReinitializeDevice, COV and alarms, acting as a
  client, the device clock, and DM-OCD-B, DM-BR-B, AE-EL-I-B and SCHED-I-B. The
  README's "What is BACnet?" now points to the BACnet primer.
- **The profile example table** links each profile to its bacnetstack.com page,
  and names the stack issues blocked examples wait on without linking them.
- **`main.cpp`:** the file header says what the example does instead of which
  repositories each part came from. Sections are numbered 1 to 13 by what they
  do (the old 1, 2, 2b-2g, 3 and unnumbered blocks); the elevator car
  simulation is its own section, and the configuration image a backup saves and
  a restore applies is its own section (11). The property callback section
  explains the `errorCode` argument itself, and the DeviceCommunicationControl
  section says what an unset `errorCode` sends, instead of pointing to other
  repositories (#9).
- **Plain words, no internal material:** feature tags (F-OUTPUTS, F-OCD, ...),
  "NEW vs B-EM/B-EC", "canonical" and "copied verbatim" notes, history notes,
  internal stack file names, private stack issue links, references to files
  the reader does not have, and undefined terms ("Peer", "Failure Mode",
  "Profile Function", "BACnet Surface", "Simulation") are gone from the code,
  README, TUTORIAL, PICS, `docs/objects.json`, TODO and the Wire Tests. Where the
  code came from is in AGENTS.md. `docs/plan.md` (a stub) is removed (#9).
- **TODO.md lists only open items** (#9). Moved here from it: the Event Log
  `Total_Record_Count` entry was withdrawn (the property is present; the probe
  had read another property); the device's own broadcast notification being
  logged twice (stack #3957) was fixed in the stack at `69b6249f`; the Event Log
  date/time log flood (stack #2045), File_Size answering read-access-denied and
  AtomicReadFile aborting during a backup (stack #2151, #2152) were fixed in the
  stack before 1.2.0; and since stack #963 was fixed the stack can hold a
  Calendar with a `Date_List` (moving Calendar 1 to it is still open work).
- Each service is enabled with its own `BACnetStack_SetServiceEnabled` call and
  error message, as in the series template (B-SS-CPP), instead of a table and a
  loop.
- CI: the checkout no longer leaves the access token in `.git/config`
  (`persist-credentials: false`). The Wire Tests step is named "Wire Tests": it
  runs every script in `tests/`, not only discovery.
- docs/PICS.md gives Firmware Revision 6.1.2.0, the stack this example is built
  on.

### Fixed

- **A restore that could not be applied in full was reported as a success**
  (#9). A restored image is now checked completely before the restore is
  accepted - including an image that names the same Analog Value twice, which
  used to delete objects and then apply one of the two values - and an image
  the device cannot apply is refused whole: nothing changes, `Last_Restore_Time`
  does not move, and `System_Status` reads DOWNLOAD_REQUIRED. The README's
  backup and restore step says to check `System_Status` after END_RESTORE, which
  is acknowledged either way. New Wire Test checks cover both refusals.
- **`BACnetStack_RemoveObject`'s result was ignored when a restore removed an
  Analog Value** (#9): the example printed "removed" and freed the slot even if
  the object stayed on the device, and could later reuse the slot for another
  instance. Every stack call in the restore is now checked (`RemoveObject` is
  confirmed with `BACnetStack_ObjectExists`, since it also returns true when
  nothing was removed); a failure is logged naming the object, the slot is kept,
  and the console says the restore is incomplete.
- **The Network Port's `APDU_Length` branch is removed**: the stack answers it
  for a BACnet/IP port. Comments and the TUTORIAL no longer say a forgotten
  `Object_Name` reads as "undefined"; it reads as "Object <type>,<instance>".
- The `d` key's Who-Is now checks `BACnetStack_SendWhoIs`'s result.
- **A time sync now moves the clock the stack reads.** `SetSystemTime` sets
  common/'s device clock (`CASExampleHelper::SetClockOffsetSeconds`), which
  common/ hands the stack as its system time, and Local_Date / Local_Time are
  served from it (`GetDeviceTime()`). The example kept an offset of its own that
  only Local_Date / Local_Time used, so after a sync the stack's own time stamps
  and COV subscription lifetimes stayed on the host clock. (Schedules and
  Calendars already followed the sync: they read Local_Date / Local_Time.)
- **The VeriBACnet project matches this build again**, so its 7.1.1 and 7.1.3
  pass (they failed). The device snapshot is re-captured; the EPICS and IUT
  description give Firmware_Revision 6.1.2.0 (they had 6.0.23.0), and the EPICS
  lists the Network Port's BBMD_Accept_FD_Registrations,
  BBMD_Broadcast_Distribution_Table and BBMD_Foreign_Device_Table, which stack
  6.1.2 lists on every BACnet/IP port it can make a BBMD (Table 12-71.3,
  footnote 4).

## [1.4.0] - 2026-11-02

Built on CAS BACnet Stack 6.x (`1e7dffe2b`).

### Added

- **`--no-simulated-alarms`**: turns the simulated Passenger_Alarm timer off, so the
  alarm stays cleared and the device has no active event. Without it the 30-second
  timer keeps one active half the time, and a test that needs GetEventInformation to
  return an empty list (BTL 9.8.1) can never run unattended. The default is unchanged.

### Changed

- **CAS BACnet Stack moved to 6.x `1e7dffe2b`.**
- **Vendored `common/` updated to 3.6.1** (see `common/CHANGELOG.md`). At this
  stack revision the example chooses the address of a broadcast the stack sends
  without a destination address, such as the I-Am that answers a Who-Is. Such a
  broadcast now also goes, as a unicast, to the last peer that sent from a UDP
  port other than the example's own, so a client on the same computer but on
  another port hears the answer. Only frames the stack addresses itself are
  copied (network layer messages, I-Am and I-Have); event notifications, such as
  the Lift's alarms broadcast to Notification Class 1's seeded recipient, are not.
- **README**: the profile example table is the same in every example (each
  blocked example names its open stack issue).

### Fixed

- **VeriBACnet project files** (`tests/veribacnet/`) declared
  Application_Software_Version 1.2.0 while the device reported 1.3.0, so BTL test
  7.1.1 failed against the EPICS. They now declare the device's version. The
  EPICS no longer gives fixed values for Analog Output 1's `Present_Value` and
  `Priority_Array` slot 8, which the Schedule writes, and the start command in
  `tests/veribacnet/README.md` carries the declared test password and
  `--no-simulated-alarms`. Project files only; no device change.

## [1.3.0] - 2026-10-27

Built on CAS BACnet Stack 6.x (69b6249f).

### Added

- **`--deviceName <text>`**: sets the Device's Object_Name at start-up, like
  `--deviceID` sets its instance. Object_Name must be unique on a BACnet
  internetwork, so two units no longer have to share the built-in name. The
  default is unchanged (`Chipkin Example B-AEC`). A name must be 1 to 255 bytes
  with no control characters, otherwise the example warns and keeps the default.
  The name cannot be changed over the network.
- **Automated self-tests** `tests/configuration_test.py` and
  `tests/recipient_list_test.py`.

### Changed

- **Notification Class 1's `Recipient_List` is writable** (cl. 12.21). The seeded
  entry stays the default; a management station can write the list, and the
  written list holds until the example restarts. A malformed write is refused.
- **File 1 (Ivory) `File_Size` is writable**, so a restore can empty the file
  first (Annex K.5.18). A smaller value truncates the file, 0 empties it, a larger
  one pads it with zero octets up to 4096; a larger size is refused with
  VALUE_OUT_OF_RANGE. Each write updates `Modification_Date`.
- **`--xml` now works.** It was listed in the help but ignored; each received and
  sent frame now prints as an XML block.
- **The Event Log logs each alarm transition once.** The device no longer logs its
  own broadcast notification a second time.
- **Self-tests** default to UDP port 47834 (was 48040).
- **Documentation**: PICS lists Database_Revision as 16 after start-up, changing
  by one on each accepted CreateObject and DeleteObject (cl. 12.11). It also
  lists the COV notifications the device initiates and the Lift's required
  properties (`Car_Position`, `Car_Moving_Direction`, `Car_Door_Status`,
  `Passenger_Alarm`, `Out_Of_Service`, `Fault_Signals`), the Elevator Group's
  writable `Landing_Call_Control` and the Event Log's `Stop_When_Full` and
  `Total_Record_Count`. The PICS objects tables cite the stack's property profiles.
- Vendored `common/` updated to 3.5.0 (see `common/CHANGELOG.md`).

### Fixed

- **Analog Input 1 now has `COV_Increment`** (reads 1.0), which cl. 12.2 requires
  on an Analog Input that supports COV reporting.
- **Event Log 1, Schedule 1, Calendar 1 and File 1 report their names** (Beige,
  Saffron, Cream, Ivory). They answered the stack's default names ("Object 25,1"
  and so on).
- **The Device's `Description` read as an empty string.** It was longer than the
  stack's 255-octet limit and was refused. It is now 243 characters, and the
  helper truncates to the limit.
- **Requests no longer go unanswered on Windows.** A request that arrived just as
  the socket's short receive timeout expired could be silently dropped. The
  receive loop now waits with `select()` (vendored `common/` 3.4.1).

## [1.2.0] - 2026-10-16

The example now performs the B-AEC Profile Function (ANSI/ASHRAE 135-2024 L.13.1):
a simulated elevator car moves in answer to landing calls, and backup and restore
work. Built on CAS BACnet Stack 6.x (64b2cfac5, reports 6.0.23).

### Added

- **The elevator moves.** A simulated car answers a landing call written to
  Elevator Group 1's `Landing_Call_Control`: the call is listed in
  `Landing_Calls` and Lift 1's `Assigned_Landing_Calls`, the car travels a floor
  every 2 s (`Car_Position`, `Car_Moving_Direction`), stops with the door open
  (`Car_Door_Status`, `Landing_Door_Status`), answers the call and closes the
  door. A call for a floor outside 1-10, a direction that is not up or down, a
  destination call to nowhere, or a ninth waiting call is refused.
- **A running device clock.** `Local_Date` and `Local_Time` are the host clock plus
  the offset set by the last TimeSynchronization, so Schedule 1 keeps running
  after a sync. The `s` key adds its transition on the device clock.
- **DM-BR-B backs up and restores the configuration.** A backup writes the created
  Analog Values and their values into File 1 as a text image; a restore makes the
  set exactly the backed-up one again and refuses a file that is not an image.
- **`--dcc-password`** is honoured: DeviceCommunicationControl and
  ReinitializeDevice, including the backup and restore states, require it when set.
- **`BAEC_TEST_PASSENGER_ALARM_SECONDS=<n>`** (environment variable, 1 to 3600)
  shortens the simulated Passenger_Alarm period for testing.
- **Automated self-tests** under `tests/` (Python standard library only) for
  discovery, the elevator, objects, the schedule, the event log and backup and
  restore.

### Changed

- Lift 1 `Registered_Car_Call` is an empty list, and `Assigned_Landing_Calls` and
  `Landing_Door_Status` follow the simulation instead of fixed values.
- **Protocol_Revision is 30.** Segmentation is supported in both directions
  (`Max_Segments_Accepted` 16).
- **Device renamed** from the placeholder "Rainbow" to "Chipkin Example B-AEC", so
  examples in this series can be told apart on one network.
- **Build**: the documented and released build compiles the stack from source with
  two commands (`cmake -B build -S .`, `cmake --build build --config Release`) on
  every platform. The prebuilt static library step is gone.
- **Documentation**: README is now this example only; configuration guidance and
  troubleshooting moved to a new `TUTORIAL.md`; a new `docs/PICS.md` lists the
  objects and properties. README, PICS and comments no longer claim behaviour the
  example did not have.
- Vendored `common/` updated to 3.4.0 (see `common/CHANGELOG.md`).
- `APP_VERSION` is 1.2.0.

### Fixed

- **DM-BR-B could never start.** ReinitializeDevice now accepts the backup and
  restore states (STARTBACKUP to ABORTRESTORE).
- **ReadRange is enabled** (AE-EL-I-B, Annex K.2.21), so the Event Log's
  `Log_Buffer` can be read.
- **File 1 (Ivory) `File_Type` and `Modification_Date`** are served instead of
  failing with read-access-denied. `File_Type` is `application/octet-stream`.
- **Elevator Group 1 `Landing_Calls` and `Landing_Call_Control`** read
  correctly instead of failing with read-access-denied.
- **`Application_Software_Version` and `Firmware_Revision`** now report the running
  build and linked stack version instead of a fixed "1.0.0".

### Compatibility

- Known limitations: the Event Log's `Enable` starts FALSE and must be written
  TRUE, and a landing-call write reports no specific error code on some refusals.
  See `TODO.md`.

## [1.0.0] - 2026-09-15

First release: a B-AEC (Advanced Elevator Controller) example, built from the B-EC
(Elevator Controller) example plus logging, scheduling, dynamic object creation
and backup and restore. Built on CAS BACnet Stack 6.x (abd4cee1, reports 6.0.21)
as a prebuilt static library.

### Added

- Everything B-EC has: ReadProperty, ReadPropertyMultiple, WriteProperty,
  WritePropertyMultiple, COV and COV-Multiple, alarm notification,
  AcknowledgeAlarm, GetEventInformation, discovery, DeviceCommunicationControl,
  time synchronization, ReinitializeDevice, three commandable outputs, the
  Elevator Group, Lift and Escalator objects, a Notification Class and an
  intrinsic alarm on the Lift's Passenger_Alarm.
- **DM-OCD-B**: a client can create and delete Analog Value objects at runtime
  (CreateObject and DeleteObject). Analog Value is the only creatable type, and a
  created object's `Present_Value` is writable.
- **Event Log 1 "Beige"** (AE-EL-I-B): the stack holds the log; `Enable` is writable.
- **Schedule 1 "Saffron" and Calendar 1 "Cream"** (SCHED-I-B): Saffron writes
  Analog Output 1 at priority 8 on a weekly schedule with a 2026-12-25 exception.
  The `s` key adds a transition for right now.
- **File 1 "Ivory"** (DM-BR-B): a stream-access file that carries the backup and
  restore payload; `Archive` is writable.
- `README.md`, `AGENTS.md`, `TODO.md` and a CMake build.

### Compatibility

- Known limitations in this release: the backup and restore half of DM-BR-B and a
  concurrent AtomicReadFile were not working, and adding the Event Log can produce
  a continuous internal "Failed to set the date" log message without affecting
  BACnet requests. Calendar 1's `Date_List` could not be populated, so Saffron's
  exception uses the inline calendar-entry form. See `TODO.md`.
