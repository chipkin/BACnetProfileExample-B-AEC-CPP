// SPDX-License-Identifier: CC0-1.0
// Public-domain example code (CC0) - see LICENSE. The CAS BACnet Stack itself is
// a separate, commercially licensed product and is not covered by CC0.
// =============================================================================
// BACnet Profile Example - B-AEC (Advanced Elevator Controller) - C++
//
// This example implements the BACnet "B-AEC" (Advanced Elevator Controller)
// device profile, ANSI/ASHRAE 135-2024 Annex L.13.1: "A B-AEC device performs
// control of elevators. It supports the modification and commanding of its
// elevator objects by another device." A management station writes a landing
// call to the Elevator Group and the car (a simulation here - see section 2)
// answers it; another device can create and delete objects (DM-OCD-B), the
// device logs its own alarms in an Event Log (AE-EL-I-B), runs a Schedule on a
// clock a client synchronises (SCHED-I-B, DM-TS-B), and its configuration can be
// backed up and restored (DM-BR-B). tests/ proves each of these on the wire.
//
// A B-AEC (the Annex L.13 table) must support:
//
//     DS-RP-B, DS-RPM-B       - ReadProperty + ReadPropertyMultiple,
//     DS-WP-B, DS-WPM-B       - WriteProperty + WritePropertyMultiple,
//     DS-COV-B, DS-COVM-B     - SubscribeCOV, SubscribeCOVPropertyMultiple,
//     AE-N-I-B                - generate intrinsic alarm/event notifications,
//     AE-ACK-B, AE-INFO-B     - accept AcknowledgeAlarm, answer GetEventInformation,
//     AE-EL-I-B               - log event notifications in an Event Log,
//     SCHED-I-B               - run a Schedule,
//     DM-DDB-A, DM-DDB-B      - Who-Is/I-Am (initiate and answer),
//     DM-DOB-B                - Who-Has/I-Have,
//     DM-DCC-B                - DeviceCommunicationControl,
//     DM-TS-B (or DM-UTC-B)   - TimeSynchronization (this example: local time),
//     DM-OCD-B                - CreateObject / DeleteObject,
//     DM-RD-B                 - ReinitializeDevice,
//     DM-BR-B                 - backup and restore.
//
// TODO.md lists the stack limits the Wire Tests report as [KNOWN GAP] lines.
//
// THE LANDING CALL. Elevator Group 1 ("Maroon")'s Landing_Call_Control is
// writable: this example registers
// BACnetStack_RegisterCallbackSetElevatorGroupLandingCallControl (section 5), so
// a WriteProperty naming a floor and a direction is accepted and goes to the car
// simulation, which moves Lift 1 to the floor, opens its door and answers the
// call - a real installation forwards it to the elevator. The same
// GetListElevatorGroupLandingCallStatus callback answers reads of both
// Landing_Call_Control and Landing_Calls, told apart by its propertyIdentifier.
//
// Each object has a colour name (the convention shared across this example
// series):
//
//     Device 389014              "Chipkin Example B-AEC"      (instance configurable with --deviceID,
//                                                              Object_Name with --deviceName)
//     Analog Input  1            "Bronze"       (REAL, degrees Celsius; read-only)
//     Binary Input  1            "Emerald"      (active / inactive; read-only)
//     Multi-State Input 1        "Hot Pink"     (state 1..3; read-only)
//     Analog Output 1            "Chartreuse"   (REAL setpoint; commandable)
//     Binary Output 1            "Fuchsia"      (active/inactive; commandable)
//     Multi-State Output 1       "Indigo"       (state 1..3; commandable)
//     Network Port 1             "Vermilion"    (the BACnet/IP port - required)
//     Elevator Group 1           "Maroon"       (groups Mauve; Landing_Call_Control writable)
//     Lift 1                     "Mauve"        (the simulated car - moves to answer landing
//                                                calls; simulated passenger alarm; intrinsic alarming)
//     Escalator 1                "Mint"         (not part of the Elevator Group - escalators
//                                                aren't lifts, so it uses the "no reference" sentinel)
//     Positive Integer Value 1   "Turquoise"    (the Elevator Group's Machine_Room_ID target -
//                                                must be added BEFORE the Elevator Group, below)
//     Notification Class 1       "Crimson"      (routes Mauve's Passenger_Alarm events)
//     Event Log 1                "Beige"        (AE-EL-I-B)
//     Schedule 1 / Calendar 1    "Saffron" / "Cream"   (SCHED-I-B; Saffron writes Chartreuse)
//     File 1                     "Ivory"        (DM-BR-B: holds the configuration image)
//     Analog Value (any)         -              (created and deleted by a client, DM-OCD-B)
//
// ALARMING: Lift 1 ("Mauve") arms an intrinsic ChangeOfState (boolean)
// algorithm on its Passenger_Alarm property, simulated on a 30-second timer
// (Passenger_Alarm is not writable through any API - it reflects a physical
// alarm button in the car).
//
// COV: Analog Input 1 ("Bronze") has both its Present_Value and Status_Flags
// marked subscribable, so one SubscribeCOVPropertyMultiple can name both.
//
// To be a conformant BACnet device (Protocol_Revision 30) each object must
// expose its full set of REQUIRED properties. Most are generated by the stack
// (Object_Identifier, Object_Type, Status_Flags, Object_List, Protocol_*). The
// elevator objects are unusual: the stack stores only a handful of their
// properties (see the comment above BACnetStack_AddElevatorGroupObject /
// BACnetStack_AddLiftOrEscalatorObject in CASBACnetStackDLL.h) - everything else
// comes from this file's Get callbacks. Car_Position, Car_Moving_Direction,
// Car_Door_Status and Passenger_Alarm on a Lift (and Operation_Direction and
// Passenger_Alarm on an Escalator) fail to read if you forget them; Out_Of_Service
// silently reads false and Object_Name "Object <type>,<instance>". Walk every
// callback below when you add an object, and compare its required properties
// with a working one.
//
// Interactive keys (handled by the shared helper): h = help, q = quit,
// up/down = nudge Analog Input 1 by +/-1.1, d = broadcast a Who-Is (DM-DDB-A),
// s = add a Weekly_Schedule entry for right now. There is no key to fire the
// Lift's Passenger_Alarm - it is simulated on a 30-second timer instead
// (BAEC_TEST_PASSENGER_ALARM_SECONDS shortens it for the Wire Tests).
// Command line: --port <n>, --deviceID <n>, --deviceName <text>, --dcc-password <string>, --xml,
// --no-simulated-alarms (turns the 30-second Passenger_Alarm timer off, for test sessions).
//
// All the UDP/stack plumbing lives in common/CASExampleHelper so this file can
// stay focused on the BACnet logic.
// =============================================================================

#include "CASExampleHelper.h"
#include "CASBACnetStackExampleConstants.h"
#include "CASBACnetStackAdapter.h" // the CAS BACnet Stack C API (BACnetStack_*); call
                                    // LoadBACnetFunctions() before any BACnetStack_* call -
                                    // see the top of main() below.

#include <stdio.h>
#include <string.h>
#include <string> // std::string - g_firmwareRevision, built at runtime; see its own comment below
#include <stdlib.h> // strtod(), strtoul() - the backup image parser
#include <time.h> // time() - the device clock and the Passenger_Alarm simulation timer
#include <chrono> // std::chrono::steady_clock - the elevator car simulation's timing

#if defined(_WIN32)
#include <windows.h> // Sleep()
#else
#include <unistd.h>  // usleep()
#endif

using namespace CASBACnetStackExampleConstants;

// -----------------------------------------------------------------------------
// 1. Configuration: the device's identity, its objects and their values
// -----------------------------------------------------------------------------
static const char* APP_NAME = "BACnet B-AEC (Advanced Elevator Controller) Example - C++";
static const char* APP_VERSION = "1.5.0\";

// The device instance. BACnet requires this to be configurable, so it defaults
// to 389014 and can be overridden on the command line with --deviceID.
static uint32_t g_deviceInstance = 389014;

// ---- Device identity: CHANGE ALL OF THIS BEFORE YOU SHIP --------------------
// Everything in this block is read by clients and shown to the operator in every
// discovery tool on the network. Left as-is, your product will appear on a real
// site announcing itself as a Chipkin demo. None of it is cosmetic:
// Object_Name must be unique across the BACnet internetwork, and Model_Name /
// Vendor_Identifier are what a building operator uses to identify your device.
// The full checklist for a new device:
//   https://bacnetstack.com/documentation/getting-started/new-device-checklist/
// -----------------------------------------------------------------------------

// Your BACnet Vendor Identifier. 389 = Chipkin Automation Systems; change this
// to YOUR company's vendor ID before shipping a product. Vendor IDs are assigned
// by ASHRAE - request one (free) at https://bacnet.org/assigned-vendor-ids/.
// Update VENDOR_NAME below to match.
static const uint32_t VENDOR_IDENTIFIER = 389;

// This device's Object_Name - the DEFAULT one. Object_Name MUST BE UNIQUE ACROSS
// THE BACNET INTERNETWORK (cl. 12.1.1.4) - two devices answering with the same
// Object_Name is a spec violation, and nothing on the wire flags it as an error
// (see TUTORIAL.md's silent-failure table). So it must be per-unit configurable,
// exactly like the instance: this example takes it at start-up with
// --deviceName <text> (common/ ParseDeviceNameArg, read into g_deviceName in
// main()); DEVICE_NAME is only what a unit announces when nobody configured it.
// In your product, configure the name per unit (a serial number, DIP switches, a
// config file, or this argument) and change the default below to something that
// says "not configured yet".
static const char* DEVICE_NAME = "Chipkin Example B-AEC";
static const char* g_deviceName = DEVICE_NAME; // --deviceName, or the default
// The Device object's Description. Keep it under 255 characters: the stack
// holds at most STACK_OPTION_MAX_CHARACTER_STRING_SIZE - 1 (255) octets from a
// callback and refuses a longer value, so the property would read as "".
static const char* DEVICE_DESCRIPTION =
    "Chipkin CAS BACnet Stack example - B-AEC (Advanced Elevator Controller) profile. "
    "Commands three outputs and the landing calls, creates and deletes Analog Values, "
    "keeps an Event Log, runs a Schedule, and backs up and restores its configuration."; // CHANGE THIS: what YOUR device actually is.

// Device identity strings (read by clients, and used to populate I-Am).
static const char* VENDOR_NAME = "Chipkin Automation Systems"; // CHANGE THIS: must match VENDOR_IDENTIFIER above.
static const char* MODEL_NAME = "CAS BACnet Stack Example - B-AEC"; // CHANGE THIS: your model designation - what a building operator reads to identify your device.

// DeviceCommunicationControl / ReinitializeDevice password. A management station
// may include a password with either request (including the backup and restore
// states of ReinitializeDevice, DM-BR-B); the device accepts the command only if it
// matches. "" accepts any request (no password required). --dcc-password <string>
// sets it at start-up (CASExampleHelper::ParseDccPasswordArg). Change the default to
// your device's secret before shipping. It crosses the wire in PLAINTEXT - a guard
// against accidents, not a security boundary.
static const char* DEFAULT_DCC_PASSWORD = "";  // "" = no password required
static const char* g_dccPassword = DEFAULT_DCC_PASSWORD;

// Application_Software_Version (12) is just APP_VERSION - one source of
// truth, so it can never drift from what --version/the startup banner
// prints.
//
// Firmware_Revision (44) is meant to name the underlying platform/stack,
// not this example's own version - built at runtime from the CAS BACnet
// Stack's own BACnetStack_GetAPIMajorVersion()/etc. (the same 4 calls
// common/CASExampleHelper.cpp's PrintVersion() already uses for the
// startup banner's "CAS BACnet Stack version: X.Y.Z.W" line), so it can
// never go stale either - see g_firmwareRevision below, populated once
// right after LoadBACnetFunctions() succeeds (those functions are what
// the version getters themselves are, so they must be loaded first).
static std::string g_firmwareRevision;

// The base sensor objects (all instance 1) and their colour names. Every example
// in the series carries these three plus the Network Port.
static const uint32_t ANALOG_INPUT_INSTANCE = 1;       // "Bronze"
static const uint32_t BINARY_INPUT_INSTANCE = 1;       // "Emerald"
static const uint32_t MULTI_STATE_INPUT_INSTANCE = 1;  // "Hot Pink"
static const uint32_t MULTI_STATE_INPUT_NUMBER_OF_STATES = 3;

// --- The three commandable outputs (DS-WP-B) ---------------------------------
static const uint32_t ANALOG_OUTPUT_INSTANCE = 1;        // "Chartreuse"
static const uint32_t BINARY_OUTPUT_INSTANCE = 1;        // "Fuchsia"
static const uint32_t MULTI_STATE_OUTPUT_INSTANCE = 1;   // "Indigo"
static const uint32_t MULTI_STATE_OUTPUT_NUMBER_OF_STATES = 3;
static const uint32_t BACNET_PRIORITY_ARRAY_SIZE = 16;

// A BACnet commandable value: a 16-slot Priority_Array plus a Relinquish_Default.
// Each slot is either null (relinquished) or holds a commanded value. A real
// device would map the resolved Present_Value onto its physical output; here we
// just store the commands. The values are kept as double and cast per object
// type (REAL for AO, 0/1 for BO, state number for MSO).
struct Commandable {
    bool isSet[16];          // is slot i (1..16) commanded?
    double value[16];        // the commanded value at slot i
    double relinquishDefault; // used when every slot is null
};

// The { { false }, { 0 }, default } initializer zero-fills all 16 slots of isSet
// and value (C++ aggregate rules: the remaining elements are value-initialized),
// so every priority slot starts null and Present_Value reports relinquishDefault.
static Commandable g_analogOutput = { { false }, { 0 }, 20.0 }; // setpoint, default 20.0 C
static Commandable g_binaryOutput = { { false }, { 0 }, 0.0 };  // default inactive (0)
static Commandable g_multiStateOutput = { { false }, { 0 }, 1.0 }; // default state 1

// A WriteProperty to a commandable Present_Value carries a priority 1..16. When a
// client omits it, BACnet uses 16 (the lowest priority) - so normalise anything
// out of range to 16, matching the stack's own behaviour.
static uint8_t EffectivePriority(uint8_t priority) {
    return (priority >= 1 && priority <= BACNET_PRIORITY_ARRAY_SIZE) ? priority : 16;
}

// Store a commanded value at a priority slot (a WriteProperty of a value).
static void CommandWrite(Commandable* c, uint8_t priority, double value) {
    const uint8_t p = EffectivePriority(priority);
    c->isSet[p - 1] = true;
    c->value[p - 1] = value;
}

// Relinquish (clear) a priority slot - i.e. a WriteProperty of NULL.
static void CommandRelinquish(Commandable* c, uint8_t priority) {
    const uint8_t p = EffectivePriority(priority);
    c->isSet[p - 1] = false;
}

// Resolve which Commandable an (objectType, objectInstance) maps to, or NULL.
static Commandable* GetCommandable(uint16_t objectType, uint32_t objectInstance) {
    if (objectType == OBJECT_TYPE_ANALOG_OUTPUT && objectInstance == ANALOG_OUTPUT_INSTANCE) {
        return &g_analogOutput;
    }
    if (objectType == OBJECT_TYPE_BINARY_OUTPUT && objectInstance == BINARY_OUTPUT_INSTANCE) {
        return &g_binaryOutput;
    }
    if (objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT && objectInstance == MULTI_STATE_OUTPUT_INSTANCE) {
        return &g_multiStateOutput;
    }
    return NULL;
}

// Is this read a single Priority_Array element (Priority_Array[1..16])? If so,
// report whether that slot is commanded (*slotIsSet) and its value (*slotValue).
// The typed Get callbacks use this to serve a commandable object's Priority_Array
// and to let the stack compute Present_Value from the highest non-null slot.
static bool ReadPrioritySlot(const Commandable* c, uint32_t propertyIdentifier,
                             bool useArrayIndex, uint32_t propertyArrayIndex,
                             bool* slotIsSet, double* slotValue) {
    if (propertyIdentifier != PROPERTY_IDENTIFIER_PRIORITY_ARRAY || !useArrayIndex ||
        propertyArrayIndex < 1 || propertyArrayIndex > BACNET_PRIORITY_ARRAY_SIZE) {
        return false;
    }
    *slotIsSet = c->isSet[propertyArrayIndex - 1];
    *slotValue = c->value[propertyArrayIndex - 1];
    return true;
}

// --- Analog Values a client creates (DM-OCD-B) -------------------------------
// The device advertises Analog Value as creatable (BACnetStack_SetObjectTypeCreatable,
// set up in main()) and the CreateObject/DeleteObject callbacks (section 12) let
// a client add and remove Analog Value instances at runtime. It is the ONLY
// creatable object type here; every other object is added once at start-up.
//
// A created Analog Value's value lives in this table, not in the stack's own
// per-object storage. BACnetStack_RegisterCallbackCreateObject's doc comment in
// CASBACnetStackDLL.h says why: the callback fires BEFORE the object exists in
// the stack's database, so the application allocates its own storage. The
// Analog Value branches of GetPropertyReal/SetPropertyReal consult only it.
static const uint32_t MAX_CREATED_ANALOG_VALUES = 8; // an arbitrary, documented cap - see CreateObject's "no space" path below
struct CreatedAnalogValue {
    bool inUse;
    uint32_t objectInstance;
    float presentValue; // Present_Value has NO stack default for a non-commandable Analog Value
                         // (the stack's property profile) - this file owns it entirely.
};
static CreatedAnalogValue g_createdAnalogValues[MAX_CREATED_ANALOG_VALUES];

static CreatedAnalogValue* FindCreatedAnalogValue(const uint32_t objectInstance) {
    for (uint32_t i = 0; i < MAX_CREATED_ANALOG_VALUES; ++i) {
        if (g_createdAnalogValues[i].inUse && g_createdAnalogValues[i].objectInstance == objectInstance) {
            return &g_createdAnalogValues[i];
        }
    }
    return NULL;
}

static CreatedAnalogValue* FindFreeAnalogValueSlot(void) {
    for (uint32_t i = 0; i < MAX_CREATED_ANALOG_VALUES; ++i) {
        if (!g_createdAnalogValues[i].inUse) {
            return &g_createdAnalogValues[i];
        }
    }
    return NULL;
}

// The Network Port object - every BACnet device must have one. It represents
// the BACnet/IP port this device communicates on.
static const uint32_t NETWORK_PORT_INSTANCE = 1;       // "Vermilion"

// BACnet/IP addressing the Network Port reports. The IP address and subnet mask
// are filled in at start-up from the host's primary interface; the gateway is
// left unset (0.0.0.0) for this example. The stack also uses IP_Address +
// BACnet_IP_UDP_Port to build the port's MAC_Address automatically.
static uint8_t g_ipAddress[4] = { 0, 0, 0, 0 };
static uint8_t g_ipSubnetMask[4] = { 0, 0, 0, 0 };
static uint8_t g_ipDefaultGateway[4] = { 0, 0, 0, 0 };
static uint16_t g_bacnetIpUdpPort = 47808;

// Analog Input 1's live present value (degrees Celsius). Starts at 21.5 and is
// nudged by the up/down arrow keys - this is also the DS-COVM-B demonstration
// value: a SubscribeCOVPropertyMultiple naming Present_Value AND Status_Flags
// fires one multi-property notification when this changes.
static float g_analogInput1Value = 21.5f;

