# 不依赖上位机应用的串口调试

[返回首页](../README.md) · [整合接线](wiring.md) · [门禁源码](../firmware/UnoDoorAccessIntegrated/UnoDoorAccessIntegrated.ino) · [环境源码](../firmware/UnoEnvLightGarageIntegrated/UnoEnvLightGarageIntegrated.ino)

两块 UNO 分别通过 USB 提供一条串口。每条串口用 **9600 波特、8N1、ASCII 文本**，一行一条命令，行末发 LF（`\n`）。统一用大写，命令中不要附注释或 JSON。这里按实际固件整理，未假定软件组最终应用的 API 和部署方式。

## 第一次连接只查状态

连接你已确认是 UNO 的端口。打开后可能触发板卡复位，等待启动输出结束再发送 `STATUS`。状态块从完整的身份行开始，到空行结束。下面是按源码截取的**示意片段**，中间省略若干字段。

```text
发送到端口 1    STATUS
收到            UNO_DOOR_ACCESS_STATUS
                door=CLOSED
                system_mode=SAFE
                remote_open=DENIED_IN_SAFE

发送到端口 2    STATUS
收到            ENV_LIGHT_GARAGE_STATUS
                system_mode=HOME voice=ENABLED
                ...
                fan_mode=OFF fan_level=OFF pwm=0
                ...
                garage=CLOSED
```

遇到 `UNO_DOOR_ACCESS_STATUS` 才把端口标成 A，遇到 `ENV_LIGHT_GARAGE_STATUS` 才标成 B。交换 USB 口后仍按身份行判断。状态未知或两端身份相同时先停止动作命令。上位机维持各自的连接，避免串口监视器与桥接程序同时占用同一端口。

**读回包的三个细节**

- A 会回显 `SERIAL_COMMAND=...`。这行只说明收到了文字，后续还要看动作结果。B 的一行可能有多组 `key=value`，例如 `fan_mode` 和 `fan_level` 要分别读。
- B 会周期性发送以 `TEMP=` 开始的环境数据，遥控事件也会自行输出。按行识别类型，不能假定下一个收到的行就是命令结果。
- A 的开门流程会等待舵机动作和约 3.5 秒的保持时间，随后自动关门。期间串口处理可能延迟。超时后先查询状态，避免重复开门或写入设置。`door` 和 `garage` 都表示程序的控制状态，无法证明机构已经到位。

## UNO-A · 前门

启动默认为 `SAFE`。这个模式限制的是普通远程 `OPEN`，键盘、已录入卡片和受信串口的授权指令仍可开门。串口没有独立的身份认证。只在模型上使用，连接测试前检查舵机行程。

| 想检查什么 | 命令或输入 | 观察点 |
| --- | --- | --- |
| 模式 | `MODE_SAFE`、`MODE_HOME` | `ACCESS_SYSTEM_MODE=`。只改变 A |
| 键盘与数码管 | `SCAN_I2C`、`TEST_I2C`、`TEST_KEYPAD`、`TEST_TM1637` | PCF8574 地址、按键线对、D4 / D3 应答。键盘测试约 10 秒 |
| 读卡器 | `TEST_RFID` | 检查读取器信息。刷卡会产生 UID 行，后续可能触发授权 |
| 录测试卡 | `ENROLL_CARD` 后 30 秒内刷卡 | `ENROLL_READY` 后留意 `ENROLL_OK_SLOT=` 或重复、已满、超时提示。会写 EEPROM |
| 本地 PIN | 键盘按 `*`、四位实验 PIN、`#` | 初次默认值见固件 `setDefaultPassword()`。`C` 修改，`D` 取消。变更写入 EEPROM |
| 外部识别 | `TEST_FACE_BUTTON` 或 D8 有效上升沿 | 收到 `FACE_TRIGGER=BUTTON`。接了识别服务时可能引发后续动作 |
| 授权结果 | `ACCESS.GRANT` 或 `ACCESS.DENY` | `ACCESS_GRANTED source=` 或 `ACCESS_DENIED source=`。前者会真实驱动舵机 |
| 普通远程控制 | `OPEN`、`CLOSE` | 在 SAFE 下 `OPEN` 返回 `REMOTE_OPEN_DENIED mode=SAFE` 开头的行。在 HOME 下会执行开关门周期 |

