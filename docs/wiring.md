# 两块 UNO 的整合接线

[返回首页](../README.md) · [串口指令](serial.md) · [单独测试某个模块](../examples/README.md)

这里按两份整合程序中**启用的配置**列信号。两块板上的 D2 是两个不同的引脚。V3 扩展板方便理线，实际新增的键盘端口来自 PCF8574。独立实验请看各自的接线，不能直接拼成下面的整机。

## 先处理供电与机械行程

- 断电接线，按手里的模块核对额定电压、引脚方向和信号电平。表格列出的是信号分配，未画出电平转换、电源和保护元件。D0、D1 留给 USB 串口。
- 本项目的 RC522 模块用 **3.3 V** 供电。UNO R3 使用 5 V 逻辑。先确认模块是否自带电平转换，没有时请为 SS、SCK、MOSI 以及独立测试用的 RST 等输入配置适合该总线的电平转换。不要把 5 V 直接送入 3.3 V 芯片输入。参考 [UNO Rev3 规格](https://store.arduino.cc/products/arduino-uno-rev3)和 [MFRC522 数据手册第 12、14 节](https://www.nxp.com/docs/en/data-sheet/MFRC522.pdf)。
- 舵机、风扇驱动模块和灯环按各自额定电压与峰值电流选外部电源，信号端与对应 UNO 共地，避免并接不同电源的正极。风扇接驱动模块，不能用 I/O 脚给电机供电。参考 [Arduino 舵机供电](https://docs.arduino.cc/learn/electronics/servo-motors/)和 [Adafruit 灯环供电](https://learn.adafruit.com/adafruit-neopixel-uberguide/powering-neopixels)。
- **首次通电先脱开舵盘与连杆。** 两块板启动时均会发关门脉冲，串口重开也可能触发复位。默认关门 90°、开门 0°，前门还可能读取 EEPROM 中保存的角度。先空载确认方向和行程，再断电装回。两扇门都没有到位开关。

## UNO-A · 前门

[门禁程序](../firmware/UnoDoorAccessIntegrated/UnoDoorAccessIntegrated.ino)使用 PCF8574 读键盘，D2 直接输出舵机控制脉冲。文件里的直连键盘表和 PCA9685 分支默认停用。

| 模块 | UNO-A 信号 | 接线与检查 |
| --- | --- | --- |
| 4×4 键盘 + PCF8574 | A4 SDA、A5 SCL | 键盘线 1 至 8 依次接 P0 至 P7，默认地址 `0x20`。先发 `SCAN_I2C` |
| TM1637 四位数码管 | D4 CLK、D3 DIO | 上电全亮、显示 BOOT、回到横线。用 `TEST_TM1637` 检查应答 |
| RC522 | D10 SS、D11 MOSI、D12 MISO、D13 SCK | 这里模块上的 SDA 表示 SPI 片选。VCC 与 RST 接 3.3 V，IRQ 空置。见上面的电平说明 |
| 舵机 | D2 信号 | 由 UNO-A 控制开、保持和关门 |
| 有源蜂鸣器 | A2 信号 | 本项目使用低电平触发的模块 |
| 识别按钮 | D8 输入 | 高电平触发。若使用裸按键，提供确定的空闲低电平，避免悬空 |

**调试顺序**　先查 `STATUS` 中的 `keypad_backend` 和 `pcf8574`，再发 `TEST_KEYPAD` 按单键，最后看数码管。若 I²C 扫描找到了别的地址，核对芯片型号和地址跳线后再改 `PCF8574_ADDRESS`。TM1637 使用自己的时序，不会出现在 I²C 扫描列表。

## UNO-B · 环境、灯光和车库

[环境程序](../firmware/UnoEnvLightGarageIntegrated/UnoEnvLightGarageIntegrated.ino)使用 SHT31。7 针 OLED 走软件 SPI，温湿度传感器走 I²C，两组 SDA 的含义不同。

| 模块 | UNO-B 信号 | 接线与检查 |
| --- | --- | --- |
| SHT31 | A4 SDA、A5 SCL | 探测 `0x44` 或 `0x45`。用 `SHT_TEST` 看 `ok` 和温湿度 |
| 7 针 SPI OLED | D3 SCK、D4 SDA、D8 RES、D9 DC、D10 CS | 丝印 SDA 是串行数据输入。这里 D10 留给显示屏 |
| 风扇驱动模块 | D7 INA、D6 INB | INA 控方向，INB 接 PWM。上电默认关 |
| 八灯 WS2812 灯环 | **D5 DIN** | 接数据输入端。用 `LED_TEST` 看红、绿、蓝 |
| 四针光敏模块 | A0 DO、A2 AO | 默认 DO 为 LOW 时判亮。自动开关看 DO，暗时 AO 调亮度 |
| 红外接收 | D2 OUT | 读取 NEC 码。`IR_MAP` 看映射，按键时看 `NORM24` |
| 车库舵机 | D11 信号 | 上电归到关门位置，遥控上、下键控制开、关 |

**调试顺序**　先读 `STATUS`，确认 SHT31 的状态，再遮住、放开光敏传感器并分别执行 `LIGHT_CAL`。若 DO 完全不变，先调模块阈值。若 DO 有变化而亮暗相反，检查 `LIGHT_DO_ACTIVE_WHEN_BRIGHT`。灯环自检正常但自动模式不亮时，先看 `light_mode` 和 `led_logic`，再决定是否检查接线。

## 从单测切到整机时逐项核对

| 模块 | 单独测试 | 整合版 |
| --- | --- | --- |
| 键盘 | D3 至 D10 | UNO-A 的 PCF8574 P0 至 P7 |
| 数码管 CLK / DIO | D11 / D12 | UNO-A D4 / D3 |
| RC522 RST | D9 经电平适配 | UNO-A 接 3.3 V，固件不使用复位引脚 |
| 温湿度 | DHT11 接 D5 | UNO-B 的 SHT31 接 A4 / A5 |
| 灯环 | 视实验使用 D10、A1 或 D5 | UNO-B D5 |
| 烟雾报警 | A0 读数，D8 蜂鸣器 | 保留为独立练习，整机引脚表不含此功能 |