// Analog Input 1's COV_Increment (cl. 12.2.16): the smallest Present_Value change
// that sends a COV notification to a SubscribeCOV subscriber. Analog Input 1
// supports COV reporting, so cl. 12.2 footnote 2 REQUIRES this property; the stack
// leaves it absent unless the application enables it (see the setup in main()).
// 1.0 deg C: each up/down nudge (1.1) notifies. Not writable.
static const uint32_t PROPERTY_IDENTIFIER_COV_INCREMENT = 22;
static const float ANALOG_INPUT_COV_INCREMENT = 1.0f;

// --- The elevator objects: type and property numbers -------------------------
// Object-type and property-identifier numbers not already in
// CASBACnetStackExampleConstants.h (ANSI/ASHRAE 135-2024 clause 21).
static const uint16_t OBJECT_TYPE_ELEVATOR_GROUP = 57;
static const uint16_t OBJECT_TYPE_ESCALATOR = 58;
static const uint16_t OBJECT_TYPE_LIFT = 59;
static const uint16_t OBJECT_TYPE_POSITIVE_INTEGER_VALUE = 48;

static const uint32_t PROPERTY_IDENTIFIER_ASSIGNED_LANDING_CALLS = 447;
static const uint32_t PROPERTY_IDENTIFIER_CAR_DOOR_STATUS = 450;
static const uint32_t PROPERTY_IDENTIFIER_CAR_MOVING_DIRECTION = 457;
static const uint32_t PROPERTY_IDENTIFIER_CAR_POSITION = 458;
static const uint32_t PROPERTY_IDENTIFIER_ESCALATOR_MODE = 462;
static const uint32_t PROPERTY_IDENTIFIER_FAULT_SIGNALS = 463;
static const uint32_t PROPERTY_IDENTIFIER_GROUP_MODE = 467;
static const uint32_t PROPERTY_IDENTIFIER_LANDING_CALL_CONTROL = 471; // writable (section 5)
static const uint32_t PROPERTY_IDENTIFIER_LANDING_CALLS = 470;
static const uint32_t PROPERTY_IDENTIFIER_LANDING_DOOR_STATUS = 472;
static const uint32_t PROPERTY_IDENTIFIER_OPERATION_DIRECTION = 477;
static const uint32_t PROPERTY_IDENTIFIER_PASSENGER_ALARM = 478;
static const uint32_t PROPERTY_IDENTIFIER_POWER_MODE = 479;
static const uint32_t PROPERTY_IDENTIFIER_REGISTERED_CAR_CALL = 480;

// BACnetLiftCarDirection (135-2024 cl. 21; BACnetLiftCarDirection.h)
static const uint32_t LIFT_CAR_DIRECTION_NONE = 1;
static const uint32_t LIFT_CAR_DIRECTION_STOPPED = 2;
static const uint32_t LIFT_CAR_DIRECTION_UP = 3;
static const uint32_t LIFT_CAR_DIRECTION_DOWN = 4;
// BACnetLandingCallStatus's command CHOICE, as the landing-call callbacks pass it
// (BACnetLandingCallStatus.h): 1 = direction, 2 = destination.
static const uint8_t LANDING_CALL_COMMAND_DIRECTION = 1;
static const uint8_t LANDING_CALL_COMMAND_DESTINATION = 2;
// BACnetDoorStatusEnum (BACnetDoorStatus.h) - shared with Access Door / the Lift's
// per-door Car_Door_Status and Landing_Door_Status arrays.
static const uint32_t DOOR_STATUS_CLOSED = 0;
static const uint32_t DOOR_STATUS_OPENED = 1;
// BACnetLiftGroupModeEnum (BACnetLiftGroupMode.h)
static const uint32_t LIFT_GROUP_MODE_NORMAL = 1;
// BACnetEscalatorOperationDirectionEnum (BACnetEscalatorOperationDirection.h)
static const uint32_t ESCALATOR_OPERATION_DIRECTION_UP_RATED_SPEED = 2;
// BACnetEscalatorModeEnum (BACnetEscalatorMode.h)
static const uint32_t ESCALATOR_MODE_UP = 2;

// --- Elevator Group 1 "Maroon", Lift 1 "Mauve", Escalator 1 "Mint" -----------
// Maroon groups Mauve (isGroupOfLifts = true); Mint is NOT part of an Elevator
// Group of Lifts, so it is added with the spec's "no reference" sentinel
// (4194303, NETWORK_PORT_REFERENCE_PORT_NONE reused - the same constant serves
// both "no reference" sentinels in the stack API).
static const uint32_t ELEVATOR_GROUP_INSTANCE = 1;      // "Maroon"
static const uint32_t LIFT_INSTANCE = 1;                // "Mauve"
static const uint32_t ESCALATOR_INSTANCE = 1;            // "Mint"
static const uint8_t ELEVATOR_GROUP_ID = 1;               // shared by Maroon and Mauve
static const uint8_t LIFT_INSTALLATION_ID = 1;
static const uint8_t ESCALATOR_GROUP_ID = 1;               // Mint is not grouped, but still carries an ID
static const uint8_t ESCALATOR_INSTALLATION_ID = 1;
// BACnetStack_AddElevatorGroupObject's machineRoomId names a Positive Integer
// Value object (instance 1, colour "Turquoise") that
// THIS APPLICATION must add first - see the AddElevatorGroupObject call below
// for why its own doc comment's "the stack will create it" is not what happens.
static const uint32_t MACHINE_ROOM_ID_INSTANCE = 1;      // "Turquoise"
static const uint32_t MACHINE_ROOM_ID_VALUE = 100;        // an arbitrary plausible room id
static const uint32_t LIFT_NUMBER_OF_DOORS = 1;            // this Lift has one door (index 1)

static bool g_liftOutOfService = false;
// The alarm source: Passenger_Alarm is not writable through any API in this
// stack (a real installation drives it from hardware) - see the file header
// comment for how this example simulates it on a timer instead of a key/write.
static bool g_liftPassengerAlarm = false;

static bool g_escalatorOutOfService = false;
static bool g_escalatorPassengerAlarm = false;
static bool g_escalatorPowerMode = true; // powered on

// --- Alarms (AE-N-I-B): Notification Class 1 "Crimson" routes Mauve's alarms -
static const uint32_t NOTIFICATION_CLASS_INSTANCE = 1;     // "Crimson"
// Notification priorities for the three transitions (lower = more urgent). The
// to-fault priority is supplied for completeness, but this example's
// ChangeOfState algorithm has no fault source, so to-fault is left disabled below.
static const uint8_t NC_PRIORITY_TO_OFFNORMAL = 100;
static const uint8_t NC_PRIORITY_TO_FAULT = 50;
static const uint8_t NC_PRIORITY_TO_NORMAL = 200;

// Where Mauve's alarms are sent. This example seeds the ADDRESS form of a
// recipient, defaulting to the LOCAL SUBNET BROADCAST
// with UNCONFIRMED notifications, so any BACnet client on the subnet sees the
// alarm without us knowing its address ahead of time. This entry is the DEFAULT:
// the Recipient_List is also WRITABLE (see main()), so a management station can
// redirect the alarms at run time. AE-CRL-B is not a required BIBB here, but a
// READ-ONLY Recipient_List (in a device without a Notification Forwarder) would
// have to be the one entry cl. 12.21 defines - local broadcast (no MAC address),
// Process Identifier 0 - and this default is a subnet-broadcast address with
// Process Identifier 1. A written list lives for the life of the process, like
// every other value this example holds; a restart brings back this default.
static const uint32_t RECIPIENT_PROCESS_IDENTIFIER = 1;
static const uint32_t PROPERTY_IDENTIFIER_RECIPIENT_LIST = 102;
static const bool RECIPIENT_USE_BROADCAST = true;
static uint8_t RECIPIENT_IP[4] = { 0, 0, 0, 0 };  // used when not broadcasting

// How often (seconds of uptime) the simulated Passenger_Alarm condition flips.
// A real device would drive g_liftPassengerAlarm from an actual alarm input.
// TEST-ONLY HOOK: the environment variable BAEC_TEST_PASSENGER_ALARM_SECONDS=<n>
// (1..3600) shortens the period so a Wire Test sees transitions in seconds. It is
// not a command-line option and changes nothing a BACnet client can reach; see
// tests/README.md.
static const time_t PASSENGER_ALARM_SIMULATION_PERIOD_SECONDS = 30;
static const char* const TEST_PASSENGER_ALARM_SECONDS_VARIABLE = "BAEC_TEST_PASSENGER_ALARM_SECONDS";
static time_t g_passengerAlarmPeriodSeconds = PASSENGER_ALARM_SIMULATION_PERIOD_SECONDS;
// --no-simulated-alarms: the timer never flips Passenger_Alarm, so it stays cleared and the device has no
// active event (BTL 9.8.1 GetEventInformation with no active events needs that). Default: the timer runs.
static bool g_simulatedAlarms = true;

// --help lists this example's own option after the shared ones (main() registers
// this with CASExampleHelper::SetExampleOptionsHelp).
static void PrintExampleOptions() {
    printf("  --no-simulated-alarms\n");
    printf("                    Turn the simulated Passenger_Alarm timer off. The alarm\n");
    printf("                    then stays cleared, so the device has no active event.\n");
    printf("                    Default: the timer flips the alarm every 30 s.\n");
}

// An environment variable's value, or "" if it is not set.
static std::string EnvironmentVariable(const char* name) {
#if defined(_WIN32)
    char* value = NULL;
    size_t length = 0;
    std::string result;
    if (_dupenv_s(&value, &length, name) == 0 && value != NULL) {
        result = value;
    }
    free(value);
    return result;
#else
    const char* value = getenv(name);
    return value != NULL ? std::string(value) : std::string();
#endif
}

// --- Event Log 1 "Beige" (AE-EL-I-B) -----------------------------------------
// Every property BACnetStack_AddEventLogObject exposes (Enable, Buffer_Size,
// Record_Count, Total_Record_Count, Log_Buffer, ...) is held by the stack
// itself, not served through this file's Get/Set callbacks - see the doc comment
// on BACnetStack_AddEventLogObject in CASBACnetStackDLL.h. This example does not
// enable the optional Start_Time/Stop_Time (cl. 12.27).
static const uint16_t OBJECT_TYPE_EVENT_LOG = 25;            // "Beige"
static const uint32_t EVENT_LOG_INSTANCE = 1;                // "Beige"
static const uint32_t EVENT_LOG_MAX_BUFFER_SIZE = 100;       // records held in memory
static const uint32_t PROPERTY_IDENTIFIER_ENABLE = 133;      // Event Log 1 (Beige) Log_Enable

// --- Schedule 1 "Saffron" and Calendar 1 "Cream" (SCHED-I-B) -----------------
// Saffron drives Analog Output 1 "Chartreuse" at SCHEDULE_WRITE_PRIORITY
// whenever a Weekly_Schedule or Exception_Schedule entry is active;
// Schedule_Default applies the rest of the time.
static const uint16_t OBJECT_TYPE_SCHEDULE = 17;
static const uint16_t OBJECT_TYPE_CALENDAR = 6;
static const uint32_t SCHEDULE_INSTANCE = 1;                 // "Saffron"
static const uint32_t CALENDAR_INSTANCE = 1;                 // "Cream"
static const uint8_t SCHEDULE_WRITE_PRIORITY = 8;            // mid-range: below manual overrides at 1-7
static const float SCHEDULE_DEFAULT_VALUE = 20.0f;           // Chartreuse's steady-state setpoint
static const float SCHEDULE_DEMO_VALUE = 75.0f;              // the value a scheduled/demo transition applies
static const float SCHEDULE_EXCEPTION_VALUE = 5.0f;          // the value the one-off exception applies

// --- File 1 "Ivory": the backup and restore payload (DM-BR-B) ----------------
// A small in-memory stream-access file. A backup writes the configuration image
// into it and the client reads it with AtomicReadFile; a restore is the reverse
// (sections 10 and 11).
static const uint16_t OBJECT_TYPE_FILE = 10;
static const uint32_t FILE_INSTANCE = 1;                     // "Ivory"
static const uint32_t FILE_ACCESS_METHOD_STREAM = 1;
static const uint32_t FILE_MAX_SIZE = 4096;
static uint8_t g_fileData[FILE_MAX_SIZE];
static uint32_t g_fileDataLength = 0;
static bool g_fileArchive = false;
static const uint32_t PROPERTY_IDENTIFIER_FILE_SIZE = 42;
static const uint32_t PROPERTY_IDENTIFIER_FILE_TYPE = 43;
static const uint32_t PROPERTY_IDENTIFIER_MODIFICATION_DATE = 71;
static const uint32_t PROPERTY_IDENTIFIER_ARCHIVE = 13;
static const uint32_t PROPERTY_IDENTIFIER_READ_ONLY = 99;
// File_Type (CharacterString, required, no stack default): what kind of content
// the file holds. Ivory is an opaque backup image.
static const char* FILE_TYPE = "application/octet-stream";

// -----------------------------------------------------------------------------
// 2. The elevator car simulation: moves Lift 1 to answer landing calls (not
//    BACnet code)
//
// The car behind Lift 1 "Mauve" stands in for the elevator machinery a real
// B-AEC drives over its own bus, so what a B-AEC is for ("performs control of
// elevators", L.13.1) can be watched on the wire. The BACnet part is what a
// landing call does to it:
//
//   a WriteProperty of Elevator Group 1's Landing_Call_Control (cl. 12.58.10: "A
//   write to this property is equivalent to a passenger pressing a call button at
//   a landing") puts the call on the group's Landing_Calls list (12.58.9) and on
//   the car's Assigned_Landing_Calls (12.59.11). The car then moves one floor per
//   LIFT_MILLISECONDS_PER_FLOOR - Car_Position (12.59.14) counts the floors and
//   Car_Moving_Direction (12.59.15) reads UP or DOWN - stops at every floor that
//   has a call, opens its door (Car_Door_Status, 12.59.17) for
//   LIFT_DOOR_DWELL_MILLISECONDS, which answers the call (it leaves both lists),
//   and closes it again. Idle, the car is STOPPED with its door CLOSED.
//
// When it fails: a landing call for a floor this installation does not have
// (outside LIFT_LOWEST_FLOOR..LIFT_HIGHEST_FLOOR), or one more than
// MAX_LANDING_CALLS can hold, is refused - the WriteProperty answers an Error and
// the car does not move (see SetElevatorGroupLandingCallControl).
//
// The calls are served first come, first served, stopping on the way at any
// floor that also has a call. A real group dispatcher is far smarter; replace
// this block with the interface to your elevator controller.
// -----------------------------------------------------------------------------
static const uint8_t LIFT_LOWEST_FLOOR = 1;
static const uint8_t LIFT_HIGHEST_FLOOR = 10;
static const uint8_t LIFT_START_FLOOR = 3;                  // where the car is at power-on
static const uint32_t LIFT_MILLISECONDS_PER_FLOOR = 2000;  // travel time between adjacent floors
static const uint32_t LIFT_DOOR_DWELL_MILLISECONDS = 3000; // how long the door stays open at a stop
static const uint32_t MAX_LANDING_CALLS = 8;               // outstanding landing calls the group holds

enum class LiftCarPhase { Idle, Moving, DoorOpen };

struct LandingCall {
    uint8_t floorNumber;
    uint32_t direction; // BACnetLiftCarDirection UP or DOWN - the button the passenger pressed
};

struct LiftCar {
    uint8_t position = LIFT_START_FLOOR;
    uint32_t movingDirection = LIFT_CAR_DIRECTION_STOPPED;
    uint32_t doorStatus = DOOR_STATUS_CLOSED;
    LiftCarPhase phase = LiftCarPhase::Idle;
    std::chrono::steady_clock::time_point phaseDeadline;
    LandingCall calls[MAX_LANDING_CALLS] = {};
    uint32_t callCount = 0;
};
static LiftCar g_liftCar;

// --- Elevator Group 1 "Maroon"'s Landing_Call_Control -------------------------
// The last landing call written to Landing_Call_Control, which a read of the
// property returns (12.58.10 does not say what it reads back; the last command is
// the useful answer). hasValue=false means nothing has been written since
// power-on; Landing_Call_Control then reads as floor 0, direction none (see
// GetListElevatorGroupLandingCallStatus).
struct LastLandingCallControl {
    bool hasValue = false;
    uint8_t floorNumber = 0;
    uint8_t commandChoice = 0;
    uint32_t direction = 0;
    uint8_t destination = 0;
};
static LastLandingCallControl g_lastLandingCallControl;

// Tell the stack a car property changed, so COV subscribers hear about it.
static void LiftCarPropertyChanged(const uint32_t propertyIdentifier) {
    BACnetStack_UpdateValue(g_deviceInstance, OBJECT_TYPE_LIFT, LIFT_INSTANCE, propertyIdentifier);
}

// The car is at a floor that has a call: stop, open the door, and answer every
// call at this floor.
static void LiftCarOpenDoor(const std::chrono::steady_clock::time_point now) {
    uint32_t keptCalls = 0;
    for (uint32_t callIndex = 0; callIndex < g_liftCar.callCount; ++callIndex) {
        if (g_liftCar.calls[callIndex].floorNumber != g_liftCar.position) {
            g_liftCar.calls[keptCalls++] = g_liftCar.calls[callIndex];
        }
    }
    g_liftCar.callCount = keptCalls;
    g_liftCar.movingDirection = LIFT_CAR_DIRECTION_STOPPED;
    g_liftCar.doorStatus = DOOR_STATUS_OPENED;
    g_liftCar.phase = LiftCarPhase::DoorOpen;
    g_liftCar.phaseDeadline = now + std::chrono::milliseconds(LIFT_DOOR_DWELL_MILLISECONDS);
    LiftCarPropertyChanged(PROPERTY_IDENTIFIER_CAR_MOVING_DIRECTION);
    LiftCarPropertyChanged(PROPERTY_IDENTIFIER_CAR_DOOR_STATUS);
    printf("Simulation: Lift 1 (Mauve) stopped at floor %u, door OPEN (%u call(s) still waiting)\n",
           g_liftCar.position, g_liftCar.callCount);
}

static bool LiftCarHasCallAt(const uint8_t floorNumber) {
    for (uint32_t callIndex = 0; callIndex < g_liftCar.callCount; ++callIndex) {
        if (g_liftCar.calls[callIndex].floorNumber == floorNumber) {
            return true;
        }
    }
    return false;
}

