[简体中文](README.md) · **English**

# passport-td

## Fetal Movement Tracker

By [lydanne](https://github.com/lydanne) · [Application source](https://github.com/Lydanne/passport-td/tree/main)

An offline fetal movement tracker for the FoloToy AI Passport, using its 240×320 display and three function buttons. Each short press of OK on the home screen records a movement with a timestamp to the second. The device stores records in its own flash and can send a backup directly to a phone or computer through a temporary hotspot.

![Fetal Movement Tracker screens for the home page, today's analysis, seven-day trend, hourly distribution and entry details](docs/assets/fetal-movement-preview.png)

_The recordings and reference counts in the preview are examples._

### Recording and statistics

1. When the home screen asks you to set the time, hold Up to [sync from a phone](#sync-time-from-a-phone) or press OK to set it manually. Use Up and Down to select a date or time field and press OK to edit it. Adjust with Up and Down, then press OK to confirm. Select Save Time and press OK at the start of the minute. You can still view existing records.
2. Press OK on the home screen to record a movement. Today's count updates, and a confirmation appears beside the latest timestamp. The speaker plays a short tone if sound is on. Recording protection is on by default, so Home shows how many seconds remain before you can record again. Pressing OK during that countdown leaves the count as it was and plays two short descending notes if sound is on. Home also shows yesterday's count and the count for the past 60 minutes.
3. Press Down from home for today's analysis. It shows today's total count, 24-hour distribution, peak hour, and first and last timestamps. Press OK to see today's entries. Use Up and Down to select an entry, hold either key to move by a page, and press OK to edit the selection. The device needs a set clock to identify today's date.
4. Press Up from home for the seven-day trend. It shows counts per day, the total, the average across seven calendar days, and the number of days with records. Press Up to select the previous date or Down to select the next date. Hold either key to move by seven days. The chart highlights the selected date. Press OK to see its hourly distribution.
5. In the hourly distribution, use Up and Down to jump between dates with records. If peak hours tie, the chart shows the earliest one. Press OK for the entries on the displayed date. On a subpage, hold OK for about 0.5 seconds and release it to go back one page. Keep holding it for 1.5 seconds to go directly home.
6. Hold OK on home to open the options menu with its first item, Undo Latest Entry, selected. Press OK to see the entry's timestamp, then press OK again to confirm. Hold OK for about 0.5 seconds and release it to cancel and return to the menu. The menu also offers clock calibration, data management, experimental fetal heart monitoring, and Settings.

The details page numbers entries starting at `#1` for each date. The newest entry appears first, and numbers continue in descending order across pages. Automatic entries show the acoustic BPM estimate in the center. Movement totals use manual entries, including earlier records without a source marker and button entries. The past-60-minute count can cross midnight. Clock adjustments affect subsequent entries. Supported dates range from 2020 through 2099.

Open an entry to select Change Time or Delete Record. You can edit the date and time to the second. If you change the date, the entry appears under that date. The delete confirmation shows the entry number and timestamp. Confirm to remove that entry.

While editing the clock, hold OK for about 0.5 seconds and release it to discard the current field's edit. Use the same gesture from the list to leave clock setup. Hold OK for 1.5 seconds to return home.

### Fetal heart monitoring (experimental)

Select Fetal Heart Monitoring (Experimental) above Settings in the options menu. The guide asks you to hold the microphone side of the device snugly against the abdomen in a quiet room. Press OK to enter, then set the device clock and select Start Monitoring. The 60-minute countdown starts after the microphone warms up. Capture starts at the highest input gain. It steps down when clipping persists and steps back up when the signal stays quiet. By default it analyzes the latest four seconds of audio twice per second to update the candidate BPM, using measured intervals between successive beats when possible. When a short gap is bounded by measured beats with matching timing on both sides, the device can infer one missed beat for the BPM estimate. The diagnostics show how many beats were inferred in the current estimate. After a loss of rhythm, the device waits for a stable signal before confirming another estimate. Two non-overlapping segments with clear paired sounds and a matching rhythm can establish stability. Other signals require three consistent segments. Only stable intervals count toward the minute, and stable single sounds can also contribute to a BPM estimate. A countdown ticks down from 60:00 on the right of the monitoring status. Each record requires 60 seconds of captured audio and at least 60 seconds on the device clock since capture began or the previous record. Audio that completes early waits for the device clock before saving. It counts overlapping beat intervals once and calculates BPM from the time those reliable intervals cover. The default minimum is 10 seconds of reliable beat coverage. Below the configured threshold, the minute is marked Invalid and BPM appears as `--`. Suspected movements are still identified using low-frequency changes and a nearby stable rhythm. The heart rate entry for that minute carries a single suspected movement marker. If an event is still being checked at the boundary, the device waits before saving and assigns the mark to the minute when the event began. The regular confirmation tone plays when an entry with a BPM is saved, and the analysis masks the tone and its short tail. Use 5 V USB-C power for longer experiments.

Monitoring continues while you view the heart rate trend or waveform and while the screen is off. Hold OK to leave fetal heart monitoring. The confirmation screen defaults to Continue Monitoring, which returns to the open monitoring page. Select Clear and Exit and press OK to stop capture and clear heart records, the waveform and pending suspected movements. Records in Entry Details are kept. Pause Monitoring holds the remaining time. An interruption discards any minute that has yet to meet both timing conditions. A new minute starts when capture resumes. At the end of the session, only minutes that satisfy both clocks are saved. Ending a session plays an end tone at the configured volume.

Open Heart Settings on the monitoring page to choose 1, 2, 3, 4, or 5 analyses per second. The default is 2. Use Up and Down to select and adjust a setting, press OK to edit or confirm, then select Save Settings. Changing the rate during a session gathers a fresh four-second analysis window while capture continues. Minimum Reliable Beat Coverage accepts 5–55 seconds and defaults to 10 seconds. Once saved, the new threshold applies to the minute still being captured. Press Up or Down to adjust by one second, or hold either key to adjust by 10 seconds. The minimum BPM for suspected movement is off by default and can be set to 115–190 BPM. Press Up or Down to adjust by 1, or hold either key to adjust by 10. Press Down at the minimum to turn the filter off.

The Heart Rate Trend menu item shows the total number of records. Each page includes up to 12 minutes. A larger dot indicates suspected movement, and invalid minutes leave a gap. Press OK on the trend page to open Fetal Heart Records, with the latest entry first. The Status column shows Measured, Inferred, Estimated, Movement or Invalid. Estimated means stable single sounds contributed to the BPM. Inferred indicates missed beats filled using paired sounds. Movement takes priority when the same minute has suspected movement. Invalid minutes appear only in the fetal heart records and trend. The Signal Waveform menu item counts completed analyses since boot, including those without a BPM estimate. Its chart updates every two seconds and shows the last eight seconds of heart-sound strength and low-frequency changes. Pausing keeps the final waveform available. Hold OK to return from the waveform page, which stays visible while open.

Suspected movements appear in Fetal Heart Records and Heart Rate Trend by default. After pausing or stopping, select Save Automatic Movements on the monitoring page. Press OK to preview the candidates and press it again to add them to Entry Details with their original times. Hold OK to go back and keep the candidates for a later review.

Confirming Clear Records in Heart Settings clears the heart records, signal waveform, pending movements and analysis count. Monitoring continues while the confirmation is open. All existing Entry Details are preserved. The next heart record starts at `#1`. Clearing resumes at startup after a power loss. Backups preserve heart record status, movement confirmations and which estimates appear only in Entry Details.

A single microphone can also pick up the mother's heartbeat, body motion and clothing noise. Both estimates are for experimentation only. If your baby's movements slow down, stop, or change from their usual pattern, contact your maternity care team immediately. [NHS guidance on fetal movements](https://www.nhs.uk/pregnancy/keeping-well/your-babys-movements/)

### Settings

Hold OK on the home screen to open the options menu, then select Settings. **Use Up and Down to select an item. Press OK to enter editing, adjust with Up and Down, then press OK again to confirm and return to the list.** Press OK on Save Settings or Clear Records to run that action.

| Item | Editing or action |
| --- | --- |
| Theme | Up and Down switch between Light pink and Dark with an immediate preview. The default is Light pink. |
| Recording tone | Up raises and Down lowers volume in 10-percentage-point steps from mute to 100%. The default is 70%. This setting controls both saved and blocked recording sounds. |
| Display brightness | Up raises and Down lowers brightness in 5-percentage-point steps from 20% to 100%. The default is 65%. Changes preview immediately. |
| Recording protection | Up and Down switch between 1 minute and Off. The default is 1 minute. Select Off to save consecutive entries. |
| Hourly reference | Sets the reference count for each clock hour in the hourly distribution. Off by default. |
| Daily reference | Sets the reference count for the daily total. Off by default. |
| Save Settings | Saves your edits and returns to the options menu with a confirmation message. |
| Clear Records | Opens a confirmation screen showing how many entries will be deleted. If there are no entries, the device shows a message. |

Saved settings stay on the device across power cycles. While editing an item, hold OK for about 0.5 seconds and release it to discard that item's edit and return to the list. From the list, the same gesture discards unsaved edits and returns to the options menu. Hold OK for 1.5 seconds to discard unsaved edits and go directly home.

The clear confirmation screen starts on Cancel. Press OK on Cancel to return to Settings. To delete all manual and automatic records, press Down to select Confirm Clear, then press OK. Deletion is permanent. If the device loses power while clearing records, it resumes when it starts up again.

![Options menu, settings list, daily reference editor, and clear records confirmation screen](docs/assets/fetal-movement-settings.png)

### Hourly and daily reference lines

In Settings, select Hourly Reference or Daily Reference and press OK to edit. Press Up or Down to adjust by 1, or hold either key to adjust by 10. Enter a count from 1 to 999, or set it to 0 to hide that guide. Press OK to confirm, then select Save Settings.

Today's analysis and historical hourly distributions show the hourly reference as a green line across the hourly chart. A green marker below the daily total shows the daily reference. The seven-day trend draws a green line at the daily reference across its bars. The current settings apply to both today's and historical dates.

The lines compare the counts logged on the device. NHS guidance gives no fixed number of movements per day. If movement decreases, stops, or changes from its usual pattern, contact your maternity care team immediately. [NHS guidance on fetal movements](https://www.nhs.uk/pregnancy/keeping-well/your-babys-movements/)

### Reference for the rest of today

Today's analysis uses thin gray dashed columns for the current hour and the remaining hours through 23:00. At 14:35, the reference starts with the full hour from 14:00 to 15:00. The device calculates each hour's mean locally over the preceding 14 days and shows it when at least three dates have entries in that hour. Press Up or Down to select an hour with a reference value and read its time and count in the legend.

### Power saving and wake

- Wi-Fi starts when the device needs the time at startup, you retry phone sync, or you open Data Management. The time-only hotspot closes after syncing or after 60 seconds. The Data Management hotspot stays open until you exit. Hold OK for about 0.5 seconds and release it to close the hotspot and go back. Hold it for 1.5 seconds to close the hotspot and go home.
- After about 20 seconds of inactivity the backlight dims. After about 45 seconds the display turns off. The app pauses screen refresh and battery polling while the clock keeps running. The battery icon and percentage appear in the upper-right corner of every screen. The indicator shows `--` while the reading is unavailable and updates when a valid reading comes in.
- Press any right-side function button to return to the previous screen. The wake press only turns the display on. Once the screen is on, press OK again to record a movement.
- The left button controls hardware power. Hold it for about half a second to turn the device on or about two seconds to turn it off. [Hardware specifications](docs/hardware-design/specifications.md)

### Sync time from a phone

When you turn the device back on with the hardware power button, it opens a password-free time sync hotspot. It uses the same network name each time and shows it on the device screen.

1. Join the hotspot in your phone's Wi-Fi settings the first time and leave auto-join enabled if available. Your phone decides when to reconnect and open the sign-in page.
2. Opening the sign-in page automatically sends the phone's current local date and time. The device closes the hotspot and returns to the home screen after syncing. If the page does not open, stay connected and visit `http://192.168.4.1` in your browser.
3. If the hotspot times out, hold Up on the home screen to retry. You can also press OK to set the time manually.

### Data Management

1. Hold OK on the home screen to open the options menu, select Data Management, and press OK to start the hotspot. Join the network shown on the device. One device can connect at a time.
2. Connect a phone or computer to the hotspot and use the sign-in page, or visit `http://192.168.4.1` in a browser. If your phone reports that the hotspot has no Internet access, choose to stay connected. This page also syncs the time if the Passport needs it.
3. Use the webpage to view entries, change an individual timestamp, or confirm deletion. Use Download Backup to export a `.tdbak` file.
4. To import, select a `.tdbak` file and preview the import. Review the number of new entries on the webpage and confirm or cancel. You can keep using the same page. Hold OK on the device to exit and turn off its hotspot.

Older `.tdbak` files retain their original entry sources. Import matches by timestamp, BPM and the suspected movement flag. It keeps the larger occurrence count and the local confirmation state of matching entries. Reimporting the same backup leaves the count unchanged. The device reports when the combined total would exceed 4,096 entries. Files transfer directly through the device hotspot. Keep downloaded backups in a private location.

### Local records

Manual and automatic entries share the 4,096-entry capacity. When full, a new manual entry replaces the oldest entry. Heart monitoring can reuse the oldest slot when it contains an invalid minute or a pending suspected movement. If the oldest entry appears in Entry Details, the device shows Insufficient Space and stops monitoring. The device reads existing timestamps as Manual and writes the optional marker for automatic entries. On upgrade it imports the previous experimental entries when space is available. A saved entry survives power-off and battery depletion. Confirm the clock again after a complete power loss. Records live in a dedicated, unencrypted `movement` NVS partition (320 KiB starting at `0x7b0000`). A full-chip erase clears them.

### Build and flash

The target is a FoloToy AI Passport with an ESP32-C3 and 8 MB of flash. Install and activate ESP-IDF 5.5.3, then build from the main branch. [ESP-IDF setup guide](docs/development/engineering/environment-setup.md)

GitHub Releases provides the complete firmware and version notes. [Download firmware](https://github.com/Lydanne/passport-td/releases/latest)

```sh
git clone https://github.com/Lydanne/passport-td.git
cd passport-td
./tools/validate.sh
```

- **First installation or a complete refresh.** Write the verified merged `build/FoloToy-AI-Passport-full.bin` to `0x0`. The write range can overwrite the previous firmware's default NVS settings.
- **Upgrade while keeping existing records.** Check that the installed bootloader and partition layout are compatible. Use the offset shown in the same build's `flash_args` to write only `FoloToy-AI-Passport.bin` at `0x10000`. Records and settings reside in the `movement` data partition at `0x7b0000`. [Flashing and stored data](docs/development/engineering/firmware-layout.md#flashing-and-stored-data)
- **Downgrade to firmware that predates Invalid heart records.** Make a backup in Data Management, then clear monitoring records in Heart Settings. This keeps entries already listed in Entry Details.

### Device checks

Check the Chinese labels and charts. With recording protection off, add three entries and undo one. Listen for one tone after each successful save and silence when undoing an entry. Turn the device off and back on. History should show two more entries for that date than before the test. Set the clock again and wait about 45 seconds for the screen to turn off. The first OK press should only wake the display. The next should add an entry and play a tone. Use a current meter to compare power draw with the display on, dimmed and off.

Press Down from home for today's analysis. Press OK to check the entries and totals for today, then hold OK for about 0.5 seconds and release it to return to today's analysis. From home, press Up and choose an older date with records in the seven-day trend. Press OK twice to see its hourly distribution and entries. Verify that the selection stays on the same date when going back one page at a time. Keep holding OK from the details page for 1.5 seconds and check that it takes you directly home. With enough history, check the dashed references for the current and remaining hours. Press Up or Down and check that the legend follows the selection.

In Settings, choose an item with Up and Down. Press OK to enter editing, adjust the item with Up and Down, and check the live theme and brightness previews. Press OK again to return to the list. Test holding OK to cancel an edit, saving, and recovery after reboot. With recording protection on, save an entry on home and press OK again. Check for the protection message and the blocked tone, and verify that the count stays as it was. Set the volume to mute and check that both tones are silent. Verify you can save again at 60 seconds. Turn protection off and check consecutive saves.

Set and save both reference counts, then check the guides in today's analysis, a historical hourly distribution, and the seven-day trend. Restart to check that both values are saved. Set each to 0 and check that its guide disappears. Check battery icon and percentage alignment across pages in both themes.

Open manual clock setup and check that Up and Down move the selection. Press OK to edit the selected date or time field and adjust it with Up and Down. Check confirmation, holding OK to cancel, and Save Time.

Use test entries to check the clear flow. Choose Cancel first and verify that the entries remain, then confirm deletion. Restart and check that history is empty, the saved settings load, and you can add a new entry.

Open Data Management from the options menu, join the hotspot and download a backup. Delete a test entry on the webpage, then import and confirm the backup to recover it. Verify time edits, duplicate imports and cancellation. Check that the page stays available after transfers and after waiting two minutes. Hold OK on the device to return to the options menu and close the hotspot.

Unplug USB and use the left power button to turn the device off and back on. Verify that the hotspot name stays the same, then test reconnecting, the sign-in page, automatic time sync and hotspot shutdown with a phone. Turn off Wi-Fi on the phone and restart the device again. Verify that the hotspot closes after 60 seconds and that you can retry or set the time manually from the home screen.
