# Drive mode and colour world

How the head unit (EntryEvo 002.176.001) turns the driving mode into colours, worked out from its firmware, so apps can follow the car. Addresses refer to `opt/hmi/bin/HmiMain3D` and `opt/app/usr/hmi/data/ro/hmiplugins/libhmiremoting.so` of that firmware.

## What an app can read

Apps get two Car Data Service properties. Both carry the **raw bus value**, unchanged (`CCdsPropertyDrivingMode::onStatus`, `CCdsPropertyDrivingMode35up::onStatus`):

| Property | Source | Not valid |
| --- | --- | --- |
| `driving.mode` | `CPxyVehicle::CVehicleDynamic::statusVehicleDynamicMode`, 4 bit | 15 |
| `driving.mode35up` | `CPxyVehicle::CFESVehicleDynamicSwitchHMI::statusActualVehicleMode`, 6 bit | 63 |

A car sends one of them; the other stays at its "not valid" value.

The colour-world setting (MINI: Go-Kart, Lounge, or follow the mode) comes from `CPxyVehicle::CColorSwitch2::statusUIColorScheme`. It is **not** a CDS property, so an app cannot read it.

## Bus value to internal mode

The HMI maps both values to its own `EFESMode`. The tables are copied from the code:

| Bus value | `driving.mode` → EFESMode | `driving.mode35up` → EFESMode |
| --- | --- | --- |
| 1 | 10 | 1 |
| 2 | 5 | 2 |
| 3 | 4 | 3 |
| 4 | 1 | 4 |
| 5 | 2 | 5 |
| 6 | 11 | 12 |
| 7 | 6 | 6 |
| 8 | 7 | 7 |
| 9 | – | 8 |
| 10 | – | 9 |

- `driving.mode`: `CDevCarFESRueko::onVehicleDynamic`, 8-byte table at `0x3ac00e5`.
- `driving.mode35up`: `CDevCarFES35::onFESVehicleDynamicSwitchHMIStatus`, 10-byte table at `0x3abf4a5`.
- Values outside these ranges become 0, meaning no mode.

## Internal mode to colour group

These groupings are read directly from the code:

| EFESMode | BMW group (`VARIANTREG_FES_MODE`) | MINI colour world (`VARIANTREG_DRIVING_MODE`, setting "follow mode") |
| --- | --- | --- |
| 1, 2 | Sport | gokart |
| 3 | Sport | lounge |
| 4, 5, 9 | Comfort | lounge |
| 6, 7, 8 | EcoPro | lounge |
| 11 | – | gokart |
| 0, 10, 12, 13 | unchanged | lounge |

- The BMW group comes from `CCarFesModeService::onFESModeChanged`, which uses bit masks `0xe` for Sport, `0x230` for Comfort and `0x1c0` for EcoPro.
- The MINI colour world comes from `CCarDisplaysFarbweltActivity::onFESModeChanged`, which uses bit mask `0x806` for gokart.
- When the MINI setting is fixed, `applyColorScheme` uses gokart for scheme 1, follows the mode for scheme 2 and uses lounge otherwise.

**Mode names (inferred).** The firmware has no name table for the modes. These names come from the groups above, from the coding parameters each mode is checked against (`isModeCoded`), and from the order of the old bus values:

| EFESMode | Likely name |
| --- | --- |
| 1 | Sport (MINI: Sport) |
| 2 | Sport+ |
| 3 | Sport Individual |
| 4 | Comfort (MINI: Mid) |
| 5 | Comfort+ |
| 6 | EcoPro (MINI: Green) |
| 7 | EcoPro+ |
| 8 | EcoPro Individual |
| 9 | Adaptive |
| 10, 11, 12 | Special states without a colour group, likely traction or DSC off |

## Colours

**MINI** (`mini/id6l/widget/CID_colorregistry.pbc`; each entry is a name and 4 bytes RGBA):

| Role | Lounge (`CID_MINI_GLOBAL_*`) | Go-Kart (`CID_MINI_GOKART_*`) |
| --- | --- | --- |
| Accent (`MAIN_CURSOR`) | `#73F7FF` | `#CC0511` |
| Controller ring | `#78DDE9` | `#E30613` |
| Second accent | `#FFD400` | `#E30613` |
| Background shadow | `#00243B` | `#040607` |
| Popup surface | `#487581` | `#192226` |
| Split screen | `#23C0D2` | `#D22323` |

**BMW, BMW i and M** do not change the whole interface with the mode. The mode colours only highlight the 3D car (`common/widgetasset/vehicles/common/vehicle_EA_EF/widget.pbw`, float RGB):

| Mode | Colour |
| --- | --- |
| Comfort | `#8C8C8C` |
| Comfort+ | `#B2B2B2` |
| EcoPro | `#0073FF` |
| EcoPro+ | `#0033FF` |
| Sport | `#E54414` |
| Sport+ | `#FF0000` |

The BMW interface itself also uses `Sport_Active #FF4B00`, `Eco_Active #287EC1` and `Comfort_Active #97B6BF` (`common/widget/colorregistry.pbc`).

## For an app

1. Subscribe to both properties and take the one that is valid.
2. Map the value to EFESMode with the table above.
3. On a MINI, use Go-Kart for modes 1, 2 and 11 and Lounge otherwise. The car's colour-world setting cannot be read, so offer it in the app as "follow the mode", "always Go-Kart" or "always Lounge".
4. On a BMW, keep the interface colours and tint only mode indicators with the group colour.
5. Log the raw values once on the car to confirm the inferred mode names.