// Called on every pass of the main loop: advance the car by the time that has passed.
static void LiftCarTick() {
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    switch (g_liftCar.phase) {
        case LiftCarPhase::Idle:
            if (g_liftCar.callCount == 0) {
                return;
            }
            if (LiftCarHasCallAt(g_liftCar.position)) {
                LiftCarOpenDoor(now); // a call at the floor the car is already on
                return;
            }
            g_liftCar.movingDirection = (g_liftCar.calls[0].floorNumber > g_liftCar.position)
                                            ? LIFT_CAR_DIRECTION_UP : LIFT_CAR_DIRECTION_DOWN;
            g_liftCar.phase = LiftCarPhase::Moving;
            g_liftCar.phaseDeadline = now + std::chrono::milliseconds(LIFT_MILLISECONDS_PER_FLOOR);
            LiftCarPropertyChanged(PROPERTY_IDENTIFIER_CAR_MOVING_DIRECTION);
            printf("Simulation: Lift 1 (Mauve) leaves floor %u going %s for floor %u\n", g_liftCar.position,
                   g_liftCar.movingDirection == LIFT_CAR_DIRECTION_UP ? "UP" : "DOWN",
                   g_liftCar.calls[0].floorNumber);
            return;
        case LiftCarPhase::Moving:
            if (now < g_liftCar.phaseDeadline) {
                return;
            }
            g_liftCar.position = (uint8_t)(g_liftCar.movingDirection == LIFT_CAR_DIRECTION_UP
                                               ? g_liftCar.position + 1 : g_liftCar.position - 1);
            LiftCarPropertyChanged(PROPERTY_IDENTIFIER_CAR_POSITION);
            printf("Simulation: Lift 1 (Mauve) at floor %u\n", g_liftCar.position);
            if (LiftCarHasCallAt(g_liftCar.position)) {
                LiftCarOpenDoor(now);
            } else {
                g_liftCar.phaseDeadline += std::chrono::milliseconds(LIFT_MILLISECONDS_PER_FLOOR);
            }
            return;
        case LiftCarPhase::DoorOpen:
            if (now < g_liftCar.phaseDeadline) {
                return;
            }
            g_liftCar.doorStatus = DOOR_STATUS_CLOSED;
            g_liftCar.phase = LiftCarPhase::Idle;
            LiftCarPropertyChanged(PROPERTY_IDENTIFIER_CAR_DOOR_STATUS);
            printf("Simulation: Lift 1 (Mauve) door CLOSED at floor %u\n", g_liftCar.position);
            return;
    }
}

// -----------------------------------------------------------------------------
// 3. Property Get callbacks: answer a client's ReadProperty
//    https://bacnetstack.com/documentation/using-the-stack/serving-property-values/
//
// The stack calls these when a client reads a property, one callback per data
// type. Return true (and fill *value) for an (object, property) pair you serve,
// and false for anything else.
//
// A false return is not always an error on the wire. The stack answers an error
// only for the few properties it will not invent (Present_Value,
// Number_Of_States, Relinquish_Default, Local_Date, Local_Time, and some File,
// Lift and Escalator properties such as Car_Position and Passenger_Alarm). For
// any other property it substitutes a default: Object_Name "Object
// <type>,<instance>", Units no-units, otherwise a zero value. The last
// argument, errorCode, is read only when you return false: set it only where
// this device knows the read is wrong (here, only State_Text with an index past
// the end).
//
// Adding an object? Most callbacks match on type AND instance, so a new instance
// falls through them silently. Walk every callback below when you add one, then
// read back every required property of the new object and compare it with a
// working one (TUTORIAL.md).
// -----------------------------------------------------------------------------

// REAL (floating point) - the Analog Input's Present_Value.
bool GetPropertyReal(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     float* value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode; // every decline here leaves the error to the stack (see the section comment)
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType == OBJECT_TYPE_ANALOG_INPUT &&
        objectInstance == ANALOG_INPUT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // ON REAL HARDWARE: return the live sensor reading here. Read it from a
        // cached variable that your hardware updates (as g_analogInput1Value is),
        // NOT directly from a slow/blocking device: this callback runs on the
        // BACnetStack_Tick() thread, so blocking it delays all BACnet processing.
        *value = g_analogInput1Value;
        return true;
    }
    if (objectType == OBJECT_TYPE_ANALOG_INPUT &&
        objectInstance == ANALOG_INPUT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_COV_INCREMENT) {
        *value = ANALOG_INPUT_COV_INCREMENT;
        return true;
    }
    // Analog Output 1 (Chartreuse) - commandable. Serve
    // its Priority_Array slots and Relinquish_Default; a null slot declines so
    // GetPropertyBool below answers "slot is null".
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_ANALOG_OUTPUT) {
        bool slotIsSet = false;
        double slotValue = 0.0;
        if (ReadPrioritySlot(c, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                             &slotIsSet, &slotValue)) {
            if (!slotIsSet) {
                return false;
            }
            *value = (float)slotValue;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
            *value = (float)c->relinquishDefault;
            return true;
        }
    }
    // DM-OCD-B: Present_Value of a runtime-created Analog Value (see the
    // CreateObject/DeleteObject callbacks and g_createdAnalogValues above).
    if (objectType == OBJECT_TYPE_ANALOG_VALUE && propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        const CreatedAnalogValue* av = FindCreatedAnalogValue(objectInstance);
        if (av != NULL) {
            *value = av->presentValue;
            return true;
        }
    }
    return false;
}

// ENUMERATED - the Binary Input's Present_Value, the Analog Input's Units, and
// every elevator-family enumerated property (Car_Moving_Direction, Operation_Direction,
// Group_Mode, Escalator_Mode, Car_Door_Status).
bool GetPropertyEnumerated(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           uint32_t* value, const bool useArrayIndex,
                           const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType == OBJECT_TYPE_BINARY_INPUT &&
        objectInstance == BINARY_INPUT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
            *value = 1; // active
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_POLARITY) {
            *value = POLARITY_NORMAL; // required property of a Binary Input
            return true;
        }
    }
    // Binary Output 1 (Fuchsia) - commandable Present_Value
    // plus its required Polarity.
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_BINARY_OUTPUT) {
        bool slotIsSet = false;
        double slotValue = 0.0;
        if (ReadPrioritySlot(c, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                             &slotIsSet, &slotValue)) {
            if (!slotIsSet) {
                return false;
            }
            *value = (uint32_t)slotValue;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
            *value = (uint32_t)c->relinquishDefault;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_POLARITY) {
            *value = POLARITY_NORMAL; // required property of a Binary Output
            return true;
        }
    }
    // Units is REQUIRED on an Analog Input AND on an Analog Output. Serve BOTH -
    // an Analog Output without this silently reads back "no units" (a false
    // return here is not an error: the stack substitutes no-units).
    if (propertyIdentifier == PROPERTY_IDENTIFIER_UNITS &&
        ((objectType == OBJECT_TYPE_ANALOG_INPUT && objectInstance == ANALOG_INPUT_INSTANCE) ||
         (objectType == OBJECT_TYPE_ANALOG_OUTPUT && objectInstance == ANALOG_OUTPUT_INSTANCE))) {
        *value = ENGINEERING_UNITS_DEGREES_CELSIUS;
        return true;
    }
    if (objectType == OBJECT_TYPE_NETWORK_PORT &&
        objectInstance == NETWORK_PORT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_BACNET_IP_MODE) {
        *value = BACNET_IP_MODE_NORMAL; // not foreign-device, not BBMD
        return true;
    }

    // --- The elevator objects -----------------------------------------------
    if (objectType == OBJECT_TYPE_ELEVATOR_GROUP && objectInstance == ELEVATOR_GROUP_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_GROUP_MODE) {
        // Enabled automatically because isGroupOfLifts=true was passed to
        // BACnetStack_AddElevatorGroupObject (required only in that case).
        *value = LIFT_GROUP_MODE_NORMAL;
        return true;
    }
    if (objectType == OBJECT_TYPE_LIFT && objectInstance == LIFT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_CAR_MOVING_DIRECTION) {
            // Required, NO STACK DEFAULT - an unserved read fails value-not-initialized.
            // From the car simulation: UP / DOWN while it travels, STOPPED otherwise.
            *value = g_liftCar.movingDirection;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_CAR_DOOR_STATUS &&
            useArrayIndex && propertyArrayIndex >= 1 && propertyArrayIndex <= LIFT_NUMBER_OF_DOORS) {
            // Required, per-door array (this Lift has one door - see the
            // "THE DOOR COUNT IS NOT STORED BY THE STACK" note in
            // CASBACnetStackDLL.h: the application alone owns the door count,
            // by simply answering only door indices it recognises).
            // From the car simulation: OPENED while it stands at a call, else CLOSED.
            *value = g_liftCar.doorStatus;
            return true;
        }
    }
    if (objectType == OBJECT_TYPE_ESCALATOR && objectInstance == ESCALATOR_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_OPERATION_DIRECTION) {
            // Required, NO STACK DEFAULT.
            *value = ESCALATOR_OPERATION_DIRECTION_UP_RATED_SPEED;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_ESCALATOR_MODE) {
            // Optional; enabled below with SetPropertyEnabled.
            *value = ESCALATOR_MODE_UP;
            return true;
        }
    }
    return false;
}

// UNSIGNED INTEGER - the Multi-State Input's Present_Value, the Device's
// Vendor_Identifier, the Lift's Car_Position (and its door-indexed lists), and
// the machine-room Positive Integer Value's Present_Value.
bool GetPropertyUnsignedInteger(const uint32_t deviceInstance, const uint16_t objectType,
                                const uint32_t objectInstance, const uint32_t propertyIdentifier,
                                uint32_t* value, const bool useArrayIndex,
                                const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType == OBJECT_TYPE_MULTI_STATE_INPUT &&
        objectInstance == MULTI_STATE_INPUT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
            *value = 1; // state 1 (valid range is 1..Number_Of_States)
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_NUMBER_OF_STATES) {
            *value = MULTI_STATE_INPUT_NUMBER_OF_STATES; // required property
            return true;
        }
        // State_Text is an array. The stack asks for its LENGTH here (array
        // index 0) before reading each element via GetPropertyCharString.
        if (propertyIdentifier == PROPERTY_IDENTIFIER_STATE_TEXT &&
            useArrayIndex && propertyArrayIndex == 0) {
            *value = MULTI_STATE_INPUT_NUMBER_OF_STATES;
            return true;
        }
    }
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance &&
        propertyIdentifier == PROPERTY_IDENTIFIER_VENDOR_IDENTIFIER) {
        *value = VENDOR_IDENTIFIER;
        return true;
    }
    if (objectType == OBJECT_TYPE_NETWORK_PORT && objectInstance == NETWORK_PORT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_REFERENCE_PORT) {
            *value = NETWORK_PORT_REFERENCE_PORT_NONE;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_BACNET_IP_UDP_PORT) {
            *value = g_bacnetIpUdpPort;
            return true;
        }
    }

    // --- The elevator objects -----------------------------------------------
    if (objectType == OBJECT_TYPE_LIFT && objectInstance == LIFT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_CAR_POSITION) {
        // Required, NO STACK DEFAULT. The car simulation's current floor.
        *value = g_liftCar.position;
        return true;
    }
    // Every one of the Lift's per-door BACnetARRAY properties (required
    // Car_Door_Status, optional Assigned_Landing_Calls/Registered_Car_Call/
    // Landing_Door_Status) is asked for its LENGTH here first (array index 0,
    // exactly like Multi-State Input 1's State_Text above) before the stack
    // reads/pages the individual elements - through GetPropertyEnumerated for
    // Car_Door_Status, or through the matching
    // GetSequenceLift*/GetListElevatorGroupLandingCallStatus callback for the
    // other three. Skip this and every one of those reads fails, because the
    // stack cannot get the size of the array.
    if (objectType == OBJECT_TYPE_LIFT && objectInstance == LIFT_INSTANCE &&
        useArrayIndex && propertyArrayIndex == 0 &&
        (propertyIdentifier == PROPERTY_IDENTIFIER_CAR_DOOR_STATUS ||
         propertyIdentifier == PROPERTY_IDENTIFIER_ASSIGNED_LANDING_CALLS ||
         propertyIdentifier == PROPERTY_IDENTIFIER_REGISTERED_CAR_CALL ||
         propertyIdentifier == PROPERTY_IDENTIFIER_LANDING_DOOR_STATUS)) {
        *value = LIFT_NUMBER_OF_DOORS;
        return true;
    }
    // The Positive Integer Value the Elevator Group's Machine_Room_ID names
    // (added explicitly by this application - see the AddObject call right
    // before AddElevatorGroupObject below). Present_Value is required with no
    // stack default; must be served or the read fails.
    if (objectType == OBJECT_TYPE_POSITIVE_INTEGER_VALUE &&
        objectInstance == MACHINE_ROOM_ID_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        *value = MACHINE_ROOM_ID_VALUE;
        return true;
    }

    // Multi-State Output 1 (Indigo) - commandable state
    // number driven through the Priority_Array. Serve the array slots,
    // Relinquish_Default, and the required Number_Of_States.
    {
        const Commandable* c = GetCommandable(objectType, objectInstance);
        if (c != NULL && objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT) {
            bool slotIsSet = false;
            double slotValue = 0.0;
            if (ReadPrioritySlot(c, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                                 &slotIsSet, &slotValue)) {
                if (!slotIsSet) {
                    return false;
                }
                *value = (uint32_t)slotValue;
                return true;
            }
            if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
                *value = (uint32_t)c->relinquishDefault;
                return true;
            }
            if (propertyIdentifier == PROPERTY_IDENTIFIER_NUMBER_OF_STATES) {
                *value = MULTI_STATE_OUTPUT_NUMBER_OF_STATES;
                return true;
            }
        }
    }
    // DM-BR-B: Ivory (File 1) - File_Size is REQUIRED with no stack default:
    // it fails to read until a callback or a WriteProperty supplies it.
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_FILE_SIZE) {
        *value = g_fileDataLength;
        return true;
    }
    return false;
}

// BOOLEAN - Out_Of_Service is a required property of every input object, the
// Network Port, the Lift and the Escalator; Passenger_Alarm (required, no stack
// default) on the Lift and Escalator; Power_Mode (optional) on the Escalator;
// also the Priority_Array null-slot query for the three commandable outputs.
bool GetPropertyBool(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     bool* value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }

    // The stack asks "is this Priority_Array slot null?"
    // with the boolean getter. Answer true (1) for a relinquished slot, false (0)
    // for a commanded one - this is how the stack knows which slots to skip when
    // computing Present_Value.
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && propertyIdentifier == PROPERTY_IDENTIFIER_PRIORITY_ARRAY &&
        useArrayIndex && propertyArrayIndex >= 1 &&
        propertyArrayIndex <= BACNET_PRIORITY_ARRAY_SIZE) {
        *value = !c->isSet[propertyArrayIndex - 1];
        return true;
    }

    // --- The elevator objects -----------------------------------------------
    if (objectType == OBJECT_TYPE_LIFT && objectInstance == LIFT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_PASSENGER_ALARM) {
            // Required, NO STACK DEFAULT. This is the alarm source (see the file
            // header comment) - simulated on a timer, never written.
            *value = g_liftPassengerAlarm;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_OUT_OF_SERVICE) {
            *value = g_liftOutOfService;
            return true;
        }
    }
    if (objectType == OBJECT_TYPE_ESCALATOR && objectInstance == ESCALATOR_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_PASSENGER_ALARM) {
            *value = g_escalatorPassengerAlarm;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_OUT_OF_SERVICE) {
            *value = g_escalatorOutOfService;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_POWER_MODE) {
            // Optional; enabled below with SetPropertyEnabled.
            *value = g_escalatorPowerMode;
            return true;
        }
    }

    // Out_Of_Service is a required property of every input AND output object,
    // and of the Network Port too. This example never takes anything out of
    // service: false.
    if (propertyIdentifier == PROPERTY_IDENTIFIER_OUT_OF_SERVICE &&
        (objectType == OBJECT_TYPE_ANALOG_INPUT ||
         objectType == OBJECT_TYPE_BINARY_INPUT ||
         objectType == OBJECT_TYPE_MULTI_STATE_INPUT ||
         objectType == OBJECT_TYPE_ANALOG_OUTPUT ||
         objectType == OBJECT_TYPE_BINARY_OUTPUT ||
         objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT ||
         objectType == OBJECT_TYPE_NETWORK_PORT ||
         objectType == OBJECT_TYPE_SCHEDULE)) {
        *value = false;
        return true;
    }
    // SCHED-I-B: Cream (Calendar 1) - Present_Value (required, no stack
    // default): true when today matches an entry in Date_List. Cream is a
    // plain AddObject Calendar whose Date_List is empty, so this honestly
    // always reports false. BACnetStack_AddCalendarObject would give a
    // stack-held Calendar with a Date_List instead - see TODO.md.
    if (objectType == OBJECT_TYPE_CALENDAR && objectInstance == CALENDAR_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        *value = false;
        return true;
    }
    // DM-BR-B: Ivory (File 1) - Archive (writable, DM-BR-B configuration-file
    // marker) and Read_Only are both REQUIRED with no stack default.
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_ARCHIVE) {
            *value = g_fileArchive;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_READ_ONLY) {
            *value = false; // this example's File is writable (AddFileObject isWritable=true)
            return true;
        }
    }
    return false;
}

// OCTET STRING - the Network Port's BACnet/IP addressing. The stack cannot know
// the host's IP, so the application must supply IP_Address and IP_Subnet_Mask
// (and IP_Default_Gateway). Each is four octets.
bool GetPropertyOctetString(const uint32_t deviceInstance, const uint16_t objectType,
                            const uint32_t objectInstance, const uint32_t propertyIdentifier,
                            uint8_t* value, uint32_t* valueElementCount,
                            const uint32_t maxElementCount, const bool useArrayIndex,
                            const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)errorCode;
    (void)propertyArrayIndex;
    if (deviceInstance != g_deviceInstance ||
        objectType != OBJECT_TYPE_NETWORK_PORT ||
        objectInstance != NETWORK_PORT_INSTANCE ||
        maxElementCount < 4) {
        return false;
    }
    const uint8_t* source = NULL;
    switch (propertyIdentifier) {
        case PROPERTY_IDENTIFIER_IP_ADDRESS:         source = g_ipAddress; break;
        case PROPERTY_IDENTIFIER_IP_SUBNET_MASK:     source = g_ipSubnetMask; break;
        case PROPERTY_IDENTIFIER_IP_DEFAULT_GATEWAY: source = g_ipDefaultGateway; break;
        default: return false;
    }
    memcpy(value, source, 4);
    *valueElementCount = 4;
    return true;
}

// Small helper: copy a C string into the stack's character-string buffer and
// set the element count + encoding. Returns true (so callers can `return`).
static bool ReturnCharacterString(const char* text, char* value,
                                  uint32_t* valueElementCount,
                                  const uint32_t maxElementCount,
                                  uint8_t* encodingType) {
    uint32_t length = (uint32_t)strlen(text);
    // The stack offers a buffer of maxElementCount octets but holds at most
    // maxElementCount - 1: a value of exactly maxElementCount is refused and the
    // property reads as an empty string.
    if (maxElementCount > 0 && length >= maxElementCount) {
        // Truncate SILENTLY to fit the stack's buffer. It matters for a build with a
        // smaller string size (STACK_OPTION_TARGET_EMBEDDED).
        length = maxElementCount - 1;
    }
    memcpy(value, text, length);
    *valueElementCount = length;
    *encodingType = CHARACTER_STRING_ENCODING_UTF8;
    return true;
}

