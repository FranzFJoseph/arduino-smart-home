# 版本与验证记录

[返回首页](../README.md) · [编译复现](build.md) · [扩展实验](../experiments/README.md)

## 这份代码对应哪个阶段

原项目已通过课程验收，设备已归还。整理时按两块 UNO 的本地源码和 2026 年 9 月版软硬件接口文档核对引脚与串口。11 月的设备交接记录说明，早期视觉程序只连 UNO-A，双板上位机由另一组接手。仓库没有收录该组后续应用，也没有留存能将现场烧录内容逐字节对应到本次源码的验收镜像。

| 内容 | 已有证据 | 此次未验证 |
| --- | --- | --- |
| 两份整合固件 | 本次分别编译成功。原工程记录中有数码管应答、门禁触发与视觉回写等实测 | 按本仓库重接整机、再次烧录、带载动作 |
| 十个独立示例 | 本次全部编译成功 | 每个模块在不同套件上的效果，尤其是改用外部 DHTlib 后的 DHT11 读数 |
| 香橙派早期原型 | 历史记录中有授权开门和无人脸拒绝。本次使用模拟输入完成 7 项离线测试 | 摄像头、识别准确率、真实串口、无人值守启动 |
| ASRPRO 转发 | PowerShell 语法检查通过 | 语音板下载、口令识别和双串口联调 |

## GitHub 自动检查

点击首页的 CI 徽章可查看 [main 分支运行记录](https://github.com/FranzFJoseph/arduino-smart-home/actions/workflows/ci.yml?query=branch%3Amain)。[工作流](../.github/workflows/ci.yml)在推送代码、提交或更新拉取请求时运行，也支持手动触发。

- **Compile UNO sketches** 在 Ubuntu 上使用 Arduino CLI 1.6.1、Arduino AVR Boards 1.8.8 和[指定版本的三个库](build.md)，运行 `python3 tools/compile_all.py`。当前包括两份整合固件和十个独立示例。
- **Orange Pi offline tests** 使用 Python 3.12 运行 `python experiments/orange_pi/test_offline.py -v`。当前七项测试使用模拟输入，不连接摄像头或串口。

徽章显示主分支最近一次检查的结果。检查通过后，仍需用实物验证供电、机械行程和识别效果。下表保留首次整理时的 Windows 本地编译记录，当前 CI 的工具版本与输出请看对应运行日志。

## 本地编译结果

环境为 Windows、Arduino CLI 1.5.1、Arduino AVR Boards 1.8.8，目标 `arduino:avr:uno`。使用独立的 CLI 配置和用户库目录，仅装入[编译页](build.md)所列三份外部库。下表记录本次编译器输出，单位为字节。最后一列统计全局变量，运行时的栈和临时对象还要占用 SRAM。

| Sketch | 程序空间 / 32,256 | 全局变量 / 2,048 |
| --- | ---: | ---: |
| UnoDoorAccessIntegrated | 21,844 | 1,504 |
| UnoEnvLightGarageIntegrated | 20,740 | 1,338 |
| FanModuleTest | 9,114 | 570 |
| KeypadMappingTest | 2,546 | 298 |
| KeypadReadTest | 2,632 | 335 |
| LightDigitalLedTest | 4,654 | 234 |
| NeoPixelA1Test | 3,936 | 220 |
| NeoPixelD10Test | 3,934 | 220 |
| NeoPixelD5Test | 4,058 | 220 |
| PasswordLock4Digit | 4,568 | 649 |
| RFIDDoorAccessTest | 7,814 | 351 |
| SmokeAlarmTest | 3,556 | 212 |

门禁程序的全局变量已占用约 73% 的 SRAM，留给其余运行时内存的空间为 544 字节。增加串口缓冲区、显示缓存或大型局部数组前，先核算内存。

## 整理过程中改了什么

- 两份整合程序与独立练习分目录保存。整理了接线注释，保留原本的控制逻辑、演示默认值与串口指令。
- `FanModuleTest` 的头文件改由库管理器提供，使用 Rob Tillaart 的 DHTlib 0.1.38。整合程序读取 SHT31，移除了未引用的旧 DHT 源文件副本。
- 用可跨平台运行的 Python 批量编译脚本取代依赖本机安装路径的脚本。仓库不提供自动烧录或远程部署命令。
- 早期视觉实验改为直接传递识别器的参数列表，含空格的路径可作为单个参数传递。新增离线测试，覆盖串口回复、识别异常和参数传递。测试用 Python 3.13.13、OpenCV 5.0.0、NumPy 2.4.6 和 pyserial 3.5。语音脚本同步调整帮助中的路径。
- 文档中的串口片段由源码整理。现场日志、摄像头采集图片、卡片数据、人脸库、语音包和厂商模型均未附带。
- [课程附件](../attachments/README.md)保留器件图、任务说明和早期实验参考接线。原任务要求、教学演示和本项目验证结果分别说明。
