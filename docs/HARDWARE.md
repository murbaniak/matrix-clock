# Hardware

During the planned 24–48-hour native endurance test, watch for intermittent
visual corruption during normal operation, physical brightness adjustments,
and concurrent background activity. Record visible output separately from
transmission counters. Include persistent gamma across power cycles, physical
gamma perception and physical power accuracy in commissioning. Use the
unchanged [SD-12-R01 resource thresholds](PROJECT_STATUS.md#sd-12-r01-native-resource-acceptance).

The firmware targets the PlatformIO `esp32dev` board. The project target is a 30-pin ESP32-WROOM-32 development board and a 27 × 9 serpentine SK6812 RGBW matrix with 243 pixels. Pin assignments below are from [BoardConfig.h](../include/BoardConfig.h).

| Function | ESP32 GPIO | Baseline |
| --- | --- | --- |
| Matrix data | 23 | Production uses GRBW. Wokwi uses GRB. |
| I²C SDA / SCL | 21 / 22 | BH1750 on a 100 kHz bus. Address 0x23 with ADDR low, 0x5C with ADDR high. |
| LD2410C RX / TX / OUT | 16 / 17 / 25 | UART assignment at 256000 baud and presence output input |
| MAX6675 SCK / SO / CS | 18 / 19 / 27 | Production, 3.3 V supply |
| SELECT / PLUS / MINUS / SET / AUX | 32 / 33 / 26 / 14 / 13 | Inputs with internal pull-ups, switches to ground |

[diagram.json](../diagram.json) models the ESP32, RGB matrix, five buttons and ambient light controls. ButtonService enables the internal pull-ups and treats a grounded input as pressed.
A button held during initialization is ignored until released. SHT31-D and BME280 are potential future replacements for the MAX6675.

The design target is a regulated 5 V, 10 A supply with a proposed 74AHCT125 level shifter. Firmware limits estimated matrix current to 8 A using 20 mA per active color channel at full scale and 1 mA idle per pixel. These are model inputs. Confirm actual current, supply and ground distribution, voltage drop, signal integrity, matrix orientation and all peripheral wiring during commissioning. The simulator power connections describe the virtual circuit.

## Manual button validation

Open a fresh Wokwi simulator tab with the Basic firmware and watch serial output for
`[BUTTON]` lines. Tap each button and expect `Pressed` followed by `ShortPress` on
release. Hold SELECT, SET or AUX for at least three seconds and expect one `LongPress`
and no `ShortPress` on release. Hold PLUS or MINUS and expect `Repeat` after 500 ms
and every 150 ms thereafter, with no `LongPress` or release action. Hold two buttons
together to check independent timing. Start a fresh simulation with a button held to
check that releasing it produces no event. Durations start from the debounced press.
Serial output is best effort when the transmit buffer is busy.

## Ambient light wiring

Wire the BH1750 module to 3.3 V, common ground, SDA GPIO21 and SCL GPIO22.
Use the module's address strap with the corresponding `BoardConfig::BH1750_ADDRESS`
value. The production adapter uses continuous high-resolution mode 2, a 100 kHz
bus and a 20 ms Wire transaction timeout. The sensor task waits for the maximum
180 ms conversion window and checks the library's readiness before reading.
A missing sensor does not block clock startup.

The Wokwi-only potentiometer and fault switch use GPIO34 and GPIO35, named
`D34` and `D35` on the DevKit v1 diagram. Those
controls are separate from the production I2C wiring. Physical probing,
alternate-address operation and electrical fault recovery still need hardware
validation in Step 32.

## Flash layout

Production and Wokwi use the ESP32 Arduino framework's `min_spiffs.csv` on 4 MiB Flash.
Each OTA app slot is 1,920 KiB, up from 1,280 KiB. LittleFS uses the legacy `spiffs`
partition label. The physical migration requires a new partition table and filesystem image.
[Deployment procedure](DEVELOPMENT.md#migrating-a-physical-device-to-step-241)

| Partition | Offset | Capacity |
| --- | ---: | ---: |
| NVS, including credentials | `0x9000` | 20 KiB |
| OTA data | `0xE000` | 8 KiB |
| `app0` | `0x10000` | 1,920 KiB |
| `app1` | `0x1F0000` | 1,920 KiB |
| LittleFS (`spiffs`) | `0x3D0000` | 128 KiB |
| Core dump | `0x3F0000` | 64 KiB |


## Presence sensor wiring

On production, cross LD2410C TX to ESP32 UART2 RX (GPIO16) and radar RX to
ESP32 UART2 TX (GPIO17), with common ground. The module uses a 5 V supply and
3.3 V UART signalling. The firmware listens at 256000 baud, 8N1. GPIO25 is
reserved for the radar OUT signal. Step 32 covers physical UART communication,
radar performance and electrical validation, including supply and signal levels.

Wokwi uses the upper presence switch on `D18` and the lower radar fault switch
on `D19`. Both switches connect left to ground and right to 3.3 V. The default
positions are right for presence and left for a healthy sensor.

## Indoor temperature wiring

Power the MAX6675 module at 3.3 V with common ground. Connect SCK to GPIO18,
SO to GPIO19 and CS to GPIO27. Connect the K-type thermocouple with the correct
polarity and ensure T? is referenced to module ground as required for open
thermocouple detection. Step 32 covers physical protocol timing, electrical
behaviour, open thermocouple detection and measurement accuracy.
[MAX6675 data sheet](https://www.analog.com/media/en/technical-documentation/data-sheets/max6675.pdf)

Wokwi uses a separate potentiometer on GPIO36 (ADC1 channel 0, DevKit v1 `VP`)
and a fault switch on GPIO27 (`D27`). Left is healthy and right simulates an
open thermocouple. The potentiometer maps raw 0?4095 to 0?50 ?C in 0.25 ?C steps.

## Step 32 network, storage and memory acceptance

### Step 32 commissioning order

Hardware has arrived and assembly is in progress. All stages are pending.
Use the [Step 38.4 software candidate](RELEASE_CANDIDATE.md) and record
board, artifact identities, settings and observations at each stage.

| Stage | Commissioning work and evidence |
| --- | --- |
| A · Electrical | Identify the controller and actual flash capacity. Verify the wiring and pins in this guide, sensor supply voltages, grounds, power distribution and GPIO23 level shifting. Establish safe initial power and brightness limits from the installed hardware before driving the matrix. |
| B · Initial firmware | Follow [Production deployment](DEVELOPMENT.md#production-deployment-and-recovery). Capture serial checkpoints and POST. Verify matrix orientation, mapping, GRBW channel order, buttons and supported restart paths. |
| C · Sensors and display | Calibrate BH1750 and LD2410C in the installed enclosure and check MAX6675 protocol, accuracy and faults. Exercise sensor recovery, manual and automatic brightness, DIMMED/OFF and wake, temperature and Weather presentation, solid and animated RGBW appearance, and scrolling readability. |
| D · Networking and administration | Follow the [Wi-Fi checklist](#wi-fi-provisioning). Include first-run provisioning and notifications, isolation, cancellation, timeout, stored-credential boot, station rollback and mDNS. Verify authenticated REST and web, real interruption during Weather HTTPS, listener recovery, UX-27 uptime, periodic NTP and RT-03 clock accuracy. |
| E · Transmission and persistence | Follow [LED waveform capture](#led-transmission-and-persistence). Record the 7,776-bit GRBW reference, both storage startup states and all specified save workloads with shared timestamps. Keep the confirmed cache-safety hazard and unverified physical replay mechanism distinct. Track the pre-POST stall separately. |
| F · Storage and resources | On disposable storage cover native LittleFS/NVS, backup recovery, interrupted writes, electrical power loss, reset and credential erasure. Use the resource checklist below for RES-01, HTTPS/REST/save overlap, authentication costs, task stacks, sustained operation and recovery. |
| G · Integration and release gate | Repeat supported restarts under representative combined workloads, record sustained physical operation and final evidence, and triage findings against release requirements. Assess OTA only if an approved physical deployment path is available. Defer the final release decision until physical findings are dispositioned. |

### Detailed checks

- On physical hardware, verify cold startup and repeat software restarts
  with and without browser traffic. Confirm each boot proceeds from the
  startup banner through POST and service startup.
  Prioritize LED initialization. The recurrence after Step 34.3 closure
  reached the LED initialization begin checkpoint and stalled before its
  completion or POST. Capture serial output through the retained startup
  checkpoints on repeated software restarts. The exact blocking operation
  and root cause remain unknown. The Step 34.4.1 controlled REST restart
  and Step 34.4.2 physical menu restarts both reached POST in Wokwi. The
  finding is **Not recently reproducible — pending physical hardware
  verification**. All software restarts during the 10 December 2026
  acceptance session completed successfully.
  [Step 32 finding](PROJECT_STATUS.md#step-32-open-software-restart-finding)
- Disconnect and reconnect Wi-Fi and verify the HTTP listener stops and restarts
  exactly once in a REST-capable build. Verify normal NTP and weather recovery.
- Exercise concurrent HTTP clients and measure peak overlap of requests, weather
  HTTPS retrieval and configuration persistence.
- Investigate peak heap utilization (RES-01), including the workload that
  produced the 5,816 B minimum during Step 34.4.2 and the 3,052 B minimum
  during Step 34.4.2.1, and the 3,444 B minimum during Step 34.4.3.1.
- Compare physical cold boots with initialized NVS and LittleFS, fresh-storage
  initialization on disposable storage and software restarts. Record reset reason
  and startup heap. Confirm and measure concurrent location persistence and
  Weather HTTPS, including current free heap, largest allocatable block,
  cumulative per-region minimum, allocation failures and recovery. Use this
  evidence before deciding whether to implement OperationScheduler.
- Confirm periodic NTP synchronization and drift correction on physical
  hardware (RT-03). Wokwi showed recurring clock drift during Step 34.4.2.1.
- Run long enough to assess heap stability and fragmentation. Record free
  internal byte-addressable heap, per-region low-water-mark sum, largest free
  block and task stack headroom. For RES-01, compare display task stack
  headroom during representative appearance and navigation activity with
  the post-restart Wokwi observations of 1,152 B in Step 37.5 and 1,396 B in
  Step 37.3.
- Verify native LittleFS and NVS on disposable physical hardware, including
  backup and reset recovery, interrupted writes, and credential clearing.
- Re-measure HTTP task stack and heap headroom once authentication and
  mutation endpoints are integrated.

### LED transmission and persistence

Transmission corruption remains open after the Step 37.4.1 Wokwi diagnosis.
Track the historical pre-POST LED initialization restart stall separately.

- Capture a normal Production GPIO23 reference with known GRBW pixel values.
  Expect 7,776 bits per complete frame (243 pixels × 32 bits). Record pulse
  widths, latch intervals, frame lengths and decoded channel order.
- Capture startup with initialized NVS and LittleFS. On disposable storage,
  capture fresh startup through provisioning, credential persistence and
  resolved-location persistence.
- Capture a Weather interval change and a foreground colour change as separate
  saves. Include manual brightness adjustment through deferred save completion.
- With brightness and presence held steady, repeat a Weather interval save
  with static red, active static black, identical-colour animation and
  continuously changing animation. Compare against no-save captures. Use
  settled presence OFF as an additional transmission-free control after its
  initial black clear. Decode active-black frames even if the display stays black.
- Use a shared time reference for GPIO23, visible corruption and precise
  persistence start and completion markers. Check for overlength frames,
  repeated RMT symbols and invalid pulse pairs before, during and after each
  save. Record any timestamp uncertainty.
- Measure actual rendered FPS, LED transmission frequency, rendering
  duration and runtime heap and task stack headroom for representative
  static and animated workloads. Use the same timebase for frame
  submissions and persistence markers when comparing overlap.

Keep two corrective design options open pending physical evidence. An
application-level option is to finish LED transmission before flash work and
defer further submissions until persistence completes. A driver-level option
is to verify a cache-safe refill path, including ISR dependencies and data
placement. Evaluate timing, memory and display continuity before selecting an
option.

### Wi-Fi provisioning

- Verify Production Basic with its matching Production LittleFS image.
  Check the portal on disposable storage with empty Wi-Fi NVS. After
  joining a station network, verify the authenticated web application,
  REST and mDNS on the assigned address. Check that the existing
  credential record survives a firmware-only update.

- On disposable storage, verify automatic entry with empty NVS and explicit
  entry with stored credentials from Settings → System → Wi-Fi Setup.
  Confirm that choosing No or leaving the confirmation cancels activation.
  Verify that the confirming SET gesture cannot cancel the new session,
  and a separate SET short press cancels it.
- Verify the matrix presents the SoftAP SSID with matching case, password,
  portal address, cancellation instructions, verification, failure and success.
  Verify presence and inactivity cannot blank setup and that brightness,
  power limiting and normal display navigation resume after teardown.
- Verify WPA2 association, a fresh temporary password per session, captive
  discovery and direct portal access. Confirm LAN clients cannot use the portal
  and AP clients cannot use normal administration routes.
- Scan and rescan, check RSSI and security labels, and enter a hidden SSID.
  Verify invalid credentials, retry, and rejection of concurrent submissions.
  Check that a successfully verified candidate is saved, its IP is displayed
  before teardown, and normal operation resumes without restarting.
- Verify cancel and ten-minute inactivity with and without stored credentials.
  Check that cancellation and failed verification preserve the previous NVS
  record. Verify physical credential erasure and return to provisioning after
  factory reset.
- Measure free heap, minimum heap, largest free block and task stack headroom
  before provisioning, during scanning and candidate verification, and after
  SoftAP, DNS, HTTP and scan resources are released.
- On a REST-enabled physical test build, verify authenticated station
  scan and switching, including new credentials for the same SSID,
  rejected authentication and conflicts, acknowledgement before
  disconnect, failure and persistence rollback, and success without
  SoftAP or reboot. Confirm the matrix address and mDNS discovery after
  reconnect or network change. Measure resources before, during and after.
- Verify the physical station-change notification lifecycle (UX-34).
  Confirm that interruption stays pending, a verified success clears
  after five seconds, and failure or unresolved reconnect guidance
  remains until dismissed or superseded.