// CHARACTER STRING - Object_Name for each object, and the device Description.
bool GetPropertyCharString(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           char* value, uint32_t* valueElementCount,
                           const uint32_t maxElementCount, uint8_t* encodingType,
                           const bool useArrayIndex, const uint32_t propertyArrayIndex,
                           uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }

    // DM-BR-B: Ivory (File 1) - File_Type is REQUIRED with no stack default.
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_FILE_TYPE) {
        return ReturnCharacterString(FILE_TYPE, value, valueElementCount, maxElementCount, encodingType);
    }

    // State_Text (optional) - one label per state of the Multi-State Input. It is
    // a BACnet array, so the stack asks for one element at a time by index
    // (1..Number_Of_States). Present_Value 1 -> "On", 2 -> "Off", 3 -> "Auto".
    if (objectType == OBJECT_TYPE_MULTI_STATE_INPUT &&
        objectInstance == MULTI_STATE_INPUT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_STATE_TEXT && useArrayIndex) {
        static const char* const stateText[] = { "On", "Off", "Auto" };
        if (propertyArrayIndex >= 1 && propertyArrayIndex <= MULTI_STATE_INPUT_NUMBER_OF_STATES) {
            return ReturnCharacterString(stateText[propertyArrayIndex - 1], value,
                                         valueElementCount, maxElementCount, encodingType);
        }
        // The one place in this file where naming an error is clearly right: the
        // client asked for State_Text[n] and this object has no element n.
        *errorCode = ERROR_CODE_INVALID_ARRAY_INDEX;
        return false;
    }

    // Object_Name - the colour name for each object.
    if (propertyIdentifier == PROPERTY_IDENTIFIER_OBJECT_NAME) {
        if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance) {
            return ReturnCharacterString(g_deviceName, value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_ANALOG_INPUT && objectInstance == ANALOG_INPUT_INSTANCE) {
            return ReturnCharacterString("Bronze", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_BINARY_INPUT && objectInstance == BINARY_INPUT_INSTANCE) {
            return ReturnCharacterString("Emerald", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_MULTI_STATE_INPUT && objectInstance == MULTI_STATE_INPUT_INSTANCE) {
            return ReturnCharacterString("Hot Pink", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_ANALOG_OUTPUT && objectInstance == ANALOG_OUTPUT_INSTANCE) {
            return ReturnCharacterString("Chartreuse", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_BINARY_OUTPUT && objectInstance == BINARY_OUTPUT_INSTANCE) {
            return ReturnCharacterString("Fuchsia", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT && objectInstance == MULTI_STATE_OUTPUT_INSTANCE) {
            return ReturnCharacterString("Indigo", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_NETWORK_PORT && objectInstance == NETWORK_PORT_INSTANCE) {
            return ReturnCharacterString("Vermilion", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_ELEVATOR_GROUP && objectInstance == ELEVATOR_GROUP_INSTANCE) {
            return ReturnCharacterString("Maroon", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_LIFT && objectInstance == LIFT_INSTANCE) {
            return ReturnCharacterString("Mauve", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_ESCALATOR && objectInstance == ESCALATOR_INSTANCE) {
            return ReturnCharacterString("Mint", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_POSITIVE_INTEGER_VALUE && objectInstance == MACHINE_ROOM_ID_INSTANCE) {
            return ReturnCharacterString("Turquoise", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_NOTIFICATION_CLASS && objectInstance == NOTIFICATION_CLASS_INSTANCE) {
            return ReturnCharacterString("Crimson", value, valueElementCount, maxElementCount, encodingType);
        }
        // The Event Log, Schedule, Calendar and File. Without these the
        // stack answers its default name ("Object 25,1" and so on), not the name
        // README, docs/PICS.md and docs/objects.json give.
        if (objectType == OBJECT_TYPE_EVENT_LOG && objectInstance == EVENT_LOG_INSTANCE) {
            return ReturnCharacterString("Beige", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_SCHEDULE && objectInstance == SCHEDULE_INSTANCE) {
            return ReturnCharacterString("Saffron", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_CALENDAR && objectInstance == CALENDAR_INSTANCE) {
            return ReturnCharacterString("Cream", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE) {
            return ReturnCharacterString("Ivory", value, valueElementCount, maxElementCount, encodingType);
        }
    }

    // The remaining strings are all on the Device object - its identity, read
    // by clients and used to populate the device's I-Am / object list.
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance) {
        switch (propertyIdentifier) {
            case PROPERTY_IDENTIFIER_DESCRIPTION:
                return ReturnCharacterString(DEVICE_DESCRIPTION, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_VENDOR_NAME:
                return ReturnCharacterString(VENDOR_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_MODEL_NAME:
                return ReturnCharacterString(MODEL_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_FIRMWARE_REVISION:
                return ReturnCharacterString(g_firmwareRevision.c_str(), value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_APPLICATION_SOFTWARE_VERSION:
                return ReturnCharacterString(APP_VERSION, value, valueElementCount, maxElementCount, encodingType);
            default:
                break;
        }
    }

    return false;
}

// -----------------------------------------------------------------------------
// 4. Elevator list callbacks: page through the elevator objects' lists
//
// These are the four elevator-specific callbacks the stack calls to page
// through a property that is a LIST or a per-door ARRAY rather than a plain
// typed value - one call per element, walking rangeOption/offset/more until the
// application says there is nothing left. An empty list is answered by
// returning false on the first call - a completely legitimate, honest answer
// that means "no calls right now".
//
// The fifth elevator callback, BACnetStack_RegisterCallbackSetElevatorGroupLandingCallControl -
// the one that accepts a client's landing-call command - is section 5.
// -----------------------------------------------------------------------------

// FaultSignals (required on the Lift) - a list of active fault enumerations.
// A healthy Lift reports an empty list; this example never simulates a fault.
bool GetListOfEnumerations(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           const uint8_t rangeOption, const uint32_t rangeIndexOrSequenceNumber,
                           const bool rangeInPositiveDirection, uint32_t* enumeration, bool* more) {
    (void)rangeOption;
    (void)rangeIndexOrSequenceNumber;
    (void)rangeInPositiveDirection;
    (void)enumeration;
    if (deviceInstance != g_deviceInstance) {
        *more = false;
        return false;
    }
    if (objectType == OBJECT_TYPE_LIFT && objectInstance == LIFT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_FAULT_SIGNALS) {
        *more = false; // no active faults
        return true;
    }
    *more = false;
    return false;
}

// LandingCalls / LandingCallControl (optional; enabled on Maroon because
// supportLandingCallStatus was passed to AddElevatorGroupObject). The stack
// calls this for both, telling them apart by propertyIdentifier:
//
//   Landing_Call_Control is ONE BACnetLandingCallStatus, not a list, so it must
//   always have a value: the call SetElevatorGroupLandingCallControl (below) last
//   accepted, or - before any call, or after a COLDSTART - floor 0, direction
//   none. Returning false here fails the read with READ_ACCESS_DENIED.
//
//   Landing_Calls (12.58.9: "Each element of this list shall represent a
//   currently active call") is the car simulation's list of calls not yet
//   answered, paged one element per call: rangeIndexOrSequence is the element
//   index from 0. The callback's contract (CASBACnetStackDLL.h): return
//   true only when it supplied an element, and false on the first call
//   (rangeIndexOrSequence 0) for an EMPTY list. Returning true without an element
//   is read as a malformed element and fails the read.
bool GetListElevatorGroupLandingCallStatus(const uint32_t deviceInstance, const uint32_t elevatorGroupInstance,
                                           const uint32_t propertyIdentifier, const uint8_t rangeOption,
                                           const uint32_t rangeIndexOrSequence, uint8_t* floorNumber,
                                           uint8_t* commandChoice, uint32_t* bacnetLiftCarDirection,
                                           uint8_t* destination, bool* useFloorText, char* floorText,
                                           uint32_t* floorTextLength, const uint32_t floorTextMaxLength,
                                           bool* more) {
    (void)rangeOption;
    (void)floorText;
    (void)floorTextLength;
    (void)floorTextMaxLength;
    if (deviceInstance != g_deviceInstance || elevatorGroupInstance != ELEVATOR_GROUP_INSTANCE) {
        *more = false;
        return false;
    }
    *useFloorText = false;
    if (propertyIdentifier == PROPERTY_IDENTIFIER_LANDING_CALL_CONTROL) {
        if (g_lastLandingCallControl.hasValue) {
            *floorNumber = g_lastLandingCallControl.floorNumber;
            *commandChoice = g_lastLandingCallControl.commandChoice;
            *bacnetLiftCarDirection = g_lastLandingCallControl.direction;
            *destination = g_lastLandingCallControl.destination;
        } else {
            *floorNumber = 0; // no call commanded yet
            *commandChoice = LANDING_CALL_COMMAND_DIRECTION;
            *bacnetLiftCarDirection = LIFT_CAR_DIRECTION_NONE;
            *destination = 0;
        }
        *more = false; // a single value, not a list
        return true;
    }
    if (propertyIdentifier == PROPERTY_IDENTIFIER_LANDING_CALLS && rangeIndexOrSequence < g_liftCar.callCount) {
        *floorNumber = g_liftCar.calls[rangeIndexOrSequence].floorNumber;
        *commandChoice = LANDING_CALL_COMMAND_DIRECTION;
        *bacnetLiftCarDirection = g_liftCar.calls[rangeIndexOrSequence].direction;
        *destination = 0;
        *more = rangeIndexOrSequence + 1 < g_liftCar.callCount;
        return true;
    }
    *more = false;
    return false; // past the last active call (or no calls at all: an empty list)
}

// AssignedLandingCalls (optional Lift property, enabled below) - the calls this
// car has been assigned to answer (12.59.11). This example's group has one car,
// so every active landing call is assigned to it: the car simulation's list.
bool GetSequenceLiftAssignedLandingCall(const uint32_t deviceInstance, const uint32_t objectInstance,
                                        const uint32_t arrayIndexForDoor, const uint32_t offset,
                                        uint8_t* floorNumber, uint32_t* direction, bool* more) {
    if (deviceInstance != g_deviceInstance || objectInstance != LIFT_INSTANCE ||
        arrayIndexForDoor != 1 /* this Lift's one door */) {
        *more = false;
        return false;
    }
    if (offset < g_liftCar.callCount) {
        *floorNumber = g_liftCar.calls[offset].floorNumber;
        *direction = g_liftCar.calls[offset].direction;
        *more = offset + 1 < g_liftCar.callCount;
        return true;
    }
    *more = false;
    return false; // past the last call (false at offset 0 = an empty list)
}

// RegisteredCarCall (optional Lift property, enabled below) - the floor(s) a
// passenger has pressed inside the car (12.59.13). The car simulation has no
// passengers pressing buttons inside it, so the list is honestly empty.
bool GetSequenceLiftRegisteredCarCall(const uint32_t deviceInstance, const uint32_t objectInstance,
                                      const uint32_t arrayIndexForDoor, const uint32_t offset,
                                      uint8_t* floorNumber, bool* more) {
    if (deviceInstance != g_deviceInstance || objectInstance != LIFT_INSTANCE ||
        arrayIndexForDoor != 1) {
        *more = false;
        return false;
    }
    (void)offset;
    (void)floorNumber;
    *more = false;
    return false; // false at offset 0 = an empty list
}

// LandingDoorStatus (optional Lift property, enabled below) - the door status at
// each floor the car serves. Report the one landing door that moves in the car
// simulation: the one at the car's floor, which opens and closes with the car's.
bool GetSequenceLiftLandingDoorStatus(const uint32_t deviceInstance, const uint32_t objectInstance,
                                      const uint32_t arrayIndexForDoor, const uint32_t offset,
                                      uint8_t* floorNumber, uint32_t* doorStatus, bool* more) {
    if (deviceInstance != g_deviceInstance || objectInstance != LIFT_INSTANCE ||
        arrayIndexForDoor != 1) {
        *more = false;
        return false;
    }
    if (offset == 0) {
        *floorNumber = g_liftCar.position;
        *doorStatus = g_liftCar.doorStatus;
        *more = false; // exactly one landing-door status entry reported
        return true;
    }
    *more = false;
    return false;
}

// -----------------------------------------------------------------------------
// 5. Landing calls: accept a client's write to Landing_Call_Control (DS-WP-B)
//
// This callback is the "controller" half of "Elevator Controller": an elevator
// monitor leaves it unregistered, and its Elevator Group has no
// Landing_Call_Control. The stack decodes the WriteProperty's
// BACnetLandingCallStatus SEQUENCE and hands us the fields, and the call goes to
// the car simulation (section 2), which answers it. A real installation
// forwards it to the elevator controller's own bus here.
//
// Returning false refuses the write. This callback has no error-code
// out-parameter, so the client gets the stack's generic answer for a declined
// write (TODO.md says which), not the VALUE_OUT_OF_RANGE that cl. 15.9.1.3.1
// names for a value outside the property's range.
// -----------------------------------------------------------------------------
bool SetElevatorGroupLandingCallControl(const uint32_t deviceInstance, const uint32_t elevatorGroupInstance,
                                        const uint8_t floorNumber, const uint8_t commandChoice,
                                        const uint32_t bacnetLiftCarDirection, const uint8_t destination,
                                        const bool useFloorText, const char* floorText,
                                        const uint16_t floorTextLength) {
    (void)useFloorText;
    (void)floorText;
    (void)floorTextLength;
    if (deviceInstance != g_deviceInstance || elevatorGroupInstance != ELEVATOR_GROUP_INSTANCE) {
        return false;
    }
    // When it fails: a landing this installation does not have.
    if (floorNumber < LIFT_LOWEST_FLOOR || floorNumber > LIFT_HIGHEST_FLOOR) {
        printf("WriteProperty: Elevator Group 1 (Maroon) Landing_Call_Control REFUSED - floor %u is not "
               "served (floors %u..%u)\n", floorNumber, LIFT_LOWEST_FLOOR, LIFT_HIGHEST_FLOOR);
        return false;
    }
    // The button the passenger pressed: a direction call says it; a destination
    // call (a destination-dispatch keypad) implies it.
    uint32_t callDirection = bacnetLiftCarDirection;
    if (commandChoice == LANDING_CALL_COMMAND_DESTINATION) {
        if (destination < LIFT_LOWEST_FLOOR || destination > LIFT_HIGHEST_FLOOR || destination == floorNumber) {
            printf("WriteProperty: Elevator Group 1 (Maroon) Landing_Call_Control REFUSED - destination %u "
                   "is not a floor this car can take a passenger to from floor %u\n", destination, floorNumber);
            return false;
        }
        callDirection = destination > floorNumber ? LIFT_CAR_DIRECTION_UP : LIFT_CAR_DIRECTION_DOWN;
    } else if (callDirection != LIFT_CAR_DIRECTION_UP && callDirection != LIFT_CAR_DIRECTION_DOWN) {
        printf("WriteProperty: Elevator Group 1 (Maroon) Landing_Call_Control REFUSED - direction %u is not "
               "a landing call button (up %u or down %u)\n", callDirection, LIFT_CAR_DIRECTION_UP,
               LIFT_CAR_DIRECTION_DOWN);
        return false;
    }
    // The same button pressed twice is one call.
    bool alreadyCalled = false;
    for (uint32_t callIndex = 0; callIndex < g_liftCar.callCount; ++callIndex) {
        if (g_liftCar.calls[callIndex].floorNumber == floorNumber &&
            g_liftCar.calls[callIndex].direction == callDirection) {
            alreadyCalled = true;
        }
    }
    if (!alreadyCalled) {
        if (g_liftCar.callCount >= MAX_LANDING_CALLS) {
            printf("WriteProperty: Elevator Group 1 (Maroon) Landing_Call_Control REFUSED - %u calls already "
                   "waiting\n", MAX_LANDING_CALLS);
            return false;
        }
        g_liftCar.calls[g_liftCar.callCount].floorNumber = floorNumber;
        g_liftCar.calls[g_liftCar.callCount].direction = callDirection;
        g_liftCar.callCount++;
    }
    g_lastLandingCallControl.hasValue = true;
    g_lastLandingCallControl.floorNumber = floorNumber;
    g_lastLandingCallControl.commandChoice = commandChoice;
    g_lastLandingCallControl.direction = bacnetLiftCarDirection;
    g_lastLandingCallControl.destination = destination;
    printf("WriteProperty: Elevator Group 1 (Maroon) Landing_Call_Control <- floor %u %s (%u call(s) waiting)\n",
           floorNumber, callDirection == LIFT_CAR_DIRECTION_UP ? "UP" : "DOWN", g_liftCar.callCount);
    return true;
}

// -----------------------------------------------------------------------------
// 6. DeviceCommunicationControl and AcknowledgeAlarm: device management and
//    alarm acknowledgement (DM-DCC-B, AE-ACK-B)
//    https://bacnetstack.com/documentation/using-the-stack/device-communication-control/
//
// A management station sends DeviceCommunicationControl to tell a device to stop
// or resume initiating messages. The stack runs the enable/disable state machine
// (and the optional re-enable timer); this callback checks the optional password
// and logs. ReinitializeDevice (section 9) checks the same password.
//
// Return true to accept. On a false return, set *errorCode to the error you
// mean, on every path. If you leave it unset, DeviceCommunicationControl answers
// SECURITY / password-failure (the stack presets that code) and
// ReinitializeDevice answers SERVICES / service-request-denied.
// DeviceCommunicationControl sends optional-functionality-not-supported and
// service-request-denied as SERVICES errors, and any other code as SECURITY /
// password-failure. Plain "disable" is deprecated since Protocol_Revision 20 and
// the stack refuses it.
// -----------------------------------------------------------------------------

bool DeviceCommunicationControl(const uint32_t deviceInstance, const uint8_t enableDisable,
                                const char* password, const uint8_t passwordLength,
                                const bool useTimeDuration, const uint16_t timeDuration,
                                uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
        return false;
    }

    // The password crosses the wire in plaintext: a guard against accidents, not a security boundary.
    if (!CASExampleHelper::PasswordMatches(password, passwordLength, g_dccPassword)) {
        printf("DeviceCommunicationControl: REJECTED (password failure)\n");
        *errorCode = ERROR_CODE_PASSWORD_FAILURE;
        return false;
    }

    const char* action = (enableDisable == DCC_ENABLE) ? "enable (resume communication)" :
                         (enableDisable == DCC_DISABLE) ? "disable (1) - DEPRECATED, the stack will reject this" :
                         (enableDisable == DCC_DISABLE_INITIATION) ? "disable-initiation (keep responding)" :
                         "unknown";
    if (useTimeDuration) {
        printf("DeviceCommunicationControl: %s for %u minute(s)\n", action, timeDuration);
    } else {
        printf("DeviceCommunicationControl: %s (indefinitely)\n", action);
    }
    return true;
}

// AcknowledgeAlarm (AE-ACK-B). An operator acknowledges the Lift's Passenger_Alarm
// alarm. The stack tracks the acknowledged state; this callback lets the
// application react (and accept or reject). The parameters this example does not
// use are left unnamed, so the compiler does not warn about them.
// https://bacnetstack.com/documentation/using-the-stack/cov-alarms-trends/
bool AcknowledgeAlarm(const uint32_t deviceInstance, const uint32_t /*acknowledgingProcessIdentifier*/,
                      const uint16_t eventObjectType, const uint32_t eventObjectInstance,
                      const uint16_t /*eventStateAcknowledged*/, const uint8_t /*eventTimeStampYear*/,
                      const uint8_t /*eventTimeStampMonth*/, const uint8_t /*eventTimeStampDay*/,
                      const uint8_t /*eventTimeStampWeekday*/, const uint8_t /*eventTimeStampHour*/,
                      const uint8_t /*eventTimeStampMinute*/, const uint8_t /*eventTimeStampSecond*/,
                      const uint8_t /*eventTimeStampHundrethSecond*/, const char* /*acknowledgementSource*/,
                      const uint32_t /*acknowledgementSourceLength*/, const uint8_t /*acknowledgementSourceEncoding*/,
                      const bool /*timeOfAcknowledgementIsTime*/, const bool /*timeOfAcknowledgementIsSequenceNumber*/,
                      const bool /*timeOfAcknowledgementIsDateTime*/, const uint8_t /*timeOfAcknowledgementYear*/,
                      const uint8_t /*timeOfAcknowledgementMonth*/, const uint8_t /*timeOfAcknowledgementDay*/,
                      const uint8_t /*timeOfAcknowledgementWeekday*/, const uint8_t /*timeOfAcknowledgementHour*/,
                      const uint8_t /*timeOfAcknowledgementMinute*/, const uint8_t /*timeOfAcknowledgementSecond*/,
                      const uint8_t /*timeOfAcknowledgementHundrethSecond*/,
                      const uint16_t /*timeOfAcknowledgementSequenceNumber*/, uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // Only Lift 1 "Mauve"'s Passenger_Alarm has an alarm in this example. Reject
    // an ack for anything else.
    if (eventObjectType != OBJECT_TYPE_LIFT || eventObjectInstance != LIFT_INSTANCE) {
        printf("AcknowledgeAlarm: rejected for object (type %u, instance %u) - no such alarm\n",
               eventObjectType, eventObjectInstance);
        *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
        return false;
    }
    printf("AcknowledgeAlarm: Lift 1 (Mauve) Passenger_Alarm acknowledged\n");
    return true; // accept the acknowledgement
}

// -----------------------------------------------------------------------------
// 7. Property Set callbacks: accept a client's WriteProperty (DS-WP-B, DS-WPM-B)
//
// The stack calls these when a client sends WriteProperty to a commandable
// output's Present_Value. The value arrives already decoded into the matching
// data type, together with the priority (1..16) the client wrote at. We store it
// in the object's Priority_Array; the stack recomputes Present_Value from the
// array on the next read. A WriteProperty of NULL relinquishes a slot and
// arrives through SetPropertyNull instead.
// -----------------------------------------------------------------------------

// REAL write - Analog Output 1 (Chartreuse) Present_Value.
bool SetPropertyReal(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const float value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, const uint8_t priority,
                     uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_ANALOG_OUTPUT &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        CommandWrite(c, priority, (double)value);
        printf("WriteProperty: Analog Output %u (Chartreuse) <- %.2f @ priority %u\n",
               objectInstance, value, EffectivePriority(priority));
        return true;
    }
    // DM-OCD-B: a runtime-created Analog Value's Present_Value is a plain
    // writable value (not commandable - no Priority_Array), so any priority
    // simply overwrites it, matching this profile's Verify list ("...serves
    // its required properties correctly").
    if (objectType == OBJECT_TYPE_ANALOG_VALUE && propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        CreatedAnalogValue* av = FindCreatedAnalogValue(objectInstance);
        if (av != NULL) {
            av->presentValue = value;
            printf("WriteProperty: Analog Value %u (created via DM-OCD-B) <- %.2f\n", objectInstance, value);
            return true;
        }
    }
    return false;
}

// ENUMERATED write - Binary Output 1 (Fuchsia) Present_Value (0/1).
bool SetPropertyEnumerated(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           const uint32_t value, const bool useArrayIndex,
                           const uint32_t propertyArrayIndex, const uint8_t priority,
                           uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_BINARY_OUTPUT &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        if (value > 1) {
            *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
            return false;
        }
        CommandWrite(c, priority, (double)value);
        printf("WriteProperty: Binary Output %u (Fuchsia) <- %s @ priority %u\n",
               objectInstance, value ? "active" : "inactive", EffectivePriority(priority));
        return true;
    }
    return false;
}

// DM-BR-B: resize Ivory (File 1); defined with the File I/O callbacks below.
static bool SetIvoryFileSize(const uint32_t newSize, uint32_t* errorCode);

// UNSIGNED write - Multi-State Output 1 (Indigo) Present_Value (state 1..3) and
// File 1 (Ivory) File_Size.
bool SetPropertyUnsignedInteger(const uint32_t deviceInstance, const uint16_t objectType,
                                const uint32_t objectInstance, const uint32_t propertyIdentifier,
                                const uint32_t value, const bool useArrayIndex,
                                const uint32_t propertyArrayIndex, const uint8_t priority,
                                uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        if (value < 1 || value > MULTI_STATE_OUTPUT_NUMBER_OF_STATES) {
            *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
            return false;
        }
        CommandWrite(c, priority, (double)value);
        printf("WriteProperty: Multi-State Output %u (Indigo) <- state %u @ priority %u\n",
               objectInstance, value, EffectivePriority(priority));
        return true;
    }
    // DM-BR-B: Ivory (File 1)'s File_Size. Ivory is a writable STREAM_ACCESS file,
    // so File_Size is writable (cl. 12.13.6), and K.5.18 needs it during a restore:
    // the configuration image's size changes with the configuration (one line per
    // created Analog Value), so a client restoring an image of a different size
    // writes File_Size = 0 first.
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_FILE_SIZE) {
        return SetIvoryFileSize(value, errorCode);
    }
    return false;
}

// BOOLEAN write - DM-BR-B: Ivory (File 1)'s Archive marker.
bool SetPropertyBool(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const bool value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, const uint8_t priority,
                     uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)priority;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance || objectType != OBJECT_TYPE_FILE ||
        objectInstance != FILE_INSTANCE || propertyIdentifier != PROPERTY_IDENTIFIER_ARCHIVE) {
        return false;
    }
    g_fileArchive = value;
    printf("WriteProperty: File 1 (Ivory) Archive <- %s\n", value ? "true" : "false");
    return true;
}

// NULL write - relinquish a commandable output's Present_Value at a priority.
bool SetPropertyNull(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const bool useArrayIndex, const uint32_t propertyArrayIndex,
                     const uint8_t priority, uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        CommandRelinquish(c, priority);
        printf("WriteProperty: relinquished %s %u @ priority %u\n",
               objectType == OBJECT_TYPE_ANALOG_OUTPUT ? "Analog Output" :
               objectType == OBJECT_TYPE_BINARY_OUTPUT ? "Binary Output" :
               "Multi-State Output",
               objectInstance, EffectivePriority(priority));
        return true;
    }
    return false;
}

// -----------------------------------------------------------------------------
// 8. The device clock: time synchronisation (DM-TS-B)
//    https://bacnetstack.com/documentation/platforms/time/
//
// ONLY TimeSynchronization is enabled (SERVICE_TIME_SYNCHRONIZATION in main()) -
// NOT UTCTimeSynchronization; this profile allows DM-TS-B *or* DM-UTC-B, and
// this example does local time only.
//
// The device's clock. Local_Date and Local_Time (Device properties 56 and 57) are
// this device's local clock: the host's wall clock plus common/'s clock offset, the
// correction the last TimeSynchronization applied (SetSystemTime below). The
// application must serve both - the stack does not invent them - and the stack's
// Schedule engine evaluates against these two properties: serve a clock that does
// not move and Schedule 1 never reaches its next transition (L.13.1: "Ability to
// synchronize its internal clock upon request" and "Ability to schedule internal
// values, based on date and time" are one feature here). A real device would
// set its RTC instead of keeping an offset.
// -----------------------------------------------------------------------------
struct SyncedDateTime {
    bool valid = false;
    uint8_t yearMinus1900 = 0, month = 1, day = 1, weekday = 1;
    uint8_t hour = 0, minute = 0, second = 0, hundredthSecond = 0;
};

// DM-BR-B: Ivory (File 1)'s Modification_Date (BACnetDateTime, required, no
// stack default) - when the file's content last changed, on the device clock:
// stamped at start-up (the content is created empty), by every WriteFile, and
// when a backup writes the configuration image into it.
static SyncedDateTime g_fileModificationDate;

static bool GetDeviceLocalTm(struct tm* deviceLocalTm) {
    const time_t deviceNow = CASExampleHelper::GetDeviceTime();
#if defined(_WIN32)
    return localtime_s(deviceLocalTm, &deviceNow) == 0;
#else
    return localtime_r(&deviceNow, deviceLocalTm) != NULL;
#endif
}

static void ReadDeviceDateTime(SyncedDateTime* stamp) {
    struct tm parts;
    if (!GetDeviceLocalTm(&parts)) {
        return;
    }
    stamp->yearMinus1900 = (uint8_t)parts.tm_year;
    stamp->month = (uint8_t)(parts.tm_mon + 1);
    stamp->day = (uint8_t)parts.tm_mday;
    // BACnet weekday is 1=Monday..7=Sunday; struct tm's tm_wday is 0=Sunday..6=Saturday.
    stamp->weekday = (uint8_t)(parts.tm_wday == 0 ? 7 : parts.tm_wday);
    stamp->hour = (uint8_t)parts.tm_hour;
    stamp->minute = (uint8_t)parts.tm_min;
    stamp->second = (uint8_t)parts.tm_sec;
    stamp->hundredthSecond = 0;
    stamp->valid = true;
}

// SetSystemTime: the stack executes TimeSynchronization and calls this so the
// application can set its clock. Local_Date / Local_Time, and with them Schedule
// 1 "Saffron", follow the synchronised time from the next read or tick - and keep
// running from there, because the offset rides on the host's clock.
bool SetSystemTime(const uint32_t deviceInstance, const uint8_t year, const uint8_t month,
                   const uint8_t day, const uint8_t weekday, const uint8_t hour,
                   const uint8_t minute, const uint8_t second, const uint8_t hundrethSeconds) {
    (void)weekday;
    (void)hundrethSeconds;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // A time sync names one specific moment; a wildcard (255) field cannot set a clock.
    const uint8_t UNSPECIFIED = 255;
    if (year == UNSPECIFIED || month == UNSPECIFIED || day == UNSPECIFIED ||
        hour == UNSPECIFIED || minute == UNSPECIFIED || second == UNSPECIFIED) {
        printf("TimeSynchronization: ignored - the date or time has an unspecified field\n");
        return false;
    }
    // BACnet dates count years from 1900 (year value 0 == 1900), as struct tm does.
    struct tm requestedTm;
    memset(&requestedTm, 0, sizeof(requestedTm));
    requestedTm.tm_year = year;
    requestedTm.tm_mon = month - 1;
    requestedTm.tm_mday = day;
    requestedTm.tm_hour = hour;
    requestedTm.tm_min = minute;
    requestedTm.tm_sec = second;
    requestedTm.tm_isdst = -1; // let the C library decide whether DST applies
    const time_t requestedTime = mktime(&requestedTm);
    if (requestedTime == (time_t)-1) {
        printf("TimeSynchronization: ignored - %04u-%02u-%02u %02u:%02u:%02u is not a valid local time\n",
               1900u + year, month, day, hour, minute, second);
        return false;
    }
    CASExampleHelper::SetClockOffsetSeconds((int64_t)(requestedTime - time(NULL)));
    printf("TimeSynchronization: %04u-%02u-%02u %02u:%02u:%02u (device clock is now %lld s from the host clock)\n",
           1900u + year, month, day, hour, minute, second, (long long)CASExampleHelper::GetClockOffsetSeconds());
    return true;
}

bool GetPropertyDate(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     uint8_t* yearMinus1900, uint8_t* month, uint8_t* day, uint8_t* weekday,
                     const bool useArrayIndex, const uint32_t propertyArrayIndex,
                     uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance == g_deviceInstance && objectType == OBJECT_TYPE_FILE &&
        objectInstance == FILE_INSTANCE && propertyIdentifier == PROPERTY_IDENTIFIER_MODIFICATION_DATE) {
        *yearMinus1900 = g_fileModificationDate.yearMinus1900;
        *month = g_fileModificationDate.month;
        *day = g_fileModificationDate.day;
        *weekday = g_fileModificationDate.weekday;
        return true;
    }
    if (deviceInstance != g_deviceInstance || objectType != OBJECT_TYPE_DEVICE ||
        objectInstance != g_deviceInstance || propertyIdentifier != PROPERTY_IDENTIFIER_LOCAL_DATE) {
        return false;
    }
    SyncedDateTime deviceNow;
    ReadDeviceDateTime(&deviceNow);
    if (!deviceNow.valid) {
        return false;
    }
    *yearMinus1900 = deviceNow.yearMinus1900;
    *month = deviceNow.month;
    *day = deviceNow.day;
    *weekday = deviceNow.weekday;
    return true;
}

bool GetPropertyTime(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     uint8_t* hour, uint8_t* minute, uint8_t* second, uint8_t* hundredthSecond,
                     const bool useArrayIndex, const uint32_t propertyArrayIndex,
                     uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance == g_deviceInstance && objectType == OBJECT_TYPE_FILE &&
        objectInstance == FILE_INSTANCE && propertyIdentifier == PROPERTY_IDENTIFIER_MODIFICATION_DATE) {
        *hour = g_fileModificationDate.hour;
        *minute = g_fileModificationDate.minute;
        *second = g_fileModificationDate.second;
        *hundredthSecond = g_fileModificationDate.hundredthSecond;
        return true;
    }
    if (deviceInstance != g_deviceInstance || objectType != OBJECT_TYPE_DEVICE ||
        objectInstance != g_deviceInstance || propertyIdentifier != PROPERTY_IDENTIFIER_LOCAL_TIME) {
        return false;
    }
    SyncedDateTime deviceNow;
    ReadDeviceDateTime(&deviceNow);
    if (!deviceNow.valid) {
        return false;
    }
    *hour = deviceNow.hour;
    *minute = deviceNow.minute;
    *second = deviceNow.second;
    *hundredthSecond = 0;
    return true;
}

// -----------------------------------------------------------------------------
// 9. ReinitializeDevice: restart, and the backup and restore states (DM-RD-B)
//    https://bacnetstack.com/documentation/using-the-stack/reinitialize-device/
//
// A management station asks the device to restart, with the same password check
// as DeviceCommunicationControl (section 6).
// reinitializedState: 0 = COLDSTART, 1 = WARMSTART. Do NOT
// restart here: returning true only tells the stack the request was accepted
// (the SimpleACK has not gone out on the wire yet) - record a deadline via
// CASExampleHelper::RequestRestart and let the main loop act once the ACK has
// had time to ship (CASExampleHelper::RestartDue).
//
// 2..6 are the backup/restore states (DM-BR-B). The stack calls
// this callback for them too, and drives the backup/restore transition (and the
// PrepareBackup/CompleteBackup/PrepareRestore/CompleteRestore callbacks below)
// only after it returns true - so they must be accepted here, or a backup can
// never start (CASBACnetStackDLL.h, BACnetStack_RegisterCallbackReinitializeDevice).
// -----------------------------------------------------------------------------
// BACnetReinitializedStateOfDevice (cl. 16.4); COLDSTART and WARMSTART are in
// CASBACnetStackExampleConstants.h.
static const uint32_t REINITIALIZE_STATE_START_BACKUP = 2;
static const uint32_t REINITIALIZE_STATE_ABORT_RESTORE = 6;
bool ReinitializeDevice(const uint32_t deviceInstance, const uint32_t reinitializedState,
                        const char* password, const uint32_t passwordLength,
                        uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
        return false;
    }
    // Same password as DeviceCommunicationControl; it crosses the wire in plaintext.
    if (!CASExampleHelper::PasswordMatches(password, passwordLength, g_dccPassword)) {
        printf("ReinitializeDevice: REJECTED (password failure)\n");
        *errorCode = ERROR_CODE_PASSWORD_FAILURE;
        return false;
    }
    if (reinitializedState == REINITIALIZE_STATE_COLDSTART) {
        printf("ReinitializeDevice: COLDSTART accepted (restarting in %u ms)\n",
               (unsigned)CASExampleHelper::RESTART_DELAY_MS);
        CASExampleHelper::RequestRestart(CASExampleHelper::RestartKind::Cold,
                                         CASExampleHelper::RESTART_DELAY_MS);
        return true;
    }
    if (reinitializedState == REINITIALIZE_STATE_WARMSTART) {
        printf("ReinitializeDevice: WARMSTART accepted (re-initializing in %u ms)\n",
               (unsigned)CASExampleHelper::RESTART_DELAY_MS);
        CASExampleHelper::RequestRestart(CASExampleHelper::RestartKind::Warm,
                                         CASExampleHelper::RESTART_DELAY_MS);
        return true;
    }
    if (reinitializedState >= REINITIALIZE_STATE_START_BACKUP &&
        reinitializedState <= REINITIALIZE_STATE_ABORT_RESTORE) {
        static const char* const backupStateNames[] = { "STARTBACKUP", "ENDBACKUP", "STARTRESTORE",
                                                        "ENDRESTORE", "ABORTRESTORE" };
        printf("ReinitializeDevice: %s accepted (the stack drives the backup/restore session)\n",
               backupStateNames[reinitializedState - REINITIALIZE_STATE_START_BACKUP]);
        return true;
    }
    printf("ReinitializeDevice: state %u not supported\n", reinitializedState);
    *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
    return false;
}

// -----------------------------------------------------------------------------
// 10. Backup and restore: File 1 holds the payload (DM-BR-B)
//     https://bacnetstack.com/documentation/bibbs/dm-br-b/
//
// AtomicReadFile and AtomicWriteFile of File 1 (Ivory), a small in-memory
// STREAM-access file, and a WriteProperty of its File_Size.
// -----------------------------------------------------------------------------
bool ReadFile(const uint32_t deviceInstance, const uint32_t fileInstance, const uint32_t fileStart,
             const uint32_t requestedCount, uint8_t* fileData, uint32_t* fileDataLength,
             const uint32_t maxFileDataLength, bool* endOfFile, uint32_t* errorCode) {
    (void)errorCode;
    if (deviceInstance != g_deviceInstance || fileInstance != FILE_INSTANCE) {
        return false;
    }
    if (fileStart >= g_fileDataLength) {
        *fileDataLength = 0;
        *endOfFile = true;
        return true;
    }
    uint32_t available = g_fileDataLength - fileStart;
    uint32_t toCopy = available;
    if (toCopy > requestedCount) toCopy = requestedCount;
    if (toCopy > maxFileDataLength) toCopy = maxFileDataLength;
    memcpy(fileData, g_fileData + fileStart, toCopy);
    *fileDataLength = toCopy;
    *endOfFile = (fileStart + toCopy >= g_fileDataLength);
    return true;
}

bool WriteFile(const uint32_t deviceInstance, const uint32_t fileInstance, const int32_t fileStart,
              const uint8_t* fileData, const uint32_t fileDataLength, int32_t* ackFileStart,
              uint32_t* errorCode) {
    (void)errorCode;
    if (deviceInstance != g_deviceInstance || fileInstance != FILE_INSTANCE) {
        return false;
    }
    uint32_t start = (fileStart == -1) ? g_fileDataLength : (uint32_t)fileStart;
    if (start + fileDataLength > FILE_MAX_SIZE) {
        return false; // fileFull
    }
    memcpy(g_fileData + start, fileData, fileDataLength);
    if (start + fileDataLength > g_fileDataLength) {
        g_fileDataLength = start + fileDataLength;
    }
    *ackFileStart = (int32_t)start;
    ReadDeviceDateTime(&g_fileModificationDate);
    printf("WriteFile: Ivory <- %u byte(s) at offset %d\n", fileDataLength, (int)start);
    return true;
}

// WriteProperty File_Size (cl. 12.13.6): a smaller value truncates the file at that
// position, 0 deletes all of its data (the File object stays), and a larger value
// expands it with zero octets (the new octets' value is a local matter). Ivory holds
// at most FILE_MAX_SIZE octets; a larger size is refused with VALUE_OUT_OF_RANGE.
// Any change also updates Modification_Date.
static bool SetIvoryFileSize(const uint32_t newSize, uint32_t* errorCode) {
    if (newSize > FILE_MAX_SIZE) {
        *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
        return false;
    }
    if (newSize > g_fileDataLength) {
        memset(g_fileData + g_fileDataLength, 0, newSize - g_fileDataLength);
    }
    g_fileDataLength = newSize;
    ReadDeviceDateTime(&g_fileModificationDate);
    printf("WriteProperty: File 1 (Ivory) File_Size <- %u\n", newSize);
    return true;
}

// -----------------------------------------------------------------------------
// 11. The configuration image: what a backup saves and a restore puts back
//     (DM-BR-B)
//
// A backup writes the Analog Values a client created, and their values, into
// File 1 "Ivory" as text. A restore checks that text, then makes the created
// Analog Values exactly that set again. The four backup/restore callbacks the
// stack calls are at the end of this section.
// -----------------------------------------------------------------------------
// L.13.1: "Ability to upload its configuration and allow it to be subsequently
// restored". What this device holds that another device configured is the set
// of Analog Values a client created (DM-OCD-B) and their Present_Values - the
// parameters an operator added. The image is one line per object after a header
// line:
//
//     B-AEC configuration 1
//     analog-value 100 42.5
//
// and a restore puts the device back to exactly that set: values written back,
// objects created since the backup deleted, objects deleted since recreated.
// Text keeps the image readable in any BACnet tool's file viewer; a real product
// would use a versioned binary format with a checksum.
static const char* const CONFIGURATION_IMAGE_HEADER = "B-AEC configuration 1\n";
static const char* const CONFIGURATION_IMAGE_ANALOG_VALUE = "analog-value";

// A restore is checked in CompleteRestore (inside Tick) and applied by the main
// loop right after Tick returns: applying it adds and removes objects, and a
// callback must not call back into the stack. CompleteRestore is also the only
// place the restore can fail in a way the client sees (see CompleteRestore), so
// it checks everything ApplyRestoredConfiguration relies on.
struct RestoredAnalogValue {
    uint32_t objectInstance;
    float presentValue;
};
static RestoredAnalogValue g_restoredAnalogValues[MAX_CREATED_ANALOG_VALUES];
static uint32_t g_restoredAnalogValueCount = 0;
static bool g_restorePending = false;

static void BuildConfigurationImage() {
    uint32_t length = 0;
    length += (uint32_t)snprintf((char*)g_fileData + length, FILE_MAX_SIZE - length, "%s", CONFIGURATION_IMAGE_HEADER);
    for (uint32_t slotIndex = 0; slotIndex < MAX_CREATED_ANALOG_VALUES; ++slotIndex) {
        const CreatedAnalogValue& createdValue = g_createdAnalogValues[slotIndex];
        if (createdValue.inUse && length < FILE_MAX_SIZE) {
            length += (uint32_t)snprintf((char*)g_fileData + length, FILE_MAX_SIZE - length, "%s %u %.6g\n",
                                         CONFIGURATION_IMAGE_ANALOG_VALUE, createdValue.objectInstance,
                                         createdValue.presentValue);
        }
    }
    g_fileDataLength = length < FILE_MAX_SIZE ? length : FILE_MAX_SIZE;
    ReadDeviceDateTime(&g_fileModificationDate);
}

// Parse Ivory's content into g_restoredAnalogValues. False (and nothing staged)
// if it is not an image this device wrote: a wrong header, an unreadable line,
// more than MAX_CREATED_ANALOG_VALUES objects, or the same object twice. An image
// that passes holds at most MAX_CREATED_ANALOG_VALUES different objects, so once
// the objects it does not name are deleted, every one it names has a slot.
static bool ParseConfigurationImage() {
    const std::string image((const char*)g_fileData, g_fileDataLength);
    const size_t headerLength = strlen(CONFIGURATION_IMAGE_HEADER);
    if (image.compare(0, headerLength, CONFIGURATION_IMAGE_HEADER) != 0) {
        printf("CompleteRestore: REJECTED - Ivory does not hold a B-AEC configuration image\n");
        return false;
    }
    uint32_t parsedCount = 0;
    size_t lineStart = headerLength;
    while (lineStart < image.size()) {
        size_t lineEnd = image.find('\n', lineStart);
        if (lineEnd == std::string::npos) {
            lineEnd = image.size();
        }
        const std::string line = image.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1;
        if (line.empty()) {
            continue;
        }
        const size_t typeLength = strlen(CONFIGURATION_IMAGE_ANALOG_VALUE);
        if (line.compare(0, typeLength, CONFIGURATION_IMAGE_ANALOG_VALUE) != 0 || parsedCount >= MAX_CREATED_ANALOG_VALUES) {
            printf("CompleteRestore: REJECTED - unreadable image line \"%s\"\n", line.c_str());
            return false;
        }
        const char* instanceText = line.c_str() + typeLength;
        char* parseEnd = NULL;
        const unsigned long parsedInstance = strtoul(instanceText, &parseEnd, 10);
        const char* valueText = parseEnd;
        const double parsedValue = strtod(valueText, &parseEnd);
        if (valueText == instanceText || parseEnd == valueText || *parseEnd != '\0' || parsedInstance > 4194302) {
            printf("CompleteRestore: REJECTED - unreadable image line \"%s\"\n", line.c_str());
            return false;
        }
        for (uint32_t earlierIndex = 0; earlierIndex < parsedCount; ++earlierIndex) {
            if (g_restoredAnalogValues[earlierIndex].objectInstance == (uint32_t)parsedInstance) {
                printf("CompleteRestore: REJECTED - the image names Analog Value %lu twice\n", parsedInstance);
                return false;
            }
        }
        g_restoredAnalogValues[parsedCount].objectInstance = (uint32_t)parsedInstance;
        g_restoredAnalogValues[parsedCount].presentValue = (float)parsedValue;
        parsedCount++;
    }
    g_restoredAnalogValueCount = parsedCount;
    return true;
}

// Called from the main loop after CompleteRestore accepted an image: make the
// created Analog Values exactly the restored set. Returns false, and names the
// object, if the stack refused a step; g_createdAnalogValues then still lists
// exactly the Analog Values the device has, so the next backup is honest.
//
// Such a failure comes too late for the client: the stack finished the restore
// when CompleteRestore returned true (END_RESTORE acknowledged, Last_Restore_Time
// recorded, System_Status OPERATIONAL). CompleteRestore has already checked
// everything this function relies on, so it should not happen; if it does, only
// the console says so.
static bool ApplyRestoredConfiguration() {
    bool complete = true;
    // Delete what the image does not have.
    for (uint32_t slotIndex = 0; slotIndex < MAX_CREATED_ANALOG_VALUES; ++slotIndex) {
        CreatedAnalogValue& createdValue = g_createdAnalogValues[slotIndex];
        if (!createdValue.inUse) {
            continue;
        }
        bool inImage = false;
        for (uint32_t restoredIndex = 0; restoredIndex < g_restoredAnalogValueCount; ++restoredIndex) {
            inImage = inImage || g_restoredAnalogValues[restoredIndex].objectInstance == createdValue.objectInstance;
        }
        if (inImage) {
            continue;
        }
        // RemoveObject also returns true when the object could not be removed, so
        // ask the stack whether it is gone.
        if (!BACnetStack_RemoveObject(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, createdValue.objectInstance) ||
            BACnetStack_ObjectExists(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, createdValue.objectInstance)) {
            printf("Restore: FAILED to remove Analog Value %u - it is still on the device\n",
                   createdValue.objectInstance);
            complete = false;
            continue; // keep its slot: the object still exists
        }
        printf("Restore: removed Analog Value %u (created after the backup)\n", createdValue.objectInstance);
        createdValue.inUse = false;
    }
    // Recreate what is missing, and put every value back.
    for (uint32_t restoredIndex = 0; restoredIndex < g_restoredAnalogValueCount; ++restoredIndex) {
        const RestoredAnalogValue& restoredValue = g_restoredAnalogValues[restoredIndex];
        CreatedAnalogValue* createdValue = FindCreatedAnalogValue(restoredValue.objectInstance);
        if (createdValue == NULL) {
            createdValue = FindFreeAnalogValueSlot();
            if (createdValue == NULL) {
                printf("Restore: FAILED to recreate Analog Value %u - no free slot\n", restoredValue.objectInstance);
                complete = false;
                continue;
            }
            if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, restoredValue.objectInstance)) {
                printf("Restore: FAILED to recreate Analog Value %u - the stack refused it\n",
                       restoredValue.objectInstance);
                complete = false;
                continue;
            }
            createdValue->inUse = true;
            createdValue->objectInstance = restoredValue.objectInstance;
            printf("Restore: recreated Analog Value %u\n", restoredValue.objectInstance);
        }
        createdValue->presentValue = restoredValue.presentValue;
        printf("Restore: Analog Value %u Present_Value <- %.6g\n", restoredValue.objectInstance,
               restoredValue.presentValue);
        // Tell COV subscribers. The value is restored either way; a false here only
        // means no notification went out.
        if (!BACnetStack_UpdateValue(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, restoredValue.objectInstance,
                                     PROPERTY_IDENTIFIER_PRESENT_VALUE)) {
            printf("Restore: no COV notification for Analog Value %u (UpdateValue refused)\n",
                   restoredValue.objectInstance);
        }
    }
    if (!complete) {
        printf("Restore: INCOMPLETE - the device does not hold the backed-up configuration; "
               "see the FAILED line(s) above\n");
    }
    return complete;
}

bool PrepareBackup(const uint32_t deviceInstance) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    BuildConfigurationImage();
    printf("PrepareBackup: wrote the configuration image into Ivory (%u byte(s)) for AtomicReadFile\n",
           g_fileDataLength);
    return true;
}
bool CompleteBackup(const uint32_t deviceInstance) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    printf("CompleteBackup: backup session ended\n");
    return true;
}
bool PrepareRestore(const uint32_t deviceInstance) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // The client writes the whole image from offset 0; start from an empty file
    // so a shorter image cannot leave the old one's tail behind.
    g_fileDataLength = 0;
    printf("PrepareRestore: ready to accept the configuration image into Ivory (AtomicWriteFile)\n");
    return true;
}
// END_RESTORE (wasAborted false) or ABORT_RESTORE (wasAborted true). The return
// value is how the client learns whether a restore worked: true and the stack
// records Last_Restore_Time and System_Status reads OPERATIONAL; false and it
// records nothing and System_Status reads DOWNLOAD_REQUIRED. The END_RESTORE
// request itself is acknowledged either way. Return false for any image this
// device cannot apply in full: a partial restore must not look like a success.
bool CompleteRestore(const uint32_t deviceInstance, const bool wasAborted) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (wasAborted) {
        printf("CompleteRestore: restore aborted - the configuration is unchanged\n");
        return true;
    }
    if (!ParseConfigurationImage()) {
        // The configuration is unchanged, but the restore did not happen, so the
        // client is told it failed (System_Status DOWNLOAD_REQUIRED).
        return false;
    }
    g_restorePending = true;
    printf("CompleteRestore: configuration image accepted (%u Analog Value(s)); applying it\n",
           g_restoredAnalogValueCount);
    return true;
}

