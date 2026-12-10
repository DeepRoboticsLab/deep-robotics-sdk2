# DR02 Pro Topic Examples

[Back to the DR02 Pro SDK Guide](../README.md)

All examples are standalone executables. After loading the workspace environment, run an example with:

```bash
source install/setup.bash
ros2 run dr02_pro <example_name> [args]
```

Before controlling the real robot, complete [Real-Robot Deployment and Control](REAL_ROBOT.md), then see [Developer Modes](DEVELOPER_MODE.md) to choose the gamepad or SDK example switching method and select the required development mode. Before simulation validation, check the Simulation Support column and see [Simulation Environment and Operation](SIMULATION.md).

> [!WARNING]
>
> Examples that publish `/JOINTS_CMD` directly must not run with `state_machine` or another `/JOINTS_CMD` publisher.
>
> Upper-body joint-control examples must be run in Upper-Body Development Mode. If they are run in Whole-Body Development Mode, the leg joints may lose support because they do not receive valid control commands, causing the robot to fall.

## 1. Low-Level Examples

| Example | Topic / Interface | Real-Robot Development Mode | Simulation Support | Command | Description |
| --- | --- | --- | --- | --- | --- |
| `joints_example` | `/JOINTS_DATA` | Whole-Body Development Mode / Upper-Body Development Mode | Supported | `ros2 run dr02_pro joints_example` | Prints one complete DR02 Pro joint-state frame and exits. |
| `joints_example` | `/JOINTS_CMD` | Whole-Body Development Mode | Supported | `ros2 run dr02_pro joints_example --confirm` | Moves all 31 joints smoothly to the zero position and holds the command. |
| `arm_joint_example` | `/JOINTS_DATA`, `/JOINTS_CMD` | Upper-Body Development Mode | Supported | `ros2 run dr02_pro arm_joint_example --confirm` | Prints `/JOINTS_DATA` receive latency and moves the waist and both arms from their current positions to zero. |
| `arm_action_example` | `/JOINTS_CMD` | Upper-Body Development Mode | Supported | `ros2 run dr02_pro arm_action_example <action_id> --confirm` | Publishes `/JOINTS_CMD` directly to control the waist and upper-body joints; modify the joint trajectories in the example to define custom actions. |

Preset upper-body action IDs:

| ID | Name |
| --- | --- |
| `0` | `greeting` |
| `1` | `kiss` |
| `2` | `handshake` |
| `3` | `salute` |
| `4` | `salute2` |

### 1.1 Joint Interfaces

For joint message fields, units, array order, controllable ranges, and zero-position definition, see [Joint Control Interface](JOINT_CONTROL.md).

## 2. High-Level Examples

| Example | Topic / Interface | Real-Robot Development Mode | Simulation Support | Command | Description |
| --- | --- | --- | --- | --- | --- |
| `motion_info_example` | `/MOTION_INFO` | High-Level Development Mode | Not supported | `ros2 run dr02_pro motion_info_example [--once]` | Shows the motion state selected through `/MOTION_STATE` and the current gait. |
| `motion_state_example` | `/MOTION_STATE` | High-Level Development Mode | Not supported | `ros2 run dr02_pro motion_state_example <motion_state_value>` | Publishes a motion-state transition command. The initial state is `Idle`, and the normal transition sequence is `Idle -> SuspendedStand -> RLControl`; switch to `JointDamping` in a dangerous condition. |
| `gait_example` | `/GAIT` | High-Level Development Mode | Not supported | `ros2 run dr02_pro gait_example <gait_value>` | Use only after the robot enters `RLControl`; publishes a gait transition command. |
| `action_example` | `/ACTION_COMMAND` | High-Level Development Mode | Not supported | `ros2 run dr02_pro action_example <action_id> --confirm` | Executes a robot built-in action. Use only after the robot enters `RLControl`. |
| `action_status_example` | `/ACTION_STATUS` | High-Level Development Mode | Not supported | `ros2 run dr02_pro action_status_example` | Shows the ID, execution stage, and error code of the current action. |
| `steer_example` | `/STEER` | High-Level Development Mode / Upper-Body Development Mode | Not supported | `ros2 run dr02_pro steer_example` | Use only when the robot is in the `RLControl` state or Upper-Body Development Mode. Keyboard velocity control uses a fixed conservative normalized value of `0.6`; `W/S` moves forward/backward, `A/D` moves left/right, and `Q/E` turns. Releasing a key stops the command; Ctrl+C exits. |
| `steer_example` | `/REAL_STEER` | High-Level Development Mode / Upper-Body Development Mode | Not supported | `ros2 run dr02_pro steer_example --real` | Use only when the robot is in the `RLControl` state or Upper-Body Development Mode. Publishes a rotation command with `yaw=0.4` for 3 seconds by default; modify `x`, `y`, and `yaw` in the example source as needed. |
| `neck_steer_example` | `/NECK_STEER` | High-Level Development Mode | Not supported | `ros2 run dr02_pro neck_steer_example <yaw> <pitch>` | Use only in High-Level Development Mode to publish high-level neck commands; in low-level development modes (Upper-Body or Whole-Body), control neck joints through `/JOINTS_CMD` instead. |

