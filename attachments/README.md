# 课程附件与实验索引

[返回项目首页](../README.md) · [打开五页课程手册 PDF](course-handbook.pdf) · [十个独立练习](../examples/README.md) · [双板接线](../docs/wiring.md)

第一次拿到套件，先打印手册的第 1、2 页。先清点物料，再根据图片辨认模块。要复现本项目，请从下表找到对应的程序，读清源文件开头的信号分配再接线。

## 2026 年课程手册

| 页码 | 内容 | 资料来源与用途 |
| --- | --- | --- |
| 1 | 50 项套件清点表 | 按元器件清单保留编号和数量，增加领取、归还勾选栏 |
| 2 | 27 张模块图 | 来自电子元器件模块图，按图片顺序编号。请用实物丝印复核型号 |
| 3 | 智能家居设计任务 | 合并两份同正文的任务书和模型示意图，区分基础功能与扩展 |
| 4 | 协作与交付 | 根据两版 Design & Build 总任务介绍整理，列出分工、联调和展示材料 |
| 5 | 硬件实训 | 根据课程介绍整理一周实验流程、接线记录和汇报重点 |

这些是往届资料。课程任务可能调整，尤其是板卡数量、验收范围、进度和提交方式。仓库里能找到哪些实现，见[版本与验证记录](../docs/verification.md)。

## 2024 年教学实验索引

保留教学包的 35 个实验编号。下表的“图”列提供全部 18 张原分辨率接线示意图。“—”表示接线图目录中没有对应的独立图片。右栏链接到本项目相关练习，部分实验用到的硬件和程序不同。

> **先核对板型和供电。** 教学图中能看到 Sensor Shield V5、LCD1602 等器材。双板固件使用 PCF8574 键盘扩展、TM1637 和七针 SPI OLED。旧图中的电源排针、舵机取电和 RC522 信号电平不能照搬。先看[供电与电平说明](../docs/wiring.md)。

### 输入与执行器

| 编号 | 教学实验 | 图 | 本项目可对照的内容 |
| --- | --- | --- | --- |
| 01 | 点亮第一盏灯 | — | 先用 IDE 自带 Blink 检查端口和烧录 |
| 02 | 触摸按键 | [按键](wiring/02-touch.png) | 观察数字信号的高低变化 |
| 03 | 触摸门铃 | [门铃](wiring/03-doorbell.png) | UNO-A 的 D8 用来请求外部识别 |
| 04 | 红外热释电 | [人体感应](wiring/04-pir.png) | 门禁主程序默认关闭 PIR |
| 05 | 人体感应灯 | — | 本项目采用光敏触发 |
| 06 | 红外避障 | — | 区分避障模块和遥控接收头 |
| 07 | 舵机开关门 | [舵机](wiring/07-servo.png) | 先脱开连杆，再确认两端角度 |
| 08 | 自动车库门 | — | [UNO-B](../firmware/UnoEnvLightGarageIntegrated/UnoEnvLightGarageIntegrated.ino) 用遥控或串口控制 |
| 09 | 红绿灯 | — | [八灯环颜色自检](../examples/NeoPixelD5Test/NeoPixelD5Test.ino) |
| 10 | 雨滴传感器 | [雨滴](wiring/10-rain.png) | 识别感应板与接口板 |
| 11 | 智能雨控窗户 | — | 可作扩展，当前整合版未接窗户 |

### 环境、显示与控制

| 编号 | 教学实验 | 图 | 本项目可对照的内容 |
| --- | --- | --- | --- |
| 12 | 数码管 | — | [四位显示与密码输入](../examples/PasswordLock4Digit/PasswordLock4Digit.ino) |
| 13 | 光强传感器 | [光敏输入](wiring/13-light.png) | [光控练习](../examples/LightDigitalLedTest/LightDigitalLedTest.ino) 默认读 DO |
| 14 | 光强检测显示 | [光敏与数码管](wiring/14-light-display.png) | 整合版用 OLED，光敏 AO 在 A2 |
| 15 | 烟雾报警 | [传感器与蜂鸣器](wiring/15-smoke.png) | [独立读数和阈值练习](../examples/SmokeAlarmTest/SmokeAlarmTest.ino) |
| 16 | 风扇 | [风扇驱动](wiring/16-fan.png) | [温控风扇](../examples/FanModuleTest/FanModuleTest.ino) 的 INA、INB 分别接 D7、D6 |
| 17 | 液晶显示 | [LCD1602](wiring/17-lcd1602.png) | 项目七针 SPI OLED 接口不同 |
| 18 | 空气温湿度 | — | 独立风扇练习用 DHT11，双板版本用 SHT31 |
| 19 | 空气检测系统 | — | 观察温湿度和风扇档位的关系 |
| 20 | 红外遥控 | — | 在 [UNO-B 串口说明](../docs/serial.md)中查找 `IR_MAP` |

### 身份识别和综合实验

| 编号 | 教学实验 | 图 | 本项目可对照的内容 |
| --- | --- | --- | --- |
| 21 | 录入指纹 | [指纹模块](wiring/21-fingerprint.png) | 当前没有指纹模块驱动 |
| 22 | 指纹门禁 | [指纹与舵机](wiring/22-fingerprint-door.png) | 对比外部识别和本地舵机的分工 |
| 23 | 矩阵键盘 | [键盘](wiring/23-keypad.png) | [先测线序](../examples/KeypadMappingTest/KeypadMappingTest.ino)，再[核对键值](../examples/KeypadReadTest/KeypadReadTest.ino) |
| 24 | 智能密码门禁 | [键盘与舵机](wiring/24-pin-door.png) | [UNO-A](../firmware/UnoDoorAccessIntegrated/UnoDoorAccessIntegrated.ino) 通过 PCF8574 读取键盘 |
| 25 | RFID 门禁卡 | [RC522](wiring/25-rfid.png) | [读卡练习](../examples/RFIDDoorAccessTest/RFIDDoorAccessTest.ino)，先核对电平转换 |
| 26 | RFID 智能门禁 | — | 录测试卡、读卡、回到待机 |
| 27 | 蓝牙应用控制 | [蓝牙综合控制](wiring/27-bluetooth.png) | 本项目通过 USB 串口连接上位机 |
| 28 | 综合 01，基础 | — | 先整合一块板，再加第二块 |
| 29 | 综合 02，红外遥控 | [综合接线](wiring/29-ir-system.png) | 核对红外接收、灯和舵机是否占用同一引脚 |
| 30 | 综合 03，红外与播报 | — | 了解播报模块和识别模块的分工 |
| 31 | 综合 04，蓝牙 | — | 先确认串口的占用关系 |
| 32 | 综合 05，蓝牙与播报 | — | 梳理同时运行时的数据方向 |
| 33 | 综合 06，指纹 | — | 明确谁决定授权、谁驱动电机 |
| 34 | 综合 07，指纹与播报 | — | 让反馈和门禁结果保持一致 |
| 35 | 综合 08，语音识别 | [语音综合接线](wiring/35-voice-system.png) | 本仓库只含[语音串口转发原型](../experiments/README.md) |

## 来源和使用范围

本目录依据学院提供的 2026 年智能家居课程资料和 2024 年套件教学资料整理，经允许公开分享。已省略个人署名、班级与学号、内部联络和提交信息。手册为重新编排的教学参考，接线图保留教学包中的图像内容，文件名按实验编号统一。

本目录的课程附件不在仓库根目录的 MIT 许可范围内。图示与文字的原有权利归各自权利人。软件安装包、电子书、语音资源、厂商工程和整套教学包均未收录。