// -----------------------------------------------------------------------------
// 12. Object creation and deletion: a client adds and removes Analog Values
//     (DM-OCD-B)
//     https://bacnetstack.com/documentation/bibbs/dm-ocd-b/
//     https://bacnetstack.com/documentation/api-reference/objects/
//
// See g_createdAnalogValues and its helpers in section 1 for the storage these
// callbacks manage.
// -----------------------------------------------------------------------------

// Called from inside Tick(), for the CreateObject service only (never for
// BACnetStack_AddObject). Returning false has exactly one meaning here: the
// stack answers Error(resources, noSpaceForObject) and does not create the
// object - there is no error-code out-parameter on this callback (see the
// doc comment), so every decline below is that same answer regardless of why.
bool CreateObject(const uint32_t deviceInstance, const uint16_t objectType, const uint32_t objectInstance) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // Defensive only: BACnetStack_SetObjectTypeCreatable(analog-value, true) is
    // the only type marked creatable below, so the stack itself is expected to
    // reject CreateObject for every other object type - Error(object,
    // objectCreationNotPermitted) - before this callback ever fires for one.
    if (objectType != OBJECT_TYPE_ANALOG_VALUE) {
        printf("CreateObject: REJECTED - object type %u is not creatable (only analog-value is)\n", objectType);
        return false;
    }
    if (FindCreatedAnalogValue(objectInstance) != NULL) {
        // The stack already checks for an existing instance before calling this
        // callback; reaching here would mean our own table disagrees with the
        // stack's object database, which should not happen.
        printf("CreateObject: REJECTED - Analog Value %u already tracked by this example\n", objectInstance);
        return false;
    }
    CreatedAnalogValue* slot = FindFreeAnalogValueSlot();
    if (slot == NULL) {
        printf("CreateObject: REJECTED - no space left for another Analog Value (max %u)\n",
               MAX_CREATED_ANALOG_VALUES);
        return false;
    }
    slot->inUse = true;
    slot->objectInstance = objectInstance;
    slot->presentValue = 0.0f; // Present_Value starts at 0.0 until a client writes it
    printf("CreateObject: DM-OCD-B - created Analog Value %u\n", objectInstance);
    return true;
}

