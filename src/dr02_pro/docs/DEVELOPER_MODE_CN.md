# DR02 Pro 开发者模式

[返回 DR02 Pro SDK 使用指南](../README_CN.md)

本文档说明 DR02 Pro 开发者模式的用途、控制层级，以及通过手柄或 SDK 示例切换模式的方法。开发者模式仅用于实机控制。

<a id="developer-mode"></a>

## 1. 模式说明

开发者模式用于向 SDK 开放机器人的运动控制权限，分为高层和底层两个控制层级：

- **高层开发模式**：进入开发者模式后的默认模式，开放高层运动控制接口。
- **底层开发模式**：在高层开发模式下，可按需切入**上肢开发模式**或**全身开发模式**直接控制关节。

| Mode | 名称 | 控制层级 | 控制方式 | 适用示例 |
| --- | --- | --- | --- | --- |
| 0 | 高层开发 | High-Level | 使用 `/MOTION_STATE`、`/GAIT`、`/STEER` 等高层接口，关节由内部策略控制 | [高层示例](EXAMPLES_CN.md#2-高层示例) |
| 1 | 上肢开发 | Low-Level | SDK 通过 `/JOINTS_CMD` 控制腰部和双臂，腿部可通过手柄或 `/STEER` 下发移动指令 | [低层示例](EXAMPLES_CN.md#1-低层示例) |
| 2 | 全身开发 | Low-Level | SDK 通过 `/JOINTS_CMD` 直接控制全身关节 | [状态机](STATE_MACHINE_CN.md)、[低层示例](EXAMPLES_CN.md#1-低层示例) |

### 1.1 模式切换要求

| 模式 | 进入条件 | 返回高层 | 退出开发者模式 |
| --- | --- | --- | --- |
| 高层开发 | 进入开发者模式后的默认模式 | — | 停止 SDK 控制程序并确认机器人停稳后，直接切换至其他使用模式 |
| 上肢开发 | 在高层开发模式下，运动状态为 `RLControl` | 平滑返回高层开发模式（保持 `RLControl`） | 先返回高层开发模式，确认停稳后切换至其他使用模式 |
| 全身开发 | 在高层开发模式下，运动状态为 `Idle` | 运动状态经 `JointDamping` 过渡到 `Idle` 后返回高层开发模式 | 先返回高层开发模式，待回到 `Idle` 后切换至其他使用模式 |

> [!WARNING]
>
> - 进入阻尼（`JointDamping`）可能使机器人失去主动支撑，从全身开发模式返回高层或主动触发阻尼前，请提前做好防倒保护。

> [!NOTE]
>
> - 上肢开发模式和全身开发模式不能直接互相切换；切换前应先停止 SDK 程序并返回高层开发模式。
> - 直接发布 `/JOINTS_CMD` 时，同一时间只允许一个发布者。

<a id="handle-switching"></a>

## 2. 使用手柄切换（方式一）

在手柄设置界面 - 辅助功能 - 开发者模式设置中开启开发者模式。设置完成后，按以下流程切换。

### 2.1 高层开发模式

- **进入**：
  1. 点击手柄主界面左上角模式切换按钮，切换至开发者模式。
  2. 进入后默认处于高层开发模式。
- **退出**：
  1. 在运行 SDK 的终端中退出程序，确认程序及相关控制 Topic 发布已经停止。
  2. 确认机器人已停稳，通过主界面左上角模式切换按钮切换至目标使用模式。

### 2.2 上肢开发模式

- **进入**：
  1. 通过主界面左上角模式切换按钮切换至开发者模式（默认处于高层开发模式）。
  2. 确保机器人处于 `RLControl` 状态（若当前处于 `Idle`，按以下两步起立）：
     - **将机器人吊起，确认双脚离开地面**，点击悬吊起立。
     - **将机器人放下，确认双脚完全接触地面**，点击开始运动（进入 `RLControl`）。
  3. 点击主界面的上肢开发，模式切换完成。
- **返回高层与退出**：
  1. 在运行 SDK 的终端中退出程序，确认程序及相关控制 Topic 发布已经停止。
  2. 点击手柄主界面的退出开发，平滑返回高层开发模式（保持 `RLControl`）。
  3. 如需退出开发者模式，通过主界面左上角模式切换按钮切换至目标使用模式。

### 2.3 全身开发模式

- **进入**：
  1. 通过主界面左上角模式切换按钮切换至开发者模式（默认处于高层开发模式）。
  2. 确认机器人处于空闲状态（`Idle`）。
  3. 点击主界面的全身开发，模式切换完成。
- **返回高层与退出**：
  1. 在运行 SDK 的终端中退出程序，确认程序及相关控制 Topic 发布已经停止。
  2. 提前做好防倒保护，点击手柄主界面的退出开发，返回高层开发模式并等待运动状态经阻尼回到 `Idle`。
  3. 如需退出开发者模式，确认已回到 `Idle` 后，通过主界面左上角模式切换按钮切换至目标使用模式。

<a id="sdk-example-switching"></a>

## 3. 使用 SDK 切换（方式二）

### 3.1 高层开发模式

```bash
# 1. 进入开发者模式（默认处于高层开发模式）
ros2 run dr02_pro developer_mode_example high_level

# 2. 运行高层示例... 结束后先停止控制程序并确认机器人停稳

# 3. 退出开发者模式并切回常规模式（不发送阻尼指令）
ros2 run dr02_pro developer_mode_example exit
```

### 3.2 上肢开发模式

```bash
# 1. 进入开发者模式（默认处于高层开发模式）
ros2 run dr02_pro developer_mode_example high_level

# 2. 确保运动状态处于 RLControl（若当前为 Idle，可通过手柄起立，或按以下两步起立，并可用 motion_info_example 确认状态）
# 2.1 将机器人吊起（确认双脚离地），切换至 SuspendedStand
ros2 run dr02_pro motion_state_example 0x20006
# 2.2 将机器人放下（确认双脚完全着地且姿态稳定），切换至 RLControl
ros2 run dr02_pro motion_state_example 0x11

# 3. 切换至上肢开发模式
ros2 run dr02_pro developer_mode_example upper_body

# 4. 停止上肢控制程序后，返回高层开发模式（平滑回到 RLControl）
ros2 run dr02_pro developer_mode_example high_level

# 5. 如需退出开发者模式，切回常规模式
ros2 run dr02_pro developer_mode_example exit
```

### 3.3 全身开发模式

```bash
# 1. 进入开发者模式（默认处于高层开发模式）
ros2 run dr02_pro developer_mode_example high_level

# 2. 确认机器人处于 Idle 后，切换至全身开发模式
ros2 run dr02_pro developer_mode_example whole_body

# 3. 停止全身控制程序并做好防倒保护，返回高层（按提示输入 yes 确认，运动状态经 JointDamping 回到 Idle）
ros2 run dr02_pro developer_mode_example high_level

# 4. 确认已回到 Idle（可用 motion_info_example 确认），按需退出开发者模式
ros2 run dr02_pro developer_mode_example exit
```

## 4. 服务接口

### 4.1 `/DEVELOPER_MODE`

`/DEVELOPER_MODE` 用于开启或退出开发者模式，以及在高层与底层开发模式之间切换。

| 项目 | 内容 |
| --- | --- |
| 服务名称 | `/DEVELOPER_MODE` |
| 服务类型 | `drdds/srv/StdSrvString` |
| 请求字段 | `command`，JSON 字符串 |
| 响应字段 | `result`，`success` 表示成功，其他值表示未完成或被拒绝 |

`command` 字符串使用以下 JSON 格式：

| Action | 请求示例 | 作用 |
| --- | --- | --- |
| `enable` | `{"Action":"enable"}` | 开启开发者模式，成功后为 `Enabled=true, Mode=0` |
| `set_mode` | `{"Action":"set_mode","Mode":1,"Frequency":500}` | 切换开发模式；Mode 1 和 Mode 2 的 `Frequency` 范围为 `1` 到 `500`（省略默认 `500`），Mode 0 忽略该字段 |
| `disable` | `{"Action":"disable"}` | 在 Mode 0 下退出开发者模式并切换至常规模式，不发送阻尼指令 |

`set_mode` 的 `Mode` 值如下：

| `Mode` | SDK 名称 | 开发模式 |
| --- | --- | --- |
| `0` | `HighLevel` | 高层开发模式 |
| `1` | `UpperBody` | 上肢开发模式 |
| `2` | `WholeBody` | 全身开发模式 |

常见 `result` 响应值：

| `result` | 含义 |
| --- | --- |
| `success` | 请求已被接受并执行 |
| `enable_developer_first` | 尚未开启开发者模式，需先执行 `enable` |
| `exit_current_mode_first` | 当前处于上肢或全身开发模式，需先通过 `set_mode (Mode=0)` 返回高层 |
| `wait_rl_control` | 切入上肢开发模式要求当前运动状态为 `RLControl` |
| `wait_idle` | 切入全身开发模式要求当前运动状态为 `Idle` |
| `operation_not_allowed` | 当前系统状态不允许操作（例如未唤醒、低功耗模式，或在底层开发模式运行期间修改频率） |
| `invalid_request` | 请求 JSON 格式、字段或参数范围无效 |
| `busy` | 另一个模式切换操作正在执行 |
| `motion_service_failed` | 下发到运动控制服务失败 |

### 4.2 `/DEVELOPER_MODE_STATUS`

`/DEVELOPER_MODE_STATUS` 用于确认当前状态，类型为 `std_msgs/msg/String`，`data` 字段是 JSON 字符串。例如：

```json
{"Enabled":true,"Mode":2,"Frequency":500}
```

`Enabled` 表示开发者模式是否开启，`Mode` 表示当前开发模式，`Frequency` 表示当前关节控制数据频率。高层开发模式不包含 `Frequency` 字段。示例通过该状态判断服务操作是否生效。

## 5. 紧急停止与阻尼退出

### 5.1 紧急停止

发生异常或需要立即停止控制时，应优先按下手柄红色停止按钮。机器人状态恢复稳定后，应确认 SDK 程序和控制 Topic 已停止，再重新切换开发模式。

### 5.2 主动或异常阻尼退出

当机器人姿态异常无法平滑返回 `RLControl`，或需要立即进入阻尼泄力时，请提前做好防倒保护，通过手柄阻尼或 [motion_state_example](EXAMPLES_CN.md#21-motion_state_example-参数) 发布 `JointDamping`：

```bash
# 发送 JointDamping (0x2)；运动状态进入阻尼并回到 Idle 后，系统自动退回高层开发模式
ros2 run dr02_pro motion_state_example 0x2

# 确认已回到 Idle 后，按需退出开发者模式
ros2 run dr02_pro developer_mode_example exit
```
