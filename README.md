# 智能家居小房子 · Arduino UNO R3

[![主分支固件编译与离线测试](https://github.com/FranzFJoseph/arduino-smart-home/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/FranzFJoseph/arduino-smart-home/actions/workflows/ci.yml?query=branch%3Amain)

这是一份从小学期课程项目中整理出来的硬件实践记录。两块 UNO 各管一部分，一块负责前门，另一块负责温湿度、风扇、灯光和车库。只拿到一块板，也可以从任意一个小实验开始。

[课程手册 PDF](attachments/course-handbook.pdf) · [35 个实验与 18 张接线图](attachments/README.md) · [双板接线](docs/wiring.md) · [串口协议](docs/serial.md) · [编译指南](docs/build.md)

原小组已通过课程验收，器材已归还。这里保留的是硬件侧源码和接口，软件组的最终应用、双串口服务、数据库与界面未收录。两份整合固件和十个独立示例都已重新编译，整理后没有再次装机。详见[版本与验证记录](docs/verification.md)。

## 从哪里开始

| 手边有什么 | 第一步 | 观察什么 |
| --- | --- | --- |
| 刚领到一箱零件 | 打印[清点表和模块图册](attachments/course-handbook.pdf)的前两页 | 先辨认元件，再核对型号、供电和引脚 |
| 暂时没有器材 | [装好依赖并编译](docs/build.md)，读一段[串口对话](docs/serial.md) | 两块板如何报告自己的身份 |
| 一块 UNO 和矩阵键盘 | 依次试 [KeypadMappingTest](examples/KeypadMappingTest/KeypadMappingTest.ino) 和 [KeypadReadTest](examples/KeypadReadTest/KeypadReadTest.ino) | 如何从一对接通的线推断按键 |
| 一块 UNO 和灯环 | 按[单模块说明](examples/README.md)接好电源，试 [NeoPixelD5Test](examples/NeoPixelD5Test/NeoPixelD5Test.ino) | 看红、绿、蓝、白是否与串口同步 |
| 两块板和整套模块 | 按[整合接线表](docs/wiring.md)逐板检查，最后再接上位机 | 各发一次 `STATUS`，确认两块板的身份和模式 |

## 两块板怎么配合

```mermaid
flowchart LR
    Host["电脑串口监视器或自备上位机"]
    Host <-->|"USB 串口 A"| Door["UNO-A 门禁"]
    Host <-->|"USB 串口 B"| Env["UNO-B 环境与车库"]
    Keys["键盘 · RFID · 触发按钮"] --> Door
    Door --> Gate["前门舵机 · 数码管 · 蜂鸣器"]
    Sensors["SHT31 · 光敏 · 红外遥控"] --> Env
    Env --> Room["风扇 · 灯环 · OLED · 车库舵机"]
```

| 固件 | 本地可以做什么 | 需要外部程序的部分 |
| --- | --- | --- |
| [UNO-A 前门](firmware/UnoDoorAccessIntegrated/UnoDoorAccessIntegrated.ino) | 输入 PIN、读卡、显示反馈、控制开关门时序 | D8 只发出识别请求，识别和授权结果由外部程序提供 |
| [UNO-B 环境和车库](firmware/UnoEnvLightGarageIntegrated/UnoEnvLightGarageIntegrated.ino) | 读温湿度和光照、控制风扇和灯光、响应遥控器 | 统一界面、记录历史、跨板场景与语音转发 |

两块板独立运行，互相不发命令。PC 串口监视器足够用来调试一块板。想把它们接到自己的程序上，先看[串口协议和常见误判](docs/serial.md)。[香橙派门禁和语音转发](experiments/README.md)是早期实验，可以跳过。

> **上电前先看[供电和接线](docs/wiring.md)。** 两板启动时都会向舵机发送关门动作。请先让机构脱开。课程模型使用演示 PIN、卡号比对和受信串口，不适合实际门禁。烟雾示例只用于观察传感器读数。

## 复用前请留意

- **单模块与整机引脚不同。** 例如单独测光敏时灯环接 D10，装到 UNO-B 上改接 D5，D10 留给 OLED。
- **第三方库单独安装。** 依赖名、版本和上游链接见[编译说明](docs/build.md)。仓库不附软件安装包、摄像头样本或人脸库。
- **教学接线图与实物可能不同。** [课程附件](attachments/README.md)适合辨认模块和学习实验流程。复现本项目时，以具体程序和[双板接线表](docs/wiring.md)为准。

## 贡献者与许可

原课程项目由团队协作完成。以下按公开仓库中的贡献列出署名。

- [@FranzFJoseph](https://github.com/FranzFJoseph) 整理并维护硬件固件、独立实验、课程附件与配套文档。
- [@device111222](https://github.com/device111222) 在 [PR #2](https://github.com/FranzFJoseph/arduino-smart-home/pull/2) 中加入 GitHub Actions，自动编译 UNO 程序并运行香橙派原型的离线测试。

项目原创代码和配套文档采用 [MIT 许可证](LICENSE)。[学院课程附件](attachments/README.md)按授权整理分享，未纳入本项目的 MIT 授权范围。第三方依赖遵循各自的许可证。
