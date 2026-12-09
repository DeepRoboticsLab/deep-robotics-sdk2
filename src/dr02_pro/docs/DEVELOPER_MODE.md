# DR02 Pro Developer Mode

[Back to the DR02 Pro SDK Guide](../README.md)

This document describes the purpose and control layers of DR02 Pro Developer Mode, and how to switch modes using the gamepad or the SDK example. Developer Mode is for real-robot control only.

<a id="developer-mode"></a>

## 1. Mode Overview

Developer Mode grants the SDK access to the robot's motion-control capabilities and is organized into two control layers:

- **High-Level Development Mode**: The default mode after entering Developer Mode, exposing high-level motion-control interfaces.
- **Low-Level Development Mode**: Entered from High-Level Development Mode as needed to directly control joints in **Upper-Body Development Mode** or **Whole-Body Development Mode**.

| Mode | Name | Control Layer | Control Method | Applicable Examples |
| --- | --- | --- | --- | --- |
| 0 | High-Level Development | High-Level | Use `/MOTION_STATE`, `/GAIT`, and `/STEER` for high-level interfaces; joints are controlled by the internal policy | [High-Level Examples](EXAMPLES.md#2-high-level-examples) |
| 1 | Upper-Body Development | Low-Level | The SDK controls the waist and both arms through `/JOINTS_CMD`; the legs can receive movement commands from the gamepad or `/STEER` | [Low-Level Examples](EXAMPLES.md#1-low-level-examples) |
| 2 | Whole-Body Development | Low-Level | The SDK directly controls all joints through `/JOINTS_CMD` | [State Machine](STATE_MACHINE.md), [Low-Level Examples](EXAMPLES.md#1-low-level-examples) |

### 1.1 Mode Switching Requirements

| Mode | Entry Condition | Return to High-Level | Exit Developer Mode |
| --- | --- | --- | --- |
| High-Level Development | Default mode after entering Developer Mode | — | Stop the SDK control program and confirm that the robot has stopped moving, then switch directly to another usage mode |
| Upper-Body Development | In High-Level Development Mode with motion state `RLControl` | Smoothly returns to High-Level Development Mode (staying in `RLControl`) | Return to High-Level Development Mode first, confirm that the robot has stopped moving, then switch to another usage mode |
| Whole-Body Development | In High-Level Development Mode with motion state `Idle` | Motion state transitions through `JointDamping` to `Idle` before returning to High-Level Development Mode | Return to High-Level Development Mode first, wait until it reaches `Idle`, then switch to another usage mode |

> [!WARNING]
>
> - Entering damping (`JointDamping`) may cause the robot to lose active support. Provide fall protection before returning from Whole-Body Development Mode to High-Level or triggering damping.

> [!NOTE]
>
> - Upper-Body Development Mode and Whole-Body Development Mode cannot be switched directly. Stop the SDK program and return to High-Level Development Mode before switching.
> - Only one publisher may publish `/JOINTS_CMD` at a time.

<a id="handle-switching"></a>

## 2. Switching with the Gamepad (Option 1)

Enable Developer Mode in the gamepad settings under Auxiliary Functions - Developer Mode Settings. Then follow the procedures below to switch modes.

### 2.1 High-Level Development Mode

- **Enter**:
  1. Use the mode switch button in the upper-left corner of the gamepad main screen to switch to Developer Mode.
  2. High-Level Development Mode is selected by default.
- **Exit**:
  1. Exit the SDK program in its terminal and confirm that the program and related control Topic publishers have stopped.
  2. Confirm that the robot has stopped moving, then use the mode switch button in the upper-left corner of the main screen to select the target usage mode.

### 2.2 Upper-Body Development Mode

- **Enter**:
  1. Use the mode switch button in the upper-left corner of the main screen to switch to Developer Mode (High-Level Development Mode by default).
  2. Ensure the robot is in `RLControl` (if currently in `Idle`, stand the robot up in two steps):
     - **Lift the robot and confirm that both feet are off the ground**, then select Suspended Stand.
     - **Lower the robot and confirm that both feet are fully in contact with the ground**, then select Start Motion (enters `RLControl`).
  3. Select Upper-Body Development on the main screen; the mode transition is complete.
- **Return to High-Level and Exit**:
  1. Exit the SDK program in its terminal and confirm that the program and related control Topic publishers have stopped.
  2. Select Exit Development on the gamepad main screen to smoothly return to High-Level Development Mode (staying in `RLControl`).
  3. To exit Developer Mode, use the mode switch button in the upper-left corner of the main screen to select the target usage mode.

### 2.3 Whole-Body Development Mode

- **Enter**:
  1. Use the mode switch button in the upper-left corner of the main screen to switch to Developer Mode (High-Level Development Mode by default).
  2. Confirm that the robot is in the idle state (`Idle`).
  3. Select Whole-Body Development on the main screen; the mode transition is complete.
- **Return to High-Level and Exit**:
  1. Exit the SDK program in its terminal and confirm that the program and related control Topic publishers have stopped.
  2. Provide fall protection beforehand, then select Exit Development on the gamepad main screen to return to High-Level Development Mode and wait for the motion state to transition through damping back to `Idle`.
  3. To exit Developer Mode, confirm that the robot has returned to `Idle`, then use the mode switch button in the upper-left corner of the main screen to select the target usage mode.

<a id="sdk-example-switching"></a>

## 3. Switching with the SDK (Option 2)

### 3.1 High-Level Development Mode

```bash
# 1. Enter Developer Mode (High-Level Development Mode by default)
ros2 run dr02_pro developer_mode_example high_level

# 2. Run high-level examples... When done, stop the control program and confirm that the robot has stopped moving

# 3. Exit Developer Mode to Normal Mode (does not send a damping command)
ros2 run dr02_pro developer_mode_example exit
```

### 3.2 Upper-Body Development Mode

```bash
# 1. Enter Developer Mode (High-Level Development Mode by default)
ros2 run dr02_pro developer_mode_example high_level

# 2. Ensure motion state is RLControl (if currently in Idle, stand up via gamepad or run the two steps below; check status with motion_info_example)
# 2.1 Lift the robot (confirm both feet are off the ground) and switch to SuspendedStand
ros2 run dr02_pro motion_state_example 0x20006
# 2.2 Lower the robot (confirm both feet are firmly on the ground and posture is stable) and switch to RLControl
ros2 run dr02_pro motion_state_example 0x11

# 3. Switch to Upper-Body Development Mode
ros2 run dr02_pro developer_mode_example upper_body

# 4. After stopping the upper-body control program, return to High-Level Development Mode (smoothly returns to RLControl)
ros2 run dr02_pro developer_mode_example high_level

# 5. To exit Developer Mode, switch back to Normal Mode
ros2 run dr02_pro developer_mode_example exit
```

### 3.3 Whole-Body Development Mode

```bash
# 1. Enter Developer Mode (High-Level Development Mode by default)
ros2 run dr02_pro developer_mode_example high_level

# 2. Confirm that the robot is in Idle, then switch to Whole-Body Development Mode
ros2 run dr02_pro developer_mode_example whole_body

# 3. Stop the whole-body control program and provide fall protection, then return to High-Level (enter yes when prompted; motion state transitions through JointDamping to Idle)
ros2 run dr02_pro developer_mode_example high_level

# 4. Confirm that the robot has returned to Idle (check with motion_info_example), then exit Developer Mode as needed
ros2 run dr02_pro developer_mode_example exit
```

## 4. Service Interface

### 4.1 `/DEVELOPER_MODE`

`/DEVELOPER_MODE` enables or exits Developer Mode and switches between High-Level and Low-Level Development Modes.

| Item | Content |
| --- | --- |
| Service Name | `/DEVELOPER_MODE` |
| Service Type | `drdds/srv/StdSrvString` |
| Request Field | `command`, a JSON string |
| Response Field | `result`; `success` indicates success, while other values indicate that the operation is incomplete or rejected |

The `command` string uses the following JSON format:

| Action | Request Example | Purpose |
| --- | --- | --- |
| `enable` | `{"Action":"enable"}` | Enable Developer Mode; the resulting state is `Enabled=true, Mode=0` |
| `set_mode` | `{"Action":"set_mode","Mode":1,"Frequency":500}` | Select a development mode; for Modes 1 and 2, `Frequency` ranges from `1` to `500` (defaults to `500` if omitted); Mode 0 ignores this field |
| `disable` | `{"Action":"disable"}` | Exit Developer Mode from Mode 0 to Normal Mode without sending a damping command |

The `Mode` values for `set_mode` are:

| `Mode` | SDK Name | Development Mode |
| --- | --- | --- |
| `0` | `HighLevel` | High-Level Development Mode |
| `1` | `UpperBody` | Upper-Body Development Mode |
| `2` | `WholeBody` | Whole-Body Development Mode |

Common `result` response values:

| `result` | Meaning |
| --- | --- |
| `success` | Request accepted and executed |
| `enable_developer_first` | Developer Mode is not enabled yet; run `enable` first |
| `exit_current_mode_first` | Currently in Upper-Body or Whole-Body Development Mode; return to High-Level with `set_mode (Mode=0)` first |
| `wait_rl_control` | Entering Upper-Body Development Mode requires motion state `RLControl` |
| `wait_idle` | Entering Whole-Body Development Mode requires motion state `Idle` |
| `operation_not_allowed` | Current system state does not allow the operation (e.g., not awake, in low-power mode, or changing frequency while a low-level mode is active) |
| `invalid_request` | Invalid request JSON format, field, or parameter range |
| `busy` | Another mode transition is already in progress |
| `motion_service_failed` | Failed to forward the request to the motion-control service |

### 4.2 `/DEVELOPER_MODE_STATUS`

`/DEVELOPER_MODE_STATUS` confirms the current state. Its type is `std_msgs/msg/String`, and its `data` field is a JSON string. For example:

```json
{"Enabled":true,"Mode":2,"Frequency":500}
```

`Enabled` indicates whether Developer Mode is enabled, `Mode` indicates the current development mode, and `Frequency` indicates the current joint-control data frequency. High-Level Development Mode does not include the `Frequency` field. The example uses this status to determine whether a service operation took effect.

## 5. Emergency Stop and Damping Exit

### 5.1 Emergency Stop

If an abnormal condition occurs or an immediate stop is required, press the red stop button on the gamepad first. After the robot's state has recovered, confirm that the SDK program and control Topic publishers have stopped before switching development modes again.

### 5.2 Manual or Abnormal Damping Exit

If the robot's posture is abnormal and cannot safely return smoothly to `RLControl`, or if immediate damping is required in any development mode, provide fall protection beforehand and trigger damping from the gamepad or publish `JointDamping` using [motion_state_example](EXAMPLES.md#21-motion_state_example-parameters):

```bash
# Send JointDamping (0x2); once the motion state transitions through damping to Idle, the system automatically returns to High-Level Development Mode
ros2 run dr02_pro motion_state_example 0x2

# After confirming the robot is back in Idle, exit Developer Mode as needed
ros2 run dr02_pro developer_mode_example exit
```
