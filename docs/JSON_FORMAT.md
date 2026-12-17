# ReFined Zoom — JSON Format Reference

Profile files are individual JSON documents stored in
`Data\F4SE\Plugins\refined_zoom\<name>.json`. The global settings file is
`Data\F4SE\Plugins\refined_zoom.json`.

## Profile file

### Required fields

| Field | Type | Description |
|---|---|---|
| `zoomStep` | number | Multiplier change per wheel notch; must be finite and > 0 |
| `minZoomRatio` | number | Lower zoom bound; must be finite and > 0 |
| `maxZoomRatio` | number | Upper zoom bound; must be finite and >= `minZoomRatio` |
| `offsetX`, `offsetY`, `offsetZ` | number | Camera offsets; must be finite |
| `yaw`, `pitch`, `roll` | number | Rotation in degrees in the player root frame (camera-aligned while aiming); pitch/yaw/roll drive the root frame's X/Z/Y axes respectively; finite, -180 to 180 |
| `absoluteOffset` | bool | `true`: offsets are absolute positions in the weapon's sighted camera space; `false`: offsets are added to the weapon's own camera offset |

### Optional fields

Missing optional fields fall back to the defaults below.

| Field | Type | Default | Description |
|---|---|---|---|
| `staticOptics` | bool | `true` | Fine Zoom-style model FOV compensation while scoped |
| `absoluteZoomLimits` | bool | `false` | `true`: limits are direct multipliers; `false`: limits are ratios of the weapon's original multiplier |
| `seeThroughScopes` | bool | `true` | `true`: no interference with See Through Scopes; `false`: the plugin requests subgraph resets to prevent the scope model switch |
| `rememberZoomLevel` | bool | `false` | Remember the profile's last adjusted zoom across aiming and profile switches |
| `powerArmorOnly` | bool | `false` | Only match while wearing power armor |
| `layer` | integer | `0` | Matching layer; lower layers win |
| `priority` | integer | `0` | Within a layer, higher priority wins |
| `weaponRules` | array | `[]` | Weapon rules; empty means the profile matches any weapon |

### Weapon rules

Each entry in `weaponRules` is an object:

| Field | Type | Description |
|---|---|---|
| `weapon` | object | The weapon the rule applies to; an empty/invalid weapon matches any weapon |
| `attachments` | array | Attachments the equipped weapon must have (all required) |
| `keywords` | array | Keyword editor IDs the weapon must have (all required; keywords from the weapon record and installed OMODs count together) |

Weapon and attachment forms are objects with:

| Field | Type | Description |
|---|---|---|
| `plugin` | string | Plugin name (case-insensitive) |
| `localId` | string | Local form ID as a **hexadecimal string**, e.g. `"0x001234"`. Decimal IDs are not accepted |

Example:

```json
{
  "zoomStep": 0.5,
  "minZoomRatio": 1.0,
  "maxZoomRatio": 4.0,
  "offsetX": 0.0,
  "offsetY": 0.0,
  "offsetZ": -10.0,
  "yaw": 0.0,
  "pitch": 0.0,
  "roll": 0.0,
  "absoluteOffset": true,
  "staticOptics": true,
  "absoluteZoomLimits": false,
  "seeThroughScopes": true,
  "rememberZoomLevel": false,
  "powerArmorOnly": false,
  "layer": 0,
  "priority": 0,
  "weaponRules": [
    {
      "weapon": { "plugin": "MyWeaponMod.esp", "localId": "0x001234" },
      "attachments": [
        { "plugin": "MyWeaponMod.esp", "localId": "0x005678" }
      ],
      "keywords": ["mAimLongEye"]
    }
  ]
}
```

## Validation and error handling

- A profile file that fails to parse or fails validation is **skipped** with a
  log message; the remaining profiles continue to work.
- Profile names become file names, so they are restricted to letters, digits,
  spaces, and common punctuation (`- _ ( ) [ ] { } . , ! # % & ' + ; = @ ^ ~ $`),
  up to 64 characters, with no leading/trailing spaces or trailing dot.

## Global settings file

`Data\F4SE\Plugins\refined_zoom.json` stores the global debug logging flag and
the rotation bone:

```json
{
  "debugLogging": false,
  "rotationBone": "Chest"
}
```

`debugLogging` is toggled by **Debug logging** in the framework's Settings
section and applies immediately. `rotationBone` names the skeleton bone the
viewmodel rotation helper is inserted above; it is set by the **Rotation bone**
input in the Settings section or by **Insert Chest Helper + Apply** in the Node
Debugger, and it applies after a save reload or restart because an existing
helper node persists in the scene tree. The key is required: a file missing
`rotationBone` fails the whole read, leaving settings unchanged (the mod
stays inactive) until the file is regenerated.