// Fires for a DeleteObject request AND as the rollback if CreateObject accepted
// an object that the stack then failed to finish creating (e.g. an initial-value
// WriteProperty in the same request failed). The two sites read the return
// value differently (see the doc comment): on DeleteObject, false aborts the
// request with Abort(other) and nothing is removed; on the rollback path the
// return is only logged and the stack erases the object regardless. Either way
// this function's job is the same - release whatever CreateObject allocated.
bool DeleteObject(const uint32_t deviceInstance, const uint16_t objectType, const uint32_t objectInstance) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType != OBJECT_TYPE_ANALOG_VALUE) {
        printf("DeleteObject: REJECTED - object type %u was never created by this example\n", objectType);
        return false;
    }
    CreatedAnalogValue* slot = FindCreatedAnalogValue(objectInstance);
    if (slot == NULL) {
        // The stack has already rejected an unknown object (Error(object,
        // unknownObject)) before calling us, so reaching here with nothing
        // tracked means our table and the stack's disagree - report it rather
        // than silently succeed.
        printf("DeleteObject: REJECTED - Analog Value %u is not tracked by this example\n", objectInstance);
        return false;
    }
    slot->inUse = false;
    printf("DeleteObject: DM-OCD-B - removed Analog Value %u\n", objectInstance);
    return true;
}

// Build the 6-octet BACnet/IP connection string for the LOCAL SUBNET BROADCAST:
// the directed broadcast address (IP | ~mask) followed by the UDP port in network
// byte order. (When the mask is 0.0.0.0 - the helper's fallback - this collapses to
// the limited broadcast 255.255.255.255.)
static void LocalBroadcastConnString(uint8_t out[6]) {
    out[0] = (uint8_t)(g_ipAddress[0] | ~g_ipSubnetMask[0]);
    out[1] = (uint8_t)(g_ipAddress[1] | ~g_ipSubnetMask[1]);
    out[2] = (uint8_t)(g_ipAddress[2] | ~g_ipSubnetMask[2]);
    out[3] = (uint8_t)(g_ipAddress[3] | ~g_ipSubnetMask[3]);
    out[4] = (uint8_t)(g_bacnetIpUdpPort >> 8);
    out[5] = (uint8_t)(g_bacnetIpUdpPort & 0xFF);
}

