# 十个可以独立运行的练习

[返回首页](../README.md) · [编译依赖](../docs/build.md) · [整合版接线](../docs/wiring.md)

一次只给一块 UNO 烧录一个示例。先断电、移除与本练习无关的接线，按[供电和电平说明](../docs/wiring.md)核对模块，再打开 **9600** 波特的串口监视器。下表只列信号线。

## 先做一个能看懂结果的实验

拿一块 UNO 和一个 4×4 矩阵键盘，按固定方向把排线编号 1 到 8，依次接到 D3 至 D10。按键的作用是把一行和一列接通，第一步只需要确定哪两根线被接通。

1. 烧录 [KeypadMappingTest](KeypadMappingTest/KeypadMappingTest.ino)。每次只按一个键，记下输出的两个线号。
2. 例如本项目按 `1` 时得到 `WIRE 4 <-> WIRE 8`，按 `2` 时得到 `WIRE 3 <-> WIRE 8`。两个键共用 8 号线，所以能推断它们在同一行。
3. 打开 [KeypadReadTest](KeypadReadTest/KeypadReadTest.ino)，找到 `KEY_MAP`。若你的线序不同，按自己记录的线号改表，每对线号小的放前面。烧录后核对 16 个键。
4. 再接 TM1637 并换成 [PasswordLock4Digit](PasswordLock4Digit/PasswordLock4Digit.ino)。CLK 接 D11、DIO 接 D12。按 `*` 开始，输入四位实验 PIN，按 `#` 确认。`C` 进入修改，`D` 取消。成功时看显示反馈，舵机动作只留了接口。

独立密码锁和 RFID 练习都从 EEPROM 地址 0 开始存数据。两者在同一块板上轮换时可能覆盖对方的数据。请使用实验用 PIN 和卡片，串口输出不要直接贴到公开讨论里。

## 再调灯光

| 程序 | 接线 | 预期现象 |
| --- | --- | --- |
| [NeoPixelD5Test](NeoPixelD5Test/NeoPixelD5Test.ino) | 八灯环 DIN 接 D5 | 红、绿、蓝、白、灭依次循环。优先用它核对整合版的数据线 |
| [NeoPixelD10Test](NeoPixelD10Test/NeoPixelD10Test.ino) | DIN 接 D10 | 单测早期 D10 方案，先断开 OLED 的 CS |
| [NeoPixelA1Test](NeoPixelA1Test/NeoPixelA1Test.ino) | DIN 接 A1 | 用模拟编号引脚作数字输出，便于和 D5 方案比较 |
| [LightDigitalLedTest](LightDigitalLedTest/LightDigitalLedTest.ino) | 光敏 DO 接 A0，DIN 接 D10 | 遮住和照亮光敏模块，比较状态与灯光。默认关闭模拟读数 |

## 按需要选做

| 程序 | 接线 | 观察重点 |
| --- | --- | --- |
| [FanModuleTest](FanModuleTest/FanModuleTest.ino) | DHT11 接 D5，风扇驱动 INA / INB 接 D7 / D6，OLED 的 SCK / SDA / RES / DC / CS 接 D3 / D4 / D8 / D9 / D10 | 每两秒采样。温度经过 24、28、32 °C 时切换档位。读数失败时查看串口错误和关扇逻辑 |
| [RFIDDoorAccessTest](RFIDDoorAccessTest/RFIDDoorAccessTest.ino) | RC522 的 SS / SCK / MOSI / MISO 接 D10 / D13 / D11 / D12，RST 用 D9。先核对 3.3 V 供电与电平转换 | `h` 看帮助，`e` 后 15 秒内用测试卡录入，再刷一次看授权结果。此程序不驱动舵机 |
| [SmokeAlarmTest](SmokeAlarmTest/SmokeAlarmTest.ino) | 传感器 AO 接 A0，低电平触发的有源蜂鸣器信号接 D8 | 观察基线漂移。`s` 查看状态，`+`、`-` 调阈值。程序给出的 30 秒等待和初始阈值只供演示，不承担消防报警功能 |

当一个模块能够独立工作，再回到[整合接线差异表](../docs/wiring.md)，按两块主板各自的信号表重新接线。
