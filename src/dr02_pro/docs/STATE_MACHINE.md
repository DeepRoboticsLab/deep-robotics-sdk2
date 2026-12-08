# DR02 Pro State Machine

[Back to the DR02 Pro SDK Guide](../README.md)

The DR02 Pro state machine subscribes to `/JOINTS_DATA`, publishes `/JOINTS_CMD`, uses `/STEER` and `/REAL_STEER` commands for AMP control, and executes reference motions through Mimic control.
The depth-image policy additionally subscribes to `/camera1/camera1/depth/image_rect_raw` and also uses `/STEER` and `/REAL_STEER` commands for steering.

## 1. Operation

### 1.1 Real-Robot Control

Before running on the real robot, complete [Real-Robot Deployment](REAL_ROBOT.md) and follow the [Developer Modes](DEVELOPER_MODE.md#handle-switching) procedure to enter Whole-Body Development Mode.

> [!IMPORTANT]
>
> - The current state-machine code supports Whole-Body Development Mode by default.
> - To run in Upper-Body Development Mode, modify the state-machine code according to the required control behavior.
> - Validate the modified code in the simulation environment before deploying it to the real robot.

> [!WARNING]
>
> Do not run another `/JOINTS_CMD` publisher while the state machine is running.

### 1.2 Simulation

The state machine supports operation with the MuJoCo simulation. See [Simulation Environment and Operation](SIMULATION.md) for SDK-side build and runtime instructions.

## 2. Start the State Machine

```bash
source install/setup.bash
ros2 run dr02_pro state_machine
```

CPU affinity is recommended on the AOS host (`10.21.33.103`):

```bash
ros2 run --prefix 'taskset -c 4-7' dr02_pro state_machine
```

`4-7` selects logical CPUs 4, 5, 6, and 7. Change this range as needed.

## 3. State Transitions

```text
Idle -> ZeroPos -> StandUp -> RLControlAMP
                          -> RLControlMimic
                          -> RLControlDepth
RLControlAMP <-> RLControlMimic
RLControlAMP <-> RLControlDepth
```

- `Idle`: holds the initial command and waits for a user request.
- `ZeroPos`: moves the robot to the zero position.
- `StandUp`: interpolates to the policy start pose for about 3 seconds after a policy request from zero position, then enters the requested policy.
- `RLControlAMP`: runs the AMP policy and handles steering commands.
- `RLControlDepth`: runs the depth-image policy, subscribes to the depth-image Topic, and handles steering commands.
- `RLControlMimic`: runs the Mimic policy with reference motion and automatically returns to AMP when the motion finishes.
- `JointDamping`: damping state requested by the user or safety handling.

Manual switches between AMP and Mimic, and between AMP and Depth, are direct and do
not pass through `StandUp`; the code checks steering commands, body posture, and joint
velocity before allowing the switch. If those checks fail, the current policy remains
active. Automatic return after a completed Mimic motion is a separate transition.
See the [README workflow](../README.md#52-deploy-an-amp-policy) for policy preparation and deployment.

## 4. Keyboard Control

- `z`: enter `ZeroPos` from `Idle`
- `c`: request AMP through `StandUp` from `ZeroPos`, or request a direct switch to AMP from Mimic or Depth
- `v`: request Mimic through `StandUp` from `ZeroPos`, or request a direct switch to Mimic from AMP
- `b`: request Depth through `StandUp` from `ZeroPos`, or request a direct switch to Depth from AMP
- `r`: request `JointDamping`
- `w/s`: move forward / backward in AMP or Depth control
- `a/d`: move left / right in AMP or Depth control
- `q/e`: turn left / right in AMP or Depth control

## 5. Gamepad Control

- L1: enter `ZeroPos` from `Idle`
- L2: request AMP through `StandUp` from `ZeroPos`
- CAMERA: request Depth through `StandUp` from `ZeroPos`, or request a direct switch to Depth from AMP
- R1: request Mimic from AMP
- R2: request `JointDamping`
- Left joystick: forward/backward and lateral commands for AMP or Depth
- Right joystick: turning command for AMP or Depth

Real-robot Developer Mode switching and SDK state-machine control are separate
operations. Complete [Developer Mode](DEVELOPER_MODE.md) preparation first, then
use the state-machine controls above.

## 6. View the Latest Policy Input Frame

The depth input used by the Depth policy is not published on a ROS Topic. The latest **16×32**
frame preprocessed by the SDK can be viewed over UDP. Set the UDP debug target according to the
deployment scenario when starting the state machine.

**Simulation: MuJoCo, the SDK, and the viewer run on the same computer, so use the loopback address:**

```bash
ros2 run dr02_pro state_machine --ros-args -p depth_debug_udp_target:=127.0.0.1
```

**Real robot: the SDK runs on the robot and the viewer runs on the local computer, so use the local
computer's actual IP address. For example:**

```bash
ros2 run dr02_pro state_machine --ros-args -p depth_debug_udp_target:=10.21.33.101
```

`10.21.33.101` is only an example. Replace it with the actual receiver IP address, not the robot's
IP address. In this example, the local computer's wired IP address is on the same subnet as the AOS
and NOS hosts, facilitating depth-image viewing over UDP.

When running the Depth policy on the physical robot, keep the Ethernet cable between the local
computer and robot connected to view depth-image debug information, and follow the safety
requirements below.

After starting the state machine, open another terminal on the computer running the viewer, change
to the `deep-robotics-sdk2` directory, and run:

```bash
python ./scripts/depth_udp_viewer.py
```

The viewer listens on UDP port `5005` by default and displays the latest preprocessed depth frame,
not the complete eight-frame history.

## 7. Safety Requirements

> [!WARNING]
>
> - Before running the state machine on the real robot, confirm that the robot has entered Developer Mode and selected Whole-Body Development Mode.
> - Before entering `ZeroPos`, `StandUp`, or policy control, confirm that the robot state and surrounding motion area are safe.
> - Before requesting AMP, Mimic, or the depth-image policy on a real robot (including entry to `StandUp`), lower it and confirm that both feet are firmly in contact with the ground. The safety suspension may remain attached, but it must not hold the robot off the ground. Switching while suspended may cause sudden motion or loss of stability, resulting in injury or equipment damage.
> - When testing the depth-image policy, use a safety suspension rig whenever possible to protect against loss of control. Keep both feet firmly on the ground and do not suspend the robot.
> - Only one `/JOINTS_CMD` publisher may run at a time.
> - Each physical camera may be accessed by only one driver process at a time. Run only one instance of `start_depth_camera.sh` at a time to avoid conflicts between its fixed node and Topic names.
> - If an abnormal condition occurs, use the red stop button on the gamepad to stop control immediately.
