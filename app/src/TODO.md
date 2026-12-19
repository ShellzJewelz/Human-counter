Project TODO

Tasks are ordered by priority (highest first).

1. Presence Detection
Implement a presence detection module.
Initially use the LD2410 presence GPIO output.
Keep the implementation hardware-independent so an actual PIR sensor can replace the LD2410 later.
Integrate presence detection with radar power management.
When presence is detected, turn on radar power.
When presence is no longer detected, power down the radar according to an appropriate timeout/logic.
Consider configurable presence timeout and power-off delay.
2. LD245x Configuration Reliability
Improve the LD245x configuration procedure.
Handle cases where entering configuration mode succeeds, but exiting configuration mode fails.
Investigate whether the radar has an automatic configuration-mode timeout.
If no automatic recovery mechanism exists, implement an exit-configuration retry mechanism.
Ensure the radar cannot remain indefinitely in configuration mode due to a communication failure.
3. LD2450 Low-Level Driver Error Handling
Review error handling in the LD2450 low-level driver.
Implement stricter validation of received frames.
Review handling of communication errors, unexpected responses, and timeouts.
Ensure errors are propagated correctly to higher-level modules.
4. Target Management – Association Improvements
Improve target association logic.
Avoid relying exclusively on proximity when matching targets between consecutive radar reports.
Investigate using consecutive reports to calculate target velocity.
Implement position prediction based on estimated velocity.
Use predicted positions to improve target association and tracking stability.
5. Power Management – Improve Power on / off handling
Currently when the radar is powered on or off a delay is used for waiting until it is ready.
This is not a fool proof solution and can be improved with synchronization methods based on async behavior.