> [!WARNING]
>
> - Before switching a real robot to `RLControl`, lower it and confirm that both feet are firmly in contact with the ground. The safety suspension may remain attached, but it must not hold the robot off the ground. Switching while suspended may cause sudden motion or loss of stability, resulting in injury or equipment damage.
> - `action_example`, `gait_example`, `steer_example`, and `neck_steer_example` generate robot motion or action commands. Confirm that the motion area is safe before running them.
> - `/STEER` values `x`, `y`, and `yaw` are normalized ratios in `[-1.0, 1.0]`, not physical velocities. The example uses a fixed value of `0.6`; actual speed depends on the robot state, gait, and control policy.
> - `/NECK_STEER` values `yaw` and `pitch` are normalized ratios in `[-1.0, 1.0]`, not physical radians; actual angle ranges follow the robot-side configuration. `/NECK_STEER` does not take effect when the neck is mechanically locked, during preset actions, or in Upper-Body / Whole-Body Development Mode.
> - Hold a key to generate a continuous command; the command returns to zero approximately `320 ms` after release. The robot may adjust its posture or lean. Test only one direction at a time in a clear area. This example is intended for Topic verification, not performance or maximum-speed testing.
> - Successfully publishing a command does not mean execution is complete. Use `motion_info_example` to confirm the motion state and `action_status_example` to check built-in action execution results.

### 2.1 `motion_state_example` Parameters

| Value | Name | Description |
| --- | --- | --- |
| `0x0` | `Idle` | Zero torque; idle state. |
| `0x2` | `JointDamping` | Joint-damping soft emergency-stop state. |
| `0x11` | `RLControl` | RL control state. |
| `0x20006` | `SuspendedStand` | Suspended stand-up is complete; lower the robot and confirm that both feet contact the ground before entering `RLControl`. |

### 2.2 `gait_example` Parameters

| Value | Name | Description |
| --- | --- | --- |
| `0x21001` | `HumanWALKAMP` | Humanoid walking. |
| `0x21006` | `HumanWALKTERRAIN` | Complex-terrain walking. |

### 2.3 `action_example` Parameters

| ID | Name | Description |
| --- | --- | --- |
| `30` | `arm_wave_small` | Small wave. |
| `31` | `arm_heart` | Heart gesture. |
| `32` | `arm_clap` | Clap. |
| `33` | `arm_salute` | Salute. |
| `34` | `waist_patrol` | Waist patrol. |
| `35` | `neck_patrol` | Look left and right. |
| `36` | `neck_shake` | Shake the head. |
| `37` | `neck_nod` | Nod the head. |

### 2.4 `action_status_example` Output

| Execution Stage | Meaning |
| --- | --- |
| `IDLE(0)` | Idle. |
| `PLAYING(1)` | Running. |
| `ERROR(2)` | Failed. |
| `DONE(3)` | Completed; this does not mean the robot has returned to the default gait. |