// -----------------------------------------------------------------------------
// 13. main(): load the stack, create the device and its objects, then run it
// -----------------------------------------------------------------------------
int main(int argc, char** argv) {
    // Show printf output immediately, even when stdout is piped to a file.
    setvbuf(stdout, NULL, _IONBF, 0);

    // --- Load the CAS BACnet Stack -------------------------------------------
    if (!LoadBACnetFunctions()) {
        fprintf(stderr, "Error: failed to load the CAS BACnet Stack: %s\n",
                CASBACnetStackAdapter_LastError());
        return 1;
    }

    // g_firmwareRevision (Device object property 44) - see its own doc
    // comment above for why this is the STACK's version, not this example's
    // own (that's Application_Software_Version/APP_VERSION instead). Must
    // happen after LoadBACnetFunctions() (these getters ARE some of the
    // functions it loads) and before the Device object is ever readable.
    {
        char buf[32];
        snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
                 BACnetStack_GetAPIMajorVersion(), BACnetStack_GetAPIMinorVersion(),
                 BACnetStack_GetAPIPatchVersion(), BACnetStack_GetAPIBuildVersion());
        g_firmwareRevision = buf;
    }

    // --- Command line + version --------------------------------------------
    // The help lists exactly the options this example reads: --dcc-password (a
    // B-AEC executes DeviceCommunicationControl and ReinitializeDevice, including
    // backup and restore), --deviceName and --xml (below), and its own
    // --no-simulated-alarms (PrintExampleOptions(), section 1).
    CASExampleHelper::SetExampleOptionsHelp(PrintExampleOptions);
    if (CASExampleHelper::HandleHelpAndVersionArgs(argc, argv, APP_NAME, APP_VERSION,
                                                   true,    // --dcc-password
                                                   true)) { // --deviceName
        return 0;
    }
    const uint16_t port = CASExampleHelper::ParsePortArg(argc, argv, 47808);
    g_deviceInstance = CASExampleHelper::ParseDeviceIdArg(argc, argv, g_deviceInstance);
    g_deviceName = CASExampleHelper::ParseDeviceNameArg(argc, argv, DEVICE_NAME);
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--no-simulated-alarms") == 0) {
            g_simulatedAlarms = false;
        }
    }
    CASExampleHelper::ParseXmlLogArg(argc, argv); // --xml: dump every RX/TX frame as XML instead of one line (off by default)
    g_dccPassword = CASExampleHelper::ParseDccPasswordArg(argc, argv, DEFAULT_DCC_PASSWORD);
    CASExampleHelper::PrintVersion(APP_NAME, APP_VERSION);
    if (g_dccPassword[0] != '\0') {
        // Say THAT a password is set, never what it is.
        printf("FYI: DeviceCommunicationControl and ReinitializeDevice (including backup/restore) "
               "require a password (--dcc-password).\n");
    }

    // --- Bind the BACnet/IP socket -----------------------------------------
    if (!CASExampleHelper::SetupUDP(port)) {
        return 1;
    }

    // Capture the BACnet/IP addressing the Network Port object will report.
    g_bacnetIpUdpPort = port;
    if (!CASExampleHelper::GetLocalIPv4(g_ipAddress, g_ipSubnetMask)) {
        printf("FYI: could not read a local IPv4 address; Network Port IP_Address "
               "will report 0.0.0.0.\n");
    }

    // The device clock starts on the host clock (offset 0, section 8).
    ReadDeviceDateTime(&g_fileModificationDate); // Ivory's content is created (empty) now

    // --- Register callbacks -------------------------------------------------
    // Tell the helper which Network Port object owns the socket it just bound.
    CASExampleHelper::SetNetworkPortInstance(NETWORK_PORT_INSTANCE);
    // The transport + time callbacks are shared boilerplate.
    CASExampleHelper::RegisterCommonCallbacks();
    // The property callbacks are specific to this example (sections 3, 4, 5 and 7).
    // https://bacnetstack.com/documentation/api-reference/property-callbacks/
    BACnetStack_RegisterCallbackGetPropertyReal(GetPropertyReal);
    BACnetStack_RegisterCallbackGetPropertyEnumerated(GetPropertyEnumerated);
    BACnetStack_RegisterCallbackGetPropertyUnsignedInteger(GetPropertyUnsignedInteger);
    BACnetStack_RegisterCallbackGetPropertyCharacterString(GetPropertyCharString);
    BACnetStack_RegisterCallbackGetPropertyBool(GetPropertyBool);
    BACnetStack_RegisterCallbackGetPropertyOctetString(GetPropertyOctetString);
    // Local_Date / Local_Time (section 8) and Ivory's Modification_Date.
    BACnetStack_RegisterCallbackGetPropertyDate(GetPropertyDate);
    BACnetStack_RegisterCallbackGetPropertyTime(GetPropertyTime);
    // The elevator list callbacks (section 4) and the landing-call write (section 5).
    BACnetStack_RegisterCallbackGetListOfEnumerations(GetListOfEnumerations);
    BACnetStack_RegisterCallbackGetListElevatorGroupLandingCallStatus(GetListElevatorGroupLandingCallStatus);
    BACnetStack_RegisterCallbackGetSequenceLiftAssignedLandingCall(GetSequenceLiftAssignedLandingCall);
    BACnetStack_RegisterCallbackGetSequenceLiftRegisteredCarCall(GetSequenceLiftRegisteredCarCall);
    BACnetStack_RegisterCallbackGetSequenceLiftLandingDoorStatus(GetSequenceLiftLandingDoorStatus);
    BACnetStack_RegisterCallbackSetElevatorGroupLandingCallControl(SetElevatorGroupLandingCallControl);
    // The Set callbacks that make this a controller (DS-WP-B/DS-WPM-B, section 7).
    BACnetStack_RegisterCallbackSetPropertyReal(SetPropertyReal);
    BACnetStack_RegisterCallbackSetPropertyEnumerated(SetPropertyEnumerated);
    BACnetStack_RegisterCallbackSetPropertyUnsignedInteger(SetPropertyUnsignedInteger);
    BACnetStack_RegisterCallbackSetPropertyBool(SetPropertyBool);       // Ivory's Archive (DM-BR-B)
    BACnetStack_RegisterCallbackSetPropertyNull(SetPropertyNull);
    // Device-management + alarming callbacks this profile needs.
    BACnetStack_RegisterCallbackDeviceCommunicationControl(DeviceCommunicationControl); // DM-DCC-B
    BACnetStack_RegisterCallbackAcknowledgeAlarm(AcknowledgeAlarm);                     // AE-ACK-B
    BACnetStack_RegisterCallbackReinitializeDevice(ReinitializeDevice);                 // DM-RD-B
    BACnetStack_RegisterCallbackSetSystemTime(SetSystemTime);                          // DM-TS-B
    // CreateObject/DeleteObject (DM-OCD-B, section 12).
    BACnetStack_RegisterCallbackCreateObject(CreateObject);
    BACnetStack_RegisterCallbackDeleteObject(DeleteObject);
    // Backup and restore (DM-BR-B, sections 10 and 11): File 1 "Ivory" carries
    // the payload, and the four backup/restore lifecycle callbacks.
    BACnetStack_RegisterCallbackReadFile(ReadFile);
    BACnetStack_RegisterCallbackWriteFile(WriteFile);
    BACnetStack_RegisterCallbackPrepareBackup(PrepareBackup);
    BACnetStack_RegisterCallbackCompleteBackup(CompleteBackup);
    BACnetStack_RegisterCallbackPrepareRestore(PrepareRestore);
    BACnetStack_RegisterCallbackCompleteRestore(CompleteRestore);

    // --- Create the device --------------------------------------------------
    if (!BACnetStack_AddDevice(g_deviceInstance)) {
        printf("Error: Failed to add the Device %u.\n", g_deviceInstance);
        return 1;
    }

    // Enable the services a B-AEC must execute. We set each one explicitly so the
    // profile requirements are obvious. Service numbers with no matching
    // CASBACnetStackExampleConstants.h entry in common/ are named here
    // (BACnetServicesSupported, ANSI/ASHRAE 135-2024 clause 21).
    static const uint32_t SERVICE_CREATE_OBJECT = 10;
    static const uint32_t SERVICE_DELETE_OBJECT = 11;
    static const uint32_t SERVICE_ATOMIC_READ_FILE = 6;
    static const uint32_t SERVICE_ATOMIC_WRITE_FILE = 7;
    static const uint32_t SERVICE_READ_RANGE = 35;
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_READ_PROPERTY, true)) {
        printf("Error: Failed to enable the ReadProperty (DS-RP-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_READ_PROPERTY_MULTIPLE, true)) {
        printf("Error: Failed to enable the ReadPropertyMultiple (DS-RPM-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WRITE_PROPERTY, true)) {
        printf("Error: Failed to enable the WriteProperty (DS-WP-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WRITE_PROPERTY_MULTIPLE, true)) {
        printf("Error: Failed to enable the WritePropertyMultiple (DS-WPM-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_DEVICE_COMMUNICATION_CONTROL, true)) {
        printf("Error: Failed to enable the DeviceCommunicationControl (DM-DCC-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_REINITIALIZE_DEVICE, true)) {
        printf("Error: Failed to enable the ReinitializeDevice (DM-RD-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_TIME_SYNCHRONIZATION, true)) {
        printf("Error: Failed to enable the TimeSynchronization (DM-TS-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_ACKNOWLEDGE_ALARM, true)) {
        printf("Error: Failed to enable the AcknowledgeAlarm (AE-ACK-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_GET_EVENT_INFORMATION, true)) {
        printf("Error: Failed to enable the GetEventInformation (AE-INFO-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_CONFIRMED_EVENT_NOTIFICATION, true)) {
        printf("Error: Failed to enable the ConfirmedEventNotification (AE-N-I-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_UNCONFIRMED_EVENT_NOTIFICATION, true)) {
        printf("Error: Failed to enable the UnconfirmedEventNotification (AE-N-I-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_CREATE_OBJECT, true)) {
        printf("Error: Failed to enable the CreateObject (DM-OCD-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_DELETE_OBJECT, true)) {
        printf("Error: Failed to enable the DeleteObject (DM-OCD-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_ATOMIC_READ_FILE, true)) {
        printf("Error: Failed to enable the AtomicReadFile (DM-BR-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_ATOMIC_WRITE_FILE, true)) {
        printf("Error: Failed to enable the AtomicWriteFile (DM-BR-B) service.\n");
        return 1;
    }
    // AE-EL-I-B executes ReadRange (135-2024 Annex K.2.21): it is the only way
    // a client can read the Event Log's Log_Buffer (cl. 12.27.13). readRange = 35.
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_READ_RANGE, true)) {
        printf("Error: Failed to enable the ReadRange (AE-EL-I-B) service.\n");
        return 1;
    }
    // DS-COV-B / DS-COVM-B: SubscribeCOV and SubscribeCOVPropertyMultiple. The
    // service enum has no separate SubscribeCOVPropertyMultiple constant in
    // CASBACnetStackExampleConstants.h (it mirrors only the handful the other
    // examples need), so it is named here: subscribeCovPropertyMultiple = 41.
    static const uint32_t SERVICE_SUBSCRIBE_COV = 5;
    static const uint32_t SERVICE_SUBSCRIBE_COV_PROPERTY_MULTIPLE = 41;
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_SUBSCRIBE_COV, true)) {
        printf("Error: Failed to enable the SubscribeCOV (DS-COV-B) service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_SUBSCRIBE_COV_PROPERTY_MULTIPLE, true)) {
        printf("Error: Failed to enable the SubscribeCOVPropertyMultiple (DS-COVM-B) service.\n");
        return 1;
    }

    // Discovery: Who-Is/I-Am (DM-DDB-B) and Who-Has/I-Have (DM-DOB-B) - answer.
    // DM-DDB-A: this profile also INITIATES discovery, demonstrated
    // on demand with the 'd' key (see the main loop below), not unconditionally
    // at start-up - enabling the service is what lets BACnetStack_SendWhoIs work.
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WHO_IS, true) ||
        !BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_I_AM, true) ||
        !BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WHO_HAS, true) ||
        !BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_I_HAVE, true)) {
        printf("Error: Failed to enable the discovery services (Who-Is/I-Am, Who-Has/I-Have).\n");
        return 1;
    }

    // --- Add the read-only base sensor objects (series convention) ----------
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_ANALOG_INPUT, ANALOG_INPUT_INSTANCE)) {
        printf("Error: Failed to add Analog Input %u (Bronze).\n", ANALOG_INPUT_INSTANCE);
        return 1;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_BINARY_INPUT, BINARY_INPUT_INSTANCE)) {
        printf("Error: Failed to add Binary Input %u (Emerald).\n", BINARY_INPUT_INSTANCE);
        return 1;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_MULTI_STATE_INPUT, MULTI_STATE_INPUT_INSTANCE)) {
        printf("Error: Failed to add Multi-State Input %u (Hot Pink).\n", MULTI_STATE_INPUT_INSTANCE);
        return 1;
    }

    // --- Add the commandable output objects ----------------------------------
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_ANALOG_OUTPUT, ANALOG_OUTPUT_INSTANCE)) {
        printf("Error: Failed to add Analog Output %u (Chartreuse).\n", ANALOG_OUTPUT_INSTANCE);
        return 1;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_BINARY_OUTPUT, BINARY_OUTPUT_INSTANCE)) {
        printf("Error: Failed to add Binary Output %u (Fuchsia).\n", BINARY_OUTPUT_INSTANCE);
        return 1;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_MULTI_STATE_OUTPUT, MULTI_STATE_OUTPUT_INSTANCE)) {
        printf("Error: Failed to add Multi-State Output %u (Indigo).\n", MULTI_STATE_OUTPUT_INSTANCE);
        return 1;
    }

    // --- Add the Network Port object ----------------------------------------
    // https://bacnetstack.com/documentation/data-links/bacnet-ip/network-port/
    if (!BACnetStack_AddNetworkPortObject(
            g_deviceInstance, NETWORK_PORT_INSTANCE,
            NETWORK_PORT_NETWORK_TYPE_IPV4,
            NETWORK_PORT_PROTOCOL_LEVEL_BACNET_APPLICATION,
            0,  // networkNumber: not configured
            NETWORK_NUMBER_QUALITY_UNKNOWN,
            NETWORK_PORT_REFERENCE_PORT_NONE)) {
        printf("Error: Failed to add Network Port 1 (Vermilion).\n");
        return 1;
    }

    // --- Event Log 1 "Beige" (AE-EL-I-B) -----------------------------------
    // https://bacnetstack.com/documentation/bibbs/ae-el-i-b/
    // See the constant block above: every property here is stack-held, not
    // served through this file's callbacks.
    if (!BACnetStack_AddEventLogObject(g_deviceInstance, EVENT_LOG_INSTANCE, EVENT_LOG_MAX_BUFFER_SIZE)) {
        printf("Error: Failed to add Event Log 1 (Beige).\n");
        return 1;
    }
    // Log_Enable is one of the stack-held properties BACnetStack_AddEventLogObject
    // already enables and defaults to writable - explicit here for clarity/review,
    // matching this file's "every profile requirement is visible" style.
    if (!BACnetStack_SetPropertyWritable(g_deviceInstance, OBJECT_TYPE_EVENT_LOG,
                                         EVENT_LOG_INSTANCE, PROPERTY_IDENTIFIER_ENABLE, true)) {
        printf("Error: Failed to make Event Log 1 (Beige) Log_Enable writable.\n");
        return 1;
    }

    // --- Schedule 1 "Saffron" and Calendar 1 "Cream" (SCHED-I-B) -------------
    // Saffron drives Analog Output 1 "Chartreuse" at SCHEDULE_WRITE_PRIORITY.
    // https://bacnetstack.com/documentation/bibbs/sched-i-b/
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_SCHEDULE, SCHEDULE_INSTANCE)) {
        printf("Error: Failed to add Schedule 1 (Saffron).\n");
        return 1;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_CALENDAR, CALENDAR_INSTANCE)) {
        printf("Error: Failed to add Calendar 1 (Cream).\n");
        return 1;
    }
    if (!BACnetStack_AddScheduleObject(g_deviceInstance, SCHEDULE_INSTANCE)) {
        printf("Error: Failed to create the stack-held schedule data for Saffron.\n");
        return 1;
    }
    if (!BACnetStack_AddScheduleObjectPropertyReference(
            g_deviceInstance, SCHEDULE_INSTANCE,
            g_deviceInstance, OBJECT_TYPE_ANALOG_OUTPUT, ANALOG_OUTPUT_INSTANCE,
            PROPERTY_IDENTIFIER_PRESENT_VALUE, false, 0)) {
        printf("Error: Failed to point Saffron at Analog Output 1 (Chartreuse).\n");
        return 1;
    }
    if (!BACnetStack_SetSchedulePriorityForWriting(g_deviceInstance, SCHEDULE_INSTANCE, SCHEDULE_WRITE_PRIORITY)) {
        printf("Error: Failed to set Saffron's Priority_For_Writing.\n");
        return 1;
    }
    if (!BACnetStack_SetScheduleDefault(g_deviceInstance, SCHEDULE_INSTANCE,
                                        4 /*Real*/, 0, SCHEDULE_DEFAULT_VALUE)) {
        printf("Error: Failed to set Saffron's Schedule_Default.\n");
        return 1;
    }
    // Effective for the current calendar year - a wide, obviously-safe window
    // for a demo device; a real deployment would set the actual commissioning
    // period.
    if (!BACnetStack_SetScheduleEffectivePeriod(g_deviceInstance, SCHEDULE_INSTANCE,
                                                0, 1, 1, 0, 12, 31)) {
        printf("Error: Failed to set Saffron's Effective_Period.\n");
        return 1;
    }
    // One weekly transition: every Monday at 08:00, Chartreuse moves to the
    // demo value. (Weekly_Schedule day order is 0=Monday..6=Sunday - see
    // BACnetStack_AddScheduleWeeklyTimeValue's doc comment - NOT C's tm_wday.)
    if (!BACnetStack_AddScheduleWeeklyTimeValue(g_deviceInstance, SCHEDULE_INSTANCE,
                                                0 /*Monday*/, 8, 0, 0, 0,
                                                4 /*Real*/, 0, SCHEDULE_DEMO_VALUE)) {
        printf("Error: Failed to add Saffron's weekly Monday 08:00 transition.\n");
        return 1;
    }
    // One exception: an inline calendar-date entry (periodType 0 = a single
    // date, here 2026-12-25) rather than a reference to Cream's Date_List -
    // Cream (a plain AddObject Calendar) has an empty Date_List, so a
    // calendar-REFERENCE exception would never match. The inline form has no
    // such dependency. (Moving Cream to BACnetStack_AddCalendarObject is open
    // work - see TODO.md.)
    uint32_t exceptionIndex = 0;
    if (!BACnetStack_AddScheduleExceptionEventWithCalendarEntry(
            g_deviceInstance, SCHEDULE_INSTANCE, 0 /*periodType: calendar Date*/,
            2026, 12, 25, 255 /*wd1: any*/,
            0, 255, 255, 255 /*y2/m2/d2/wd2: unused for periodType 0*/,
            1 /*eventPriority: highest*/, &exceptionIndex)) {
        printf("Error: Failed to add Saffron's 2026-12-25 exception event.\n");
        return 1;
    }
    if (!BACnetStack_AddScheduleExceptionTimeValue(g_deviceInstance, SCHEDULE_INSTANCE,
                                                   exceptionIndex, 0, 0, 0, 0,
                                                   4 /*Real*/, 0, SCHEDULE_EXCEPTION_VALUE)) {
        printf("Error: Failed to add Saffron's 2026-12-25 exception time-value.\n");
        return 1;
    }

    // --- File 1 "Ivory" and backup and restore (DM-BR-B) --------------------
    // https://bacnetstack.com/documentation/bibbs/dm-br-b/
    if (!BACnetStack_AddFileObject(g_deviceInstance, FILE_INSTANCE, true /*isWritable*/,
                                   true /*isConfigurationFile*/, (uint8_t)FILE_ACCESS_METHOD_STREAM)) {
        printf("Error: Failed to add File 1 (Ivory).\n");
        return 1;
    }
    if (!BACnetStack_SetPropertyWritable(g_deviceInstance, OBJECT_TYPE_FILE, FILE_INSTANCE,
                                         PROPERTY_IDENTIFIER_ARCHIVE, true)) {
        printf("Error: Failed to make Archive writable on File 1 (Ivory).\n");
        return 1;
    }
    if (!BACnetStack_SetBackupAndRestoreEnabled(g_deviceInstance, 5 /*backupPreparationTime*/,
                                                5 /*restorePreparationTime*/, 5 /*restoreCompletionTime*/,
                                                120 /*backupFailureTimeout*/, true)) {
        printf("Error: could not enable Backup and Restore (DM-BR-B).\n");
        return 1;
    }

    // --- Analog Value is the ONLY creatable object type (DM-OCD-B) -----------
    // https://bacnetstack.com/documentation/bibbs/dm-ocd-b/
    // SetObjectTypeCreatable's own doc comment warns
    // creatable=true is one-directional (it also marks the type as supported
    // in Protocol_Object_Types_Supported; creatable=false would NOT un-mark
    // it) - not a concern here since this is set once at start-up and never
    // toggled off. SetPropertyByObjectTypeWritable is the per-object-TYPE
    // variant of SetPropertyWritable: it applies to the default template used
    // for objects created LATER at runtime (see its doc comment), which is
    // exactly what a client-created Analog Value needs for Present_Value to be
    // writable - there is no per-instance object to call SetPropertyWritable
    // on yet at start-up.
    if (!BACnetStack_SetObjectTypeCreatable(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, true)) {
        printf("Error: could not mark Analog Value creatable (DM-OCD-B).\n");
        return 1;
    }
    if (!BACnetStack_SetPropertyByObjectTypeWritable(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE,
                                                      PROPERTY_IDENTIFIER_PRESENT_VALUE, true)) {
        printf("Error: could not make a created Analog Value's Present_Value writable.\n");
        return 1;
    }

    // --- Enable the OPTIONAL properties we choose to expose ------------------
    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_DEVICE,
                                        g_deviceInstance, PROPERTY_IDENTIFIER_DESCRIPTION, true)) {
        printf("Error: Failed to enable Description on the Device object.\n");
        return 1;
    }
    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_MULTI_STATE_INPUT,
                                        MULTI_STATE_INPUT_INSTANCE, PROPERTY_IDENTIFIER_STATE_TEXT, true)) {
        printf("Error: Failed to enable State_Text on Multi-State Input 1 (Hot Pink).\n");
        return 1;
    }
    // Analog Input 1 (Bronze) supports COV reporting (DS-COV-B), so its COV_Increment
    // is required (cl. 12.2 footnote 2); GetPropertyReal serves the value.
    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_ANALOG_INPUT,
                                        ANALOG_INPUT_INSTANCE, PROPERTY_IDENTIFIER_COV_INCREMENT, true)) {
        printf("Error: Failed to enable COV_Increment on Analog Input 1 (Bronze).\n");
        return 1;
    }

    // --- Make the three output objects commandable ---------------------------
    // For an Analog/Binary/Multi-State Output these calls are mostly a no-op (the
    // stack already makes them commandable), but they are required the moment
    // this pattern is copied to an optionally-commandable type (an
    // Analog/Binary/Multi-State VALUE).
    struct CommandableObject { uint16_t type; uint32_t instance; };
    const CommandableObject outputs[] = {
        { OBJECT_TYPE_ANALOG_OUTPUT,      ANALOG_OUTPUT_INSTANCE },
        { OBJECT_TYPE_BINARY_OUTPUT,      BINARY_OUTPUT_INSTANCE },
        { OBJECT_TYPE_MULTI_STATE_OUTPUT, MULTI_STATE_OUTPUT_INSTANCE },
    };
    for (size_t i = 0; i < sizeof(outputs) / sizeof(outputs[0]); ++i) {
        if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, outputs[i].type, outputs[i].instance,
                                            PROPERTY_IDENTIFIER_PRIORITY_ARRAY, true) ||
            !BACnetStack_SetPropertyEnabled(g_deviceInstance, outputs[i].type, outputs[i].instance,
                                            PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT, true) ||
            !BACnetStack_SetPropertyWritable(g_deviceInstance, outputs[i].type, outputs[i].instance,
                                             PROPERTY_IDENTIFIER_PRESENT_VALUE, true)) {
            printf("Error: Failed to make object type %u instance %u commandable.\n",
                   outputs[i].type, outputs[i].instance);
            return 1;
        }
    }

    // --- COV (DS-COV-B, DS-COVM-B): Analog Input 1 (Bronze) on TWO properties
    // https://bacnetstack.com/documentation/using-the-stack/cov-alarms-trends/
    // A plain SubscribeCOV on a standard object type (Analog Input included)
    // already works without this; SetPropertySubscribable is what lets a
    // SubscribeCOVPropertyMultiple request name Status_Flags too, so one
    // multi-property notification carries both.
    if (!BACnetStack_SetPropertySubscribable(g_deviceInstance, OBJECT_TYPE_ANALOG_INPUT,
                                             ANALOG_INPUT_INSTANCE, PROPERTY_IDENTIFIER_PRESENT_VALUE, true) ||
        !BACnetStack_SetPropertySubscribable(g_deviceInstance, OBJECT_TYPE_ANALOG_INPUT,
                                             ANALOG_INPUT_INSTANCE, PROPERTY_IDENTIFIER_STATUS_FLAGS, true)) {
        printf("Error: Failed to make Analog Input 1 (Bronze) Present_Value/Status_Flags subscribable.\n");
        return 1;
    }
    // Table capacities. 0 = unbounded is the same default the stack already
    // enforces (28800 s max lifetime); called explicitly so the profile's
    // intent is visible in the code, matching the series convention.
    if (!BACnetStack_SetCOVSettings(g_deviceInstance, 0, 28800) ||
        !BACnetStack_SetCOVMultipleSettings(g_deviceInstance, 0)) {
        printf("Error: Failed to configure COV / COV-Multiple subscription settings.\n");
        return 1;
    }

    // --- Elevator Group 1 (Maroon), Lift 1 (Mauve), Escalator 1 (Mint) ------
    // https://bacnetstack.com/documentation/objects/
    // Maroon groups Mauve (a group of Lifts); supportLandingCallStatus=true turns
    // on the (read-only, in this device) LandingCalls property.
    //
    // Positive Integer Value 1 (Turquoise) - the object Maroon's Machine_Room_ID
    // will name - MUST be added first. CASBACnetStackDLL.h's doc comment on
    // BACnetStack_AddElevatorGroupObject reads as though the stack creates it
    // automatically ("If the Positive Integer Value Object does not exist, this
    // function will create it"); verified against the running stack, it does
    // NOT - AddElevatorGroupObject fails outright with "Create the Positive
    // Integer Value object before adding the Elevator Group object" otherwise.
    // Trust the measured behaviour, not the comment.
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_POSITIVE_INTEGER_VALUE, MACHINE_ROOM_ID_INSTANCE)) {
        printf("Error: Failed to add Positive Integer Value 1 (Turquoise).\n");
        return 1;
    }
    if (!BACnetStack_AddElevatorGroupObject(g_deviceInstance, ELEVATOR_GROUP_INSTANCE,
                                            MACHINE_ROOM_ID_INSTANCE, ELEVATOR_GROUP_ID,
                                            true /*isGroupOfLifts*/, true /*supportLandingCallStatus*/)) {
        printf("Error: Failed to add Elevator Group 1 (Maroon).\n");
        return 1;
    }
    if (!BACnetStack_AddLiftOrEscalatorObject(g_deviceInstance, OBJECT_TYPE_LIFT, LIFT_INSTANCE,
                                              ELEVATOR_GROUP_INSTANCE, ELEVATOR_GROUP_ID, LIFT_INSTALLATION_ID)) {
        printf("Error: Failed to add Lift 1 (Mauve).\n");
        return 1;
    }
    // Mint is an Escalator, not a Lift - it cannot belong to Maroon (a group of
    // Lifts), so it is added with the "no reference" sentinel.
    if (!BACnetStack_AddLiftOrEscalatorObject(g_deviceInstance, OBJECT_TYPE_ESCALATOR, ESCALATOR_INSTANCE,
                                              NETWORK_PORT_REFERENCE_PORT_NONE, ESCALATOR_GROUP_ID,
                                              ESCALATOR_INSTALLATION_ID)) {
        printf("Error: Failed to add Escalator 1 (Mint).\n");
        return 1;
    }

    // Optional Lift properties this example demonstrates (each exercises one of
    // the four elevator list callbacks registered above).
    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_LIFT, LIFT_INSTANCE,
                                        PROPERTY_IDENTIFIER_ASSIGNED_LANDING_CALLS, true) ||
        !BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_LIFT, LIFT_INSTANCE,
                                        PROPERTY_IDENTIFIER_REGISTERED_CAR_CALL, true) ||
        !BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_LIFT, LIFT_INSTANCE,
                                        PROPERTY_IDENTIFIER_LANDING_DOOR_STATUS, true)) {
        printf("Error: Failed to enable Lift 1 (Mauve)'s optional properties.\n");
        return 1;
    }
    // Optional Escalator properties this example demonstrates.
    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_ESCALATOR, ESCALATOR_INSTANCE,
                                        PROPERTY_IDENTIFIER_POWER_MODE, true) ||
        !BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_ESCALATOR, ESCALATOR_INSTANCE,
                                        PROPERTY_IDENTIFIER_ESCALATOR_MODE, true)) {
        printf("Error: Failed to enable Escalator 1 (Mint)'s optional properties.\n");
        return 1;
    }

    // --- Alarms (AE-N-I-B, AE-ACK-B, AE-INFO-B): Notification Class 1 (Crimson)
    // https://bacnetstack.com/documentation/using-the-stack/cov-alarms-trends/
    if (!BACnetStack_AddNotificationClassObject(
            g_deviceInstance, NOTIFICATION_CLASS_INSTANCE,
            NC_PRIORITY_TO_OFFNORMAL, NC_PRIORITY_TO_FAULT, NC_PRIORITY_TO_NORMAL,
            true /*toOffNormalAckRequired*/, false /*toFaultAck*/, true /*toNormalAck*/)) {
        printf("Error: Failed to add Notification Class 1 (Crimson).\n");
        return 1;
    }
    uint8_t recipientMac[6];
    if (RECIPIENT_USE_BROADCAST) {
        LocalBroadcastConnString(recipientMac);
    } else {
        memcpy(recipientMac, RECIPIENT_IP, 4);
        recipientMac[4] = (uint8_t)(g_bacnetIpUdpPort >> 8);
        recipientMac[5] = (uint8_t)(g_bacnetIpUdpPort & 0xFF);
    }
    const uint8_t validDaysAll = 0x7F;
    if (!BACnetStack_AddRecipientToNotificationClass(
            g_deviceInstance, NOTIFICATION_CLASS_INSTANCE,
            validDaysAll,
            0, 0, 0, 0,         // from 00:00:00.00
            23, 59, 59, 99,     // to   23:59:59.99
            RECIPIENT_PROCESS_IDENTIFIER,
            false,              // issue UNCONFIRMED notifications (works to a broadcast)
            true, true, true,   // notify on to-offnormal, to-fault, to-normal
            false, 0,           // NOT using the device choice
            true,               // use the ADDRESS choice
            0,                  // network number 0 = this local network
            recipientMac, sizeof(recipientMac))) {
        printf("Error: could not seed the Notification Class recipient (Crimson).\n");
        return 1;
    }
    // ... and make Crimson's Recipient_List WRITABLE. The stack decodes and stores
    // a written BACnetDestination list itself (it is a stack-held property, so no
    // Set callback is needed). Cl. 12.21: a read-only list would have to be the
    // single unconfirmed local-broadcast entry with Process Identifier 0.
    if (!BACnetStack_SetPropertyWritable(g_deviceInstance, OBJECT_TYPE_NOTIFICATION_CLASS,
                                         NOTIFICATION_CLASS_INSTANCE, PROPERTY_IDENTIFIER_RECIPIENT_LIST, true)) {
        printf("Error: could not make Notification Class 1 (Crimson) Recipient_List writable.\n");
        return 1;
    }

    // Arm an intrinsic ChangeOfState (boolean) algorithm on Lift 1 (Mauve)'s
    // Passenger_Alarm: alarmValue=true means "Passenger_Alarm == true is the
    // OFFNORMAL condition". See the file header comment for how this is
    // simulated (a 30-second timer, never a write).
    if (!BACnetStack_SetAlarmsAndEventsForObjectEnabled(
            g_deviceInstance, OBJECT_TYPE_LIFT, LIFT_INSTANCE,
            NOTIFICATION_CLASS_INSTANCE, NOTIFY_TYPE_ALARM,
            true /*enableToOffNormal*/, false /*enableToFault*/, true /*enableToNormal*/,
            true /*enableEventDetection*/,
            true /*enabled - 6.x dropped this argument's default, so pass it explicitly*/)) {
        printf("Error: could not enable alarms on Lift 1 (Mauve).\n");
        return 1;
    }
    if (!BACnetStack_SetIntrinsicChangeOfStateAlgorithmBool(
            g_deviceInstance, OBJECT_TYPE_LIFT, LIFT_INSTANCE,
            true /*alarmValue: Passenger_Alarm == true is OFFNORMAL*/,
            0 /*timeDelay*/, false, 0, true /*enable*/)) {
        printf("Error: could not arm the ChangeOfState algorithm on Mauve's Passenger_Alarm.\n");
        return 1;
    }

    // Who-Is is answered automatically once WHO_IS/I_AM are enabled above. Every
    // device in the series announces itself once at start-up with an I-Am.
    CASExampleHelper::SendIAm(g_deviceInstance);

    printf("FYI: Device %u (\"%s\") ready. Vendor ID %u. Accepts WriteProperty to "
           "Chartreuse/Fuchsia/Indigo and Landing_Call_Control on Maroon. Press "
           "'d' to broadcast a demo Who-Is (DM-DDB-A), or 'h' for help.\n",
           g_deviceInstance, g_deviceName, VENDOR_IDENTIFIER);

    {
        if (!g_simulatedAlarms) {
            printf("FYI: --no-simulated-alarms - the simulated Passenger_Alarm timer is off; the alarm stays cleared.\n");
        }
        const std::string testAlarmSeconds = EnvironmentVariable(TEST_PASSENGER_ALARM_SECONDS_VARIABLE);
        if (!testAlarmSeconds.empty()) {
            char* parseEnd = NULL;
            const unsigned long parsedSeconds = strtoul(testAlarmSeconds.c_str(), &parseEnd, 10);
            if (parseEnd != NULL && *parseEnd == '\0' && parsedSeconds >= 1 && parsedSeconds <= 3600) {
                g_passengerAlarmPeriodSeconds = (time_t)parsedSeconds;
                printf("FYI: TEST HOOK %s - the simulated Passenger_Alarm flips every %lu s.\n",
                       TEST_PASSENGER_ALARM_SECONDS_VARIABLE, parsedSeconds);
            } else {
                printf("FYI: ignored %s=%s (expected 1..3600).\n", TEST_PASSENGER_ALARM_SECONDS_VARIABLE,
                       testAlarmSeconds.c_str());
            }
        }
    }

    // --- Run the stack ------------------------------------------------------
    // BACnetStack_Tick() processes incoming messages and timers. Call it
    // continuously, and poll the keyboard for interactive commands.
    // https://bacnetstack.com/documentation/using-the-stack/lifecycle/
    time_t lastAlarmToggle = time(NULL);
    bool running = true;
    while (running) {
        BACnetStack_Tick();

        // --- Apply a restored configuration image (DM-BR-B, section 11) ----
        // Here, not in CompleteRestore: adding and removing objects is not done
        // from inside a callback. A failure is logged with the object it concerns.
        if (g_restorePending) {
            g_restorePending = false;
            if (!ApplyRestoredConfiguration()) {
                printf("Error: the restore was acknowledged but not fully applied.\n");
            }
        }

        // --- Move the simulated elevator car toward its landing calls (section 2)
        LiftCarTick();

        // --- Alarm demo (AE-N-I-B): flip the simulated Passenger_Alarm every 30 s
        // No write, no key - a controller still just reports what the
        // (simulated) elevator hardware is doing here, on its own schedule.
        time_t now = time(NULL);
        if (g_simulatedAlarms && now - lastAlarmToggle >= g_passengerAlarmPeriodSeconds) {
            g_liftPassengerAlarm = !g_liftPassengerAlarm;
            lastAlarmToggle = now;
            BACnetStack_UpdateValue(g_deviceInstance, OBJECT_TYPE_LIFT, LIFT_INSTANCE,
                                    PROPERTY_IDENTIFIER_PASSENGER_ALARM);
            printf("Simulated Passenger_Alarm on Lift 1 (Mauve): %s\n",
                   g_liftPassengerAlarm ? "ACTIVE" : "cleared");
        }

        // --- Deferred restart (DM-RD-B, section 9) ---------------------------
        // ReinitializeDevice only ARMED the restart; RestartDue() fires once the
        // SimpleACK has had time to reach the wire (CASExampleHelper::RESTART_DELAY_MS).
        // This example has no hardware to reset, so COLDSTART honestly restores
        // every commanded/simulated value to its power-on state and re-announces
        // with an I-Am; WARMSTART re-initializes communications but keeps the
        // commanded outputs a controls engineer set.
        CASExampleHelper::RestartKind restartKind;
        if (CASExampleHelper::RestartDue(&restartKind)) {
            if (restartKind == CASExampleHelper::RestartKind::Cold) {
                printf("Restart: COLDSTART - restoring power-on state.\n");
                g_analogInput1Value = 21.5f;
                const Commandable analogOutputAtPowerOn = { { false }, { 0 }, 20.0 };
                const Commandable binaryOutputAtPowerOn = { { false }, { 0 }, 0.0 };
                const Commandable multiStateOutputAtPowerOn = { { false }, { 0 }, 1.0 };
                g_analogOutput = analogOutputAtPowerOn;
                g_binaryOutput = binaryOutputAtPowerOn;
                g_multiStateOutput = multiStateOutputAtPowerOn;
                g_liftOutOfService = false;
                g_liftPassengerAlarm = false;
                g_escalatorOutOfService = false;
                g_escalatorPassengerAlarm = false;
                g_escalatorPowerMode = true;
                g_liftCar = LiftCar();
                g_lastLandingCallControl = LastLandingCallControl();
            } else {
                printf("Restart: WARMSTART - re-initializing, keeping commanded values.\n");
            }
            CASExampleHelper::SendIAm(g_deviceInstance);
            printf("Restart: complete. Device %u is back.\n", g_deviceInstance);
        }

        switch (CASExampleHelper::PollKey()) {
            case CASExampleHelper::KeyCommand::Help:
                CASExampleHelper::PrintHelp(APP_NAME, APP_VERSION);
                break;
            case CASExampleHelper::KeyCommand::Quit:
                running = false;
                break;
            case CASExampleHelper::KeyCommand::ArrowUp:
                g_analogInput1Value += 1.1f;
                BACnetStack_UpdateValue(g_deviceInstance, OBJECT_TYPE_ANALOG_INPUT,
                                        ANALOG_INPUT_INSTANCE, PROPERTY_IDENTIFIER_PRESENT_VALUE);
                printf("Analog Input 1 (Bronze) = %.1f C\n", g_analogInput1Value);
                break;
            case CASExampleHelper::KeyCommand::ArrowDown:
                g_analogInput1Value -= 1.1f;
                BACnetStack_UpdateValue(g_deviceInstance, OBJECT_TYPE_ANALOG_INPUT,
                                        ANALOG_INPUT_INSTANCE, PROPERTY_IDENTIFIER_PRESENT_VALUE);
                printf("Analog Input 1 (Bronze) = %.1f C\n", g_analogInput1Value);
                break;
            case CASExampleHelper::KeyCommand::DiscoverRemote: {
                // DM-DDB-A: broadcast a demo Who-Is on demand.
                // https://bacnetstack.com/documentation/using-the-stack/acting-as-a-client/
                uint8_t broadcastConn[6];
                LocalBroadcastConnString(broadcastConn);
                if (BACnetStack_SendWhoIs(broadcastConn, sizeof(broadcastConn), NETWORK_PORT_INSTANCE,
                                          true /*broadcast*/, 0, NULL, 0)) {
                    printf("DM-DDB-A: sent a Who-Is to discover other devices on the subnet.\n");
                } else {
                    printf("Error: could not send the demo Who-Is.\n");
                }
                break;
            }
            case CASExampleHelper::KeyCommand::DemoAdvance: {
                // SCHED-I-B demo: add a Weekly_Schedule transition for RIGHT NOW (today, current
                // h:m:s) instead of waiting for the pre-seeded Monday 08:00 entry.
                // The schedule engine evaluates Weekly_Schedule against the device
                // clock on every tick, so once this entry exists it is immediately
                // the latest transition today and Chartreuse (Analog Output 1)
                // moves to SCHEDULE_DEMO_VALUE at SCHEDULE_WRITE_PRIORITY on the
                // next tick.
                // The DEVICE clock (Local_Date/Local_Time), which a TimeSynchronization
                // may have moved away from the host's.
                struct tm nowTm;
                if (!GetDeviceLocalTm(&nowTm)) {
                    break;
                }
                // BACnetDailySchedule day order is 0=Monday..6=Sunday; tm_wday is
                // 0=Sunday..6=Saturday, so shift it.
                const uint8_t dayOffset = (uint8_t)((nowTm.tm_wday + 6) % 7);
                if (BACnetStack_AddScheduleWeeklyTimeValue(
                        g_deviceInstance, SCHEDULE_INSTANCE, dayOffset,
                        (uint8_t)nowTm.tm_hour, (uint8_t)nowTm.tm_min, (uint8_t)nowTm.tm_sec, 0,
                        4 /*Real*/, 0, SCHEDULE_DEMO_VALUE)) {
                    printf("Schedule 1 (Saffron): added a Weekly_Schedule entry for right now "
                           "(%02u:%02u:%02u) -> Analog Output 1 (Chartreuse) moves to %.1f at "
                           "priority %u on the next tick.\n",
                           nowTm.tm_hour, nowTm.tm_min, nowTm.tm_sec,
                           SCHEDULE_DEMO_VALUE, SCHEDULE_WRITE_PRIORITY);
                } else {
                    printf("Error: could not add the demo Weekly_Schedule entry.\n");
                }
                break;
            }
            case CASExampleHelper::KeyCommand::None:
            default:
                break;
        }

#if defined(_WIN32)
        Sleep(1); // 1 ms - be a good citizen, don't spin the CPU
#else
        usleep(1000);
#endif
    }

    CASExampleHelper::RestoreInput();
    CASExampleHelper::ShutdownUDP();
    return 0;
}
