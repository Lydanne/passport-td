[简体中文](README.md) · **English**

# passport-td

## Fetal Movement Tracker

By [lydanne](https://github.com/lydanne) · [Application source](https://github.com/Lydanne/passport-td/tree/feature/fetal-movement)

An offline fetal movement tracker for the FoloToy AI Passport, using its 240×320 display and three function buttons. Each short press of OK on the home screen records a movement with a timestamp to the second. The device stores records in its own flash and works offline.

![Fetal Movement Tracker screens for recording, trends, history, clock setup and undo](docs/assets/fetal-movement-preview.png)

_The preview uses sample data._

### Recording and statistics

1. After power-on, press OK to set local time. Use Up and Down to adjust a field and OK to advance. Compare the time with a clock and confirm at the start of the displayed minute. Confirm the clock after each power-on. Existing records remain available.
2. Press OK on the home screen to record a movement. The save confirmation means the record was written. Home shows counts for today, yesterday and the past 60 minutes, plus the timestamp of the latest entry. Multiple records can share a timestamp.
3. Press Up from home for the seven-day trend. It shows counts per day, the total, the average across seven calendar days and the number of days with records. Up moves back and Down moves forward by seven days. Press OK for the hourly view.
4. The hourly view shows a 24-hour distribution, the busiest hour and the first and last timestamps for the selected date. If peak hours tie, it shows the earliest one. Up and Down jump between dates with records. OK returns to the seven-day trend.
5. Press Down from home to open history. Up and Down move between dates with records. Press OK for the selected day's entries and use Up and Down to page through them. Entries appear in reverse order of entry.
6. Hold OK on home to open the options menu and adjust the clock or undo the latest entry. The undo screen shows its timestamp. Press OK to confirm or hold OK to cancel. Holding OK also takes you back from statistics or history.

The past-60-minute count can cross midnight. Clock adjustments affect subsequent entries. Supported dates range from 2020 through 2099.

### Power saving and wake

- After about 20 seconds of inactivity the backlight dims. After about 45 seconds the display turns off. The app pauses screen refresh and battery polling while the clock keeps running.
- Press any right-side function button to return to the previous screen. The wake press only turns the display on. Once the screen is on, press OK again to record a movement.
- The left button controls hardware power. Hold it for about half a second to turn the device on or about two seconds to turn it off. [Hardware specifications](docs/hardware-design/specifications.md)

### Local records

The device keeps up to 4,096 entries. When full, each new entry replaces the earliest one still stored. A saved entry survives power-off and battery depletion. Confirm the clock again after a complete power loss. Records live in a dedicated, unencrypted `movement` NVS partition (320 KiB starting at `0x7b0000`). A full-chip erase clears them.

### Build and flash

The target is a FoloToy AI Passport with an ESP32-C3 and 8 MB of flash. Install and activate ESP-IDF 5.5.3, then build from the application branch. [ESP-IDF setup guide](docs/development/engineering/environment-setup.md)

```sh
git clone --branch feature/fetal-movement https://github.com/Lydanne/passport-td.git
cd passport-td
./tools/validate.sh
```

- **First installation or a complete refresh.** Write the verified merged `build/FoloToy-AI-Passport-full.bin` to `0x0`. The write range can overwrite the previous firmware's default NVS settings.
- **Upgrade while keeping existing records.** When the partition layout is compatible, use the verified segment offsets in `flash_args` from the same build to write the bootloader, partition table and application while preserving the data partitions. [Flashing and stored data](docs/development/engineering/firmware-layout.md#flashing-and-stored-data)

### Device checks

Check the Chinese labels and charts. Set the clock and note the day's current count. Add three entries and undo one, then turn the device off and back on. History should show two more entries for that date than before the test. Set the clock again and wait about 45 seconds for the screen to turn off. The first OK press should wake the display and the next should add an entry. Use a current meter to compare power draw with the display on, dimmed and off.
