Project TODO

Tasks are ordered by priority (highest first).

1. Daily Reporting & nRF9151 Modem Management Implement a daily reporting mechanism using the nRF9151 modem.
Implement a dedicated module to control the nRF9151 modem.
Handle modem initialization, network registration, and shutdown.
Implement network registration and connection handling, including retries and timeouts.
Collect accumulated device data and prepare a daily report (format and transmission protocol TBD).
Transmit the report to a remote server. The logic should be detached from the modem code so it could be reused
with boards that use different kind of network technologies like WIFI for example.
Verify successful transmission and server acknowledgment before clearing accumulated data.
Preserve accumulated data if transmission fails.
Clear reported data only after successful delivery.
Measure battery voltage and include it in every daily report.
Implement configurable low-battery and critical-battery thresholds.
Investigate whether reporting should be skipped when battery voltage is critically low.
Ensure skipped or failed reports remain pending for future transmission.
Implement a daily reporting scheduler.
Investigate using network-provided time to synchronize the system clock.
Evaluate whether an external RTC or dedicated RTC controller is necessary.
Ensure daily scheduling remains reliable across device resets and power cycles.
Keep the modem powered off during normal operation to minimize power consumption.
Power on the modem only when reporting is required.
Shut down the modem after reporting.
Implement maximum connection/reporting durations to prevent excessive power consumption.
Handle network registration and transmission failures without keeping the modem powered indefinitely.
2. Presence Detection
Implement a presence detection module.
Initially use the LD2410 presence GPIO output.
Keep the implementation hardware-independent so an actual PIR sensor can replace the LD2410 later.
Integrate presence detection with radar power management.
When presence is detected, turn on radar power.
When presence is no longer detected, power down the radar according to an appropriate timeout/logic.
Consider configurable presence timeout and power-off delay.
3. LD245x Configuration Reliability
Improve the LD245x configuration procedure.
Handle cases where entering configuration mode succeeds, but exiting configuration mode fails.
Investigate whether the radar has an automatic configuration-mode timeout.
If no automatic recovery mechanism exists, implement an exit-configuration retry mechanism.
Ensure the radar cannot remain indefinitely in configuration mode due to a communication failure.
4. LD2450 Low-Level Driver Error Handling
Review error handling in the LD2450 low-level driver.
Implement stricter validation of received frames.
Review handling of communication errors, unexpected responses, and timeouts.
Ensure errors are propagated correctly to higher-level modules.
5. Target Management – Association Improvements
Improve target association logic.
Avoid relying exclusively on proximity when matching targets between consecutive radar reports.
Investigate using consecutive reports to calculate target velocity.
Implement position prediction based on estimated velocity.
Use predicted positions to improve target association and tracking stability.
6. Power Management – Improve Power on / off handling
Currently when the radar is powered on or off a delay is used for waiting until it is ready.
This is not a fool proof solution and can be improved with synchronization methods based on async behavior.