# Changelog

## [1.4.1] - 2026-12-08

### Changed

- Refactored `developer_mode_example` and Developer Mode documentation for clearer, simpler mode-switching workflows.
- Relaxed Developer Mode entry and exit restrictions: entering Developer Mode and exiting from High-Level or Upper-Body Development Mode no longer require the `Idle` state or forced `JointDamping` (requires matching robot software).
- Added `neck_steer_example` and documentation for high-level neck control via `/NECK_STEER`.

## [1.4.0] - 2026-10-27

### Changed

- Updated the camera guide with wide-angle RGB streaming over RTSP using FFmpeg tools.
- Removed `audio_record_example` and its documentation.
- Updated `action_example` to use `/ACTION_COMMAND` with action IDs 30-37.
- Renamed `action_info_example` to `action_status_example` to report action IDs, execution stages, and error codes from `/ACTION_STATUS`.
- Updated `developer_mode_example` and Developer Mode documentation with complete entry and exit workflows.
- Changed the IMU and `/JOINTS_DATA` subscriptions to Best Effort reliability and Keep Last history with a queue depth of 1.
- Robot software 1.0.1 or later publishes these Topics using Best Effort reliability. Older SDK versions using Reliable subscriptions cannot receive them; use DR02 Pro SDK 1.4.0 or later.

## [1.3.0] - 2026-08-28

### Added

- Added `action_info_example` for viewing the currently executing built-in action.

## [1.2.1] - 2026-08-24

### Changed

- Updated the product README and Topic Examples documentation.
- Added joint-control interface documentation covering message fields, units, array order, controllable ranges, and zero-position definitions.
- Improved state-machine safety-control logging to reduce repeated output.

## [1.2.0] - 2026-08-17

### Added

- Added `developer_mode_example` for entering and exiting High-Level Motion, Whole-Body Joint, and Upper-Body Joint Control Modes.
- Added dedicated English and Chinese Developer Mode documentation for gamepad and SDK-based switching.
- Added `action_example` for executing preset actions.

## [1.1.0] - 2026-08-04

### Added

- Added the `/fault_aggregator` example for monitoring the current active-fault snapshot.
- Added the monitoring example group and `BUILD_DR02_PRO_MONITORING` build option for battery and fault monitoring.

### Changed

- Moved the battery-state example into the monitoring group; its executable name and run command are unchanged.

## [1.0.0] - 2026-07-15

### Added

- First official release of the DR02 Pro ROS 2 SDK.
- Added the DR02 Pro state machine for joint control and RL motion control.
- Added low-level joint-control and high-level motion-control Topic examples.
- Added battery, IMU, gamepad key, and audio Topic examples.
- Added x86, Arm, and simulation build support.
- Added English and Chinese documentation for building, deployment, SDK modes, and examples.