| Error Code | Meaning |
| --- | --- |
| `OK(0)` | No error. |
| `BUSY(1)` | Another action is running. |
| `INVALID_COMMAND(2)` | Invalid or unsupported command. |
| `OUTPUT_FAILURE(3)` | Execution, communication, or feedback failure, or execution timeout. |
| `UNSUPPORTED_MODE(4)` | The current motion state or gait is unsupported. |
| `IMU_NOT_READY(5)` | IMU data is unavailable or has timed out. |
| `FEEDBACK_NOT_READY(6)` | Required action feedback is unavailable or has timed out. |

### 2.5 `neck_steer_example` Parameters

| Parameter | Range | Default Mapping | Description |
| --- | --- | --- | --- |
| `yaw` | `[-1.0, 1.0]` | `±1.0` maps to `±45°` | Positive turns left, negative turns right. |
| `pitch` | `[-1.0, 1.0]` | `±1.0` maps to `±20°` | Positive looks down, negative looks up. |

The robot smoothly holds the latest target posture; publish `0 0` to recenter.

## 3. Monitoring Examples

| Example | Topic / Interface | Real-Robot Development Mode | Simulation Support | Command | Description |
| --- | --- | --- | --- | --- | --- |
| `battery_state_example` | `/BATTERY_DATA` | Any | Not supported | `ros2 run dr02_pro battery_state_example` | Prints battery level, voltage, current, and protection state. |
| `fault_snapshot_example` | `/fault_aggregator` | Any | Not supported | `ros2 run dr02_pro fault_snapshot_example` | Subscribes to `drdds/msg/FaultEventArray` and prints the current-fault snapshot. |

### 3.1 Current Fault Snapshot

`/fault_aggregator` uses fault-state-change triggers and periodic reporting. It immediately publishes the current active-fault snapshot when a fault is detected, also publishes when other fault states change, and continues publishing snapshots periodically. Repeated snapshots with the same content do not mean that the faults occurred again; an empty `active_faults` array means that no faults are currently active.

The example displays only the information needed to identify and assess a fault:

| Output | Description |
| --- | --- |
| Time | Local time when the fault occurred or was last updated; omitted when invalid. |
| Severity | Highest severity reported for the fault. |
| Fault code | Product-defined fault identifier; applications should use this value for matching. |
| Fault name | Human-readable fault description. |

Severity increases from `DEBUG(0)`, `INFO(1)`, `NOTICE(2)`, `WARN(3)`, `ERROR(4)`, `CRITICAL(5)`, and `ALERT(6)` to `EMERG(7)`. Product-specific protection and recovery behavior depends on the fault. The example skips unchanged periodic snapshots to avoid duplicate output; other message fields are reserved for internal diagnostics and are not displayed.

## 4. Peripheral Examples

| Example | Topic / Interface | Real-Robot Development Mode | Simulation Support | Command | Description |
| --- | --- | --- | --- | --- | --- |
| `imu_example` | `/IMU_DATA_HEAD`, `/IMU_DATA_BASE` | Any | Not supported | `ros2 run dr02_pro imu_example` | Subscribes to `sensor_msgs/msg/Imu` and prints head and base IMU quaternions, angular velocity, and linear acceleration. |
| `gamepad_key_example` | `/GAMEPAD_KEY` | Any | Not supported | `ros2 run dr02_pro gamepad_key_example` | Prints gamepad key events. |

## 5. Audio Examples

Audio examples play WAV files that already exist in the robot-side audio directory. Copy a file to `/var/opt/robot/data/audio/`, then publish the file name through `/AUDIO/PLAY_FILE` to start playback.

```bash
scp test.wav user@10.21.33.103:/var/opt/robot/data/audio/
ros2 run dr02_pro audio_play_example test.wav
```

| Example | Topic / Interface | Real-Robot Development Mode | Simulation Support | Command | Description |
| --- | --- | --- | --- | --- | --- |
| `audio_play_example` | `/AUDIO/PLAY_FILE` | Any | Not supported | `ros2 run dr02_pro audio_play_example test.wav` | Publishes a remote file name to start playback. |
| `audio_volume_example` | `/AUDIO/VOLUME_CMD` | Any | Not supported | `ros2 run dr02_pro audio_volume_example <0-100>` | Publishes the target volume percentage. |
