# Tutorial - extending and reviewing the B-AEC example

[README.md](README.md) says what this example *is*. This document is the *how*:
how to extend it into your own device, who serves which property, how to review
the result for conformance, and what goes wrong when you get it subtly right.

Read this once before you start changing `main.cpp`. The most expensive mistake
in this example is silent, and the section it lives in is
[Add or extend an object](#add-or-extend-an-object).

- [Extending the example](#extending-the-example)
- [What each object type needs you to serve](#what-each-object-type-needs-you-to-serve)
- [Who serves what: DM-OCD-B's CreateObject/DeleteObject cycle](#who-serves-what-dm-ocd-bs-createobjectdeleteobject-cycle)
- [Reviewing your device](#reviewing-your-device)
- [Troubleshooting](#troubleshooting)

## Extending the example

The example is intentionally linear so it's easy to follow and copy from.

**Change a sensor's or output's value or name** - edit the constants /
callbacks in `main.cpp` (e.g. the initial value of `g_analogInput1Value`, or
the `"Bronze"` / `"Chartreuse"` strings in `GetPropertyCharString`).

**Connect your elevator** - the car in this example is a simulation (README
"What is simulated", `main.cpp` section 2). `LiftCarTick()` and `SetElevatorGroupLandingCallControl()`
in `main.cpp` are the two places to replace: forward a landing call to your
elevator controller instead of queueing it in `g_liftCar`, and fill
`g_liftCar.position` / `movingDirection` / `doorStatus` from what the controller
reports (calling `BACnetStack_UpdateValue` when one changes, as
`LiftCarPropertyChanged` does, so COV subscribers hear about it).

**Back up more configuration** - `BuildConfigurationImage()` and
`ParseConfigurationImage()` / `ApplyRestoredConfiguration()` decide what a
backup holds. Add a line type for each setting your device keeps; keep the
version header so an old image is refused rather than half-applied. Check
everything a restore needs in `CompleteRestore()`: returning false there is the
only way the client learns that a restore failed (`System_Status` reads
DOWNLOAD_REQUIRED). `ApplyRestoredConfiguration()` runs after the stack has
finished the restore, so a failure there reaches only the console.

**Change the device identity before you ship** - vendor ID, vendor name, model
name, description, firmware revision, application software version and device
name are all in the `CHANGE ALL OF THIS BEFORE YOU SHIP` block at the top of
`main.cpp`, with a per-field comment on each saying what to change it to. That
block is the authoritative checklist; it is in the source rather than here so
it cannot be skipped by someone who only reads the code. `DEVICE_NAME` carries
its own warning: `Object_Name` **must be unique across the BACnet
internetwork**. The name there is only the default: each unit takes its own
with `--deviceName` at start-up, as it takes its instance with `--deviceID`. A
real product configures it per unit (a serial number, DIP switches, a config
file, or this argument). The full checklist for a new device is on bacnetstack.com:
[New-device checklist](https://bacnetstack.com/documentation/getting-started/new-device-checklist/).

### Add or extend an object

Read this whole recipe before starting - the last step is the one that is easy
to miss and the one BTL will fail you for.

> **Why skipping a callback branch is SILENT, not loud.** Most of the
> `GetProperty*` callbacks match on **both** object type *and* instance
> (`objectInstance == LIFT_INSTANCE`), so a new instance of a type falls
> through every one of them. The stack errors only for the few properties it
> refuses to invent - on this device that includes `Present_Value` for most
> objects, `Car_Position`/`Car_Moving_Direction`/`Car_Door_Status`/
> `Passenger_Alarm` on a Lift, `Operation_Direction`/`Passenger_Alarm` on an
> Escalator, and `File_Size` on the File object. For everything else it
> **silently substitutes a default**:
>
> | Property | If you forget to serve it | Loud? |
> |---|---|:--:|
> | `Present_Value` (most types) | Error (`read-access-denied`) | yes |
> | `Object_Name` | reads back as **`"Object <type>,<instance>"`** | **no** |
> | `Units` | reads back as **`no-units` (95)** | **no** |
> | `Out_Of_Service` | served on type alone for the base sensors/outputs - works by accident | n/a |
>
> It is worse than "wrong value": the object's `Property_List` **still
> advertises** the property. So the object actively claims to have it, and then
> answers with a default. Nothing on the wire says you forgot anything - a
> half-added object looks **healthy**, not broken. For example, leave the
> `Relinquish_Default` case out of Binary Output 1's `GetPropertyEnumerated`
> branch (keeping the array-slot and `Polarity` cases): the build is clean and
> the *other two* commandable outputs read back fine, but Binary Output 1 answers
> `read-access-denied` on **both** `Relinquish_Default` and `Present_Value` -
> the stack cannot resolve a commandable object's `Present_Value` from an
> all-null `Priority_Array` without a servable `Relinquish_Default`.
>
> So when you copy the commandable-output pattern to a fourth object, walk
> **every** `Get*` callback branch for the type you're copying from
> (`GetPropertyReal`/`GetPropertyEnumerated`/`GetPropertyUnsignedInteger`),
> property by property, not just by eye - and do the same for the elevator list
> callbacks (`main.cpp` section 4) if you add another Lift or Escalator.

Then re-run the README's Verify steps **against the new object**, not just the
existing one - read every required property and **diff it against a working
object of the same type**. Any property that comes back `"Object <type>,<instance>"`,
`no-units`, or a datatype zero where the working object returns something real
is a step you missed. Because the failure is silent (see the table above),
this diff is the only thing that catches it.

## What each object type needs you to serve

The application must serve every REQUIRED property the stack does not
generate. It differs per type - this is the checklist, so you do not have to
infer it:

| Object type | You must serve | Plus |
|---|---|---|
| Analog Input | `Present_Value` (Real), `Object_Name`, `Units` | — |
| Binary Input | `Present_Value` (Enumerated), `Object_Name` | `Polarity` |
| Multi-State Input | `Present_Value` (Unsigned), `Object_Name` | `Number_Of_States` |
| Analog/Binary/Multi-State Output | `Object_Name`, `Units`/`Polarity`/`Number_Of_States`, `Priority_Array` slots, `Relinquish_Default` | commandable: `Present_Value` writable |
| Network Port | `Object_Name`, `Network_Type`, `Protocol_Level`, `Changes_Pending`, IP addressing (`GetPropertyOctetString`) | — |
| Elevator Group | `Object_Name` | `Landing_Call_Control` writable |
| Lift | `Object_Name`, `Car_Position`, `Car_Moving_Direction`, `Car_Door_Status`, `Passenger_Alarm`, `Out_Of_Service`, `Fault_Signals` | optional list/sequence properties |
| Escalator | `Object_Name`, `Operation_Direction`, `Passenger_Alarm`, `Out_Of_Service` | optional `Power_Mode`, `Escalator_Mode` |
| Positive Integer Value | `Present_Value`, `Object_Name` | — |
| Notification Class | `Object_Name` | Priority/Ack_Required/Recipient_List are stack-held; Recipient_List is writable (the stack stores a written list) |
| Event Log | `Object_Name` | everything else is stack-held by the Event Log engine |
| Schedule | `Object_Name`, `Reliability`, `Out_Of_Service` | everything else is stack-held by the Schedule engine |
| Calendar | `Object_Name`, `Present_Value` | this example's `AddObject` Calendar has an empty `Date_List`; `BACnetStack_AddCalendarObject` (stack-held) is the better choice now - see `TODO.md` |
| File | `Object_Name`, `File_Type`, `File_Size`, `Modification_Date`, `Archive`, `Read_Only` | — |
| Analog Value *(created via DM-OCD-B)* | `Present_Value` | everything else accepted at the stack default |

The Network Port is the object people most often get wrong: the stack cannot know
the host's IP address, so the port reports only the addressing your callbacks
serve, and the stack builds the port's `MAC_Address` from `IP_Address` and
`BACnet_IP_UDP_Port`. See
[Network Port](https://bacnetstack.com/documentation/data-links/bacnet-ip/network-port/)
on bacnetstack.com.

## Who serves what: DM-OCD-B's CreateObject/DeleteObject cycle

The single most common question when reading this file is "who answers this
property?" DM-OCD-B is what B-AEC adds over B-EC that changes the object
model at runtime, so it's the object worth tracing end to end:

| Step | What happens | Who does it |
|---|---|---|
| `CreateObject(analog-value, 2)` arrives | `BACnetStack_RegisterCallbackCreateObject`'s callback fires **before** the object exists in the stack's own database - this file allocates a slot in its own `g_createdAnalogValues` table, which **is** the object's storage | **app** |
| The object then appears in `Object_List` | the stack adds the entry to its own device-wide object list once the callback returns success | **stack** |
| `ReadProperty(Present_Value)` | served from `g_createdAnalogValues`, never from a stack-side per-object record (there is none) | **app** |
| `ReadProperty(Object_Name)` | no callback branch serves a created Analog Value's name - the stack substitutes its generic non-Device default | **stack default, accepted** (reads `"Object <type>,<instance>"`) |
| `ReadProperty(Units)` / `Out_Of_Service` / `Event_State` / `Status_Flags` | same - deliberately left at the generic stack default | **stack default, accepted** |
| `WriteProperty(Present_Value, 42.5)` | writable at the **object-TYPE** level (`BACnetStack_SetPropertyByObjectTypeWritable`), since there is no per-instance object to configure before a client creates one | **app** (accepts the write into the table) |
| `DeleteObject(analog-value, 2)` | the callback registered with `BACnetStack_RegisterCallbackDeleteObject` frees the table slot; the stack removes the entry from `Object_List` | **app** + **stack** |
| `ReadProperty` of the deleted instance | correctly answers `Error(object: unknown-object)` | **stack** |
| `CreateObject(binary-input, 5)` | Binary Input was never marked creatable, so this is rejected with `CreateObjectError` before it ever reaches this file's `CreateObject` callback | **stack** |

Every object, not just this one, is in [docs/PICS.md](docs/PICS.md).

## Reviewing your device

After you have changed anything, review it against the conformance statement
rather than against "it looked fine in the explorer":

1. Regenerate [docs/PICS.md](docs/PICS.md) after editing `docs/objects.json`
   (see [Keeping the PICS honest](#keeping-the-pics-honest) below). A ⚠ row is a
   required property nothing serves.
2. Read **every** property listed for **every** object with a BACnet client, and
   compare the value against the PICS. `tests/run_wire_tests.py` reads them all
   and fails on any that does not return a value (README "Wire Tests") - keep it
   passing, then check the values yourself. `"Object <type>,<instance>"`, `no-units` and a datatype
   zero are the three shapes a missed callback takes.
3. Diff a new or extended object against a working object of the same type.
   Anything that differs and shouldn't is a callback that matched on instance.
4. Exercise DM-OCD-B end to end: CreateObject an Analog Value, WriteProperty
   its `Present_Value`, DeleteObject it, and confirm the subsequent
   ReadProperty answers `unknown-object`. Also confirm CreateObject of a
   non-creatable type (e.g. `binary-input`) is rejected.
5. Confirm the WriteProperty/relinquish/out-of-range behaviour of the three
   commandable outputs, and that a landing call WriteProperty to
   `Landing_Call_Control` reads back through
   `GetListElevatorGroupLandingCallStatus`.

### Keeping the PICS honest

`docs/PICS.md` is partly generated. `docs/objects.json` describes each object and
who serves which property; `tools/gen-objects-properties.py` regenerates the
object tables from it plus the CAS BACnet Stack's property profiles (a
reference the series tool vendors):

```bash
python tools/gen-objects-properties.py BACnetProfileExample-B-AEC-CPP            # rewrite
python tools/gen-objects-properties.py BACnetProfileExample-B-AEC-CPP --check    # fail if stale
```

(That tool lives in the example-series repository, not in this one. If you only
have this repository, edit the generated block by hand and keep it matching the
callbacks in `main.cpp`.)

When you add an object or a property to `main.cpp`, update `docs/objects.json`
in the same change and regenerate. The `app` list is what the callbacks serve;
`accepted` is for a required property you deliberately leave to the stack's
default, and each one needs a justification. Anything required, not in `app` and
not in `accepted`, comes out as a ⚠ row - that is a defect, not a feature.

## Troubleshooting

| Symptom | Cause / fix |
|---------|-------------|
| On start-up the app prints a few red `Error:` lines but the device works | **Expected - this is not your bug.** Two sources are shared with every example: (1) the device receives its **own** broadcast I-Am and logs a decode cascade; (2) a one-time *"UUID has not been set..."* BACnet/SC notice. More: [Troubleshooting](https://bacnetstack.com/documentation/getting-started/troubleshooting/) and [debug logging](https://bacnetstack.com/documentation/using-the-stack/debug-logging/) on bacnetstack.com. |
| CMake error: *"CAS BACnet Stack adapter not found under: ..."* | Submodules not initialized. Run `git submodule update --init --recursive` (or pass `-D CAS_STACK_DIR=...`). |
| `CASBACnetStackDLL.h: No such file or directory` | Same - submodules not checked out. |
| Windows: *"No CMAKE_CXX_COMPILER could be found"* | Install Visual Studio with the "Desktop development with C++" workload, then re-run from a fresh terminal. |
| First build seems stuck for minutes | Normal - it's compiling ~600 stack files. Only the first build is slow. |
| App prints *"Failed to bind UDP port 47808"* | Another BACnet program is already using 47808. Stop it, or run with `--port <n>`. |
| Client sends Who-Is but sees no I-Am | Firewall is blocking UDP 47808, or the client and device are on different subnets (Who-Is is a broadcast). Allow the port; test on the same subnet first. |
| `CreateObject` of anything other than `analog-value` is rejected | Correct - Analog Value is the only object type this example marks creatable (DM-OCD-B). Not a bug. |
| A created Analog Value's `Object_Name` reads back `"Object <type>,<instance>"` | Correct - deliberately left at the stack's generic default; see `docs/objects.json`'s Analog Value entry and the CreateObject/DeleteObject table above. Not a bug. |
| WriteProperty of `Landing_Call_Control` answers `write-access-denied` | The floor is outside 1-10 (`LIFT_LOWEST_FLOOR` / `LIFT_HIGHEST_FLOOR`), the direction is not up/down, or 8 calls are already waiting. The callback has no error code, so the stack answers `write-access-denied` rather than `value-out-of-range` (`TODO.md` item 2). |
| The car takes a while to arrive | It travels a floor every 2 s and holds the door open 3 s at each stop (`LIFT_MILLISECONDS_PER_FLOOR`, `LIFT_DOOR_DWELL_MILLISECONDS`). Watch the `Simulation:` console lines. |
| A schedule transition does not happen after a TimeSynchronization | It does, on the synchronised clock: `Local_Date`/`Local_Time` keep running from the synced moment. Read `Local_Time` to see where the device clock is. |
| The Event Log's `Record_Count` stays 0 | `Enable` starts FALSE and the stack has no call to start it TRUE: write `Enable` TRUE from a client first (`TODO.md` item 1). |
| END_RESTORE is acknowledged but nothing changed, and `System_Status` reads `download-required` | The file written during the restore is not an image this device can apply in full (wrong header, an unreadable line, more than 8 objects, or the same object twice). The console's `CompleteRestore: REJECTED ...` line says which. Restore an image a backup of this device produced. |
