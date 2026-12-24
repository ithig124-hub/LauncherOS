# Notifications over BLE (LauncherOS)

Phone notifications reach LauncherOS over the existing BLE companion link.
No new service or characteristic is used.

- Service: `b7c10001-6a4e-4b1f-9a3e-2f7c8d9e0a10`
- Characteristic: CTRL `b7c10002-6a4e-4b1f-9a3e-2f7c8d9e0a10` (write + notify)
- Format: one UTF-8 line per notification, fields separated by `|`
- Line end: `\n`
- Line: `NOTIF|app|title|text|unix_time`

| Field | Meaning |
| --- | --- |
| `app` | App name, e.g. `Messages` |
| `title` | Notification title |
| `text` | Notification body |
| `unix_time` | Seconds since 1970-01-01 UTC, decimal. `0` = no time shown |

## Other companion commands

- `PING` -> `PONG`
- `BATTERY` -> `BATTERY <0-100>`, or `ERR no_battery` when the PMU cannot be read
- `TIME` -> `TIME <unix_seconds>`, or `ERR no_time` when the clock is not set
- `NOTIF` -> `OK notif` (capability probe used by DualCore Connect 4.6.2)
- `NOTIF|app|title|text|unix_time` -> `OK NOTIF`
- `LS /WATCH/fonts` -> `ITEM <name> <size>` lines, then `ENDLIST <count>`
- `LS /WATCH/faces` -> the same for watch face folders
- `MEDIA <PLAY|PAUSE|NEXT|PREV|STOP>` -> `OK media`, or `ERR media`
- `INFO` -> `INFO {"name":"...","proto":2,"battery":<n|null>,"time":<unix|null>}`

## Rules

- A field must not contain `|` or a newline. One line must be under 380 bytes
  (a CTRL write is at most 511 bytes).
- The watch keeps `app` up to 23 characters, `title` up to 63 and `text` up to
  119. Longer text is cut.
- The watch keeps the newest 10 notifications in RAM, newest first. A new line
  pushes older ones down and drops the oldest at 10. Nothing is saved to the
  SD card or NVS.
- Reply on CTRL notify: `OK NOTIF\n` on success, `ERR notif syntax\n` for a
  missing field, `ERR notif time\n` when the time field is not digits.
- The watch clears its list when the phone disconnects or Bluetooth stops.
- There is no delete command from the phone. On the watch, tap a row to clear
  that one, or tap `Clear all` to clear the list.

## Example

```
NOTIF|Messages|Sam|On my way|1766481000
```

## On the watch

- Swipe down on the clock face to open Notifications.
- The list scrolls. Tap a row to clear it. `Clear all` is at the bottom.
- Swipe right (back gesture) to close. Swipe up or down outside the list, or
  tap `Clock`, also closes it.
- With no phone connected, the screen shows `No notifications`.