**一个按钮只处理一次。** 同一次触发会连续发出 `FACE_TRIGGER_BUTTON` 和 `FACE_TRIGGER=BUTTON`。新程序只订阅后一行即可。按钮本身不执行开门。做纯串口演示时，先关闭外部识别服务，按按钮看到事件后手动发 `ACCESS.DENY`，检查拒绝反馈。

> 调试输出包含键盘按键和卡片 UID。只用测试数据，分享日志前移除这些行。`LIST_CARDS` 会列出已登记的卡，`CLEAR_CARDS` 会清空卡表。日常联调无需执行这两条命令。

## UNO-B · 环境、灯光和车库

启动默认为 `HOME`，风扇关闭、灯光自动、车库关闭。B 的模式与 A 独立。

| 模块 | 命令 | 如何判断 |
| --- | --- | --- |
| 温湿度 | `SHT_TEST` | 看 `SHT31_TEST` 里的 `ok`、`err`、`temp_c`、`humidity` |
| 风扇 | `FAN_OFF`、`FAN_LOW`、`FAN_MED`、`FAN_HIGH`、`FAN_AUTO` | `FAN_MODE=` 表示选定模式，`STATUS` 里的 `fan_level` 和 `pwm` 表示实际输出 |
| 光敏与灯环 | `LIGHT_CAL`、`LED_TEST`、`LIGHT_AUTO`、`LIGHT_ON`、`LIGHT_OFF` | 分别观察 `LIGHT_SENSOR`、自检颜色、`LIGHT_MODE=` |
| 车库 | `GARAGE_OPEN`、`GARAGE_CLOSE` | `GARAGE_SERVO angle=` 反映目标角度 |
| 遥控器 | `IR_MAP`、`IR_SCAN` | 查键码表和扫描提示，实际按键后读 `NORM24`、`BUTTON`、`ACTION` |
| 复位场景 | `SCENE_RESET` | 关闭车库和风扇，灯光回到自动。返回 `SCENE_RESET_DONE` |
| 模式 | `MODE_SAFE`、`MODE_HOME` | `SYSTEM_MODE=`。进入 SAFE 会执行场景复位，限制带语音前缀的指令，普通串口和红外仍可控制 |

**风扇不转时怎样判断原因？** 先查 `fan_mode`。上电时是 `OFF`，温度再高也不会自动启动。切到 `FAN_AUTO` 后，SHT31 需要连续两次成功采样。稳定后低于 24 °C 仍然关闭，24 至不足 28 °C 为低档，28 至不足 32 °C 为中档，32 °C 起为高档。最后核对 `pwm` 是否分别为 0、110、175、255。

**换遥控器时**，先让机构脱开。当前 `IR_REMOTE_ACTIONS_ENABLED` 默认为 `true`，`IR_SCAN` 只打印说明，按键仍可能触发动作。需要只观察时可把该常量改为 `false` 并重新烧录，记录键码后更新 `MANUAL_IR_MAP`。原映射中 `1 / 2 / 3` 控灯，`4–8` 控风扇，方向上 / 下控制车库，`9` 复位，`* / #` 切换 B 的 HOME / SAFE。

## 以后接自己的应用

先完成两路 `STATUS` 识别与只读展示，再分别接入灯光、风扇和门禁。跨板场景需要应用分别发送命令并核对两板回包。断线重连后重新识别板卡、读取当前状态，不自动重放动作。若应用内部用 JSON，把它留在应用内部，两块 UNO 都只接收文本行。
