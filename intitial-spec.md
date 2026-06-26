The Complete Spec: bt-bridge (v1.0)1. Hardware & Chip TargetsBase Platforms: Bare Raspberry Pi Pico W (RP2040) or Pico 2 W (RP2350).Requirements: Zero external hardware modifiers. Strictly utilizes the onboard CYW43439 wireless chip, the native BOOTSEL button, and the single green user LED.Core Codebase: A single, adaptive framework utilizing the Earle Philhower Pico core (or Arduino Mbed OS) which handles hardware abstraction automatically across both silicon chips.2. Dual USB Topologies (The Boot Modes)                       ┌───────────────────┐
                       │   Power Applied   │
                       └─────────┬─────────┘
                                 │
                     Is BOOTSEL Button Pressed?
                     ├─── Yes ──► Force SIMPLE MODE (Stealth)
                     └─── No  ──► Boot into saved Flash Default
                                       │
                ┌──────────────────────┴──────────────────────┐
                ▼                                             ▼
       [ RICH MODE (Default) ]                       [ SIMPLE MODE ]
   Composite Device Layout:                     Bare Device Layout:
   ├── Endpoint 1: HID Keyboard                 ├── Endpoint 1: HID Keyboard
   ├── Endpoint 2: HID Mouse                    └── Endpoint 2: HID Mouse
   ├── Endpoint 3: CDC Serial (CLI Interface)
   └── Endpoint 4: MSC Mass Storage (Read-Only)
Rich Mode (Default Boot State)The Pico enumerates as a USB Composite Device exposing four distinct interfaces simultaneously. This is the main operational mode where configuration, pairing, and monitoring happen via software.Simple Mode (Stealth Safety State)The Pico suppresses the Serial and Mass Storage descriptors entirely. It enumerates strictly and exclusively as a single, generic USB HID Keyboard and Mouse.Trigger: Initiated either by a saved preference in flash or by holding the physical BOOTSEL button down during insertion.Target: Universal compatibility with finicky legacy hosts, KVM switches, industrial terminal equipment, and computer motherboards at the BIOS/UEFI level.3. Non-Volatile Flash Memory MapThe Pico allocates exactly one internal flash block (4KB) for state retention.┌─────────────────────────────────────────────────────────────┐
│                  PERSISTENT STORAGE STRUCT                  │
├───────────────────┬─────────────────────────────────────────┤
│ Config Byte (1B)  │ Default Boot Mode (0x00=Rich, 0x01=Simp)│
├───────────────────┼─────────────────────────────────────────┤
│ Slot 0 (24B)      │ Active Flag | Device Type | MAC | Key   │
├───────────────────┼─────────────────────────────────────────┤
│ Slot 1 (24B)      │ Active Flag | Device Type | MAC | Key   │
├───────────────────┼─────────────────────────────────────────┤
│ Slot 2 (24B)      │ Active Flag | Device Type | MAC | Key   │
├───────────────────┼─────────────────────────────────────────┤
│ Slot 3 (24B)      │ Active Flag | Device Type | MAC | Key   │
└───────────────────┴─────────────────────────────────────────┘
Dynamic Reconnection: On boot, the Bluetooth stack bypasses open inquiry scanning. It queries this struct and directly initializes targeted connection handshakes only for the MAC addresses stored in active slots.4. The 4-State Rhythm LED LanguageWe drop absolute speed timing for identifiable rhythmic cadences:Scanning / Pairing Mode: Fast, aggressive 50% duty-cycle flash (mimicking retail Bluetooth peripherals).Connecting / Handshake: The "dum-dum" double-pulse rhythm (Flash-Flash... pause... Flash-Flash).Connected & Idle: Solid ON. Constant power supply, clear connection status.Data Activity Transmission: Active Low Inversion Blip (Solid ON $\rightarrow$ instant drop to OFF for 30ms $\rightarrow$ snap back to Solid ON). Provides clear tactile feedback per keystroke or mouse movement.5. Physical Button Logic (BOOTSEL)Short Tap (< 1 second): Wake / ReconnectForces the Pico to actively re-poll the bonded devices listed in flash if the connection dropped. Ignored if a device is actively typing.Medium Hold (3 seconds): Toggle Open Pairing ModeCommands the Pico to temporarily open its Bluetooth pairing window to capture a new device (like a mouse) without severing the connection to an already attached device (like a keyboard).Visual Cue: LED transitions from Solid ON to Fast Flash right at the 3-second mark.Long Hold (10 seconds): Hardware Factory ResetSecurely wipes all device slots and configuration variables out of the persistent flash memory.Visual Cue: At the 10-second mark, the flashing stops, the LED goes dead dark for 1 full second, then fires a rapid strobe pattern.6. Embedded Mass Storage & Companion CLI ScriptThe Pico simulates a tiny, read-only FAT filesystem holding a compact, ultra-efficient script (btb.ps1 for Windows PowerShell, btb.sh for Linux Bash). They communicate with the Pico over the CDC Serial lane using clean, uppercase keyword strings.The Command Setbtb listQueries the controller and prints an organized CLI matrix of your stored peripherals.btb pair [kb | mouse]Remotely triggers the 3-second pairing environment via software, allowing you to pair a second device using your already connected first device.btb remove [slot_number]Wipes a targeted slot index from the device array.btb bootmode [rich | simple]Rewrites the default startup bit in flash memory, permanently committing your preferred boot-up state.btb clearallSoftware equivalent of the 10-second button hold. Purges the flash memory array clean.