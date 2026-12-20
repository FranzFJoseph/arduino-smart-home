# 可选实验 · 摄像头与语音串口

[返回首页](../README.md) · [两块板的串口协议](../docs/serial.md)

这部分保留了硬件组前期验证接口的两个实验。它们可以单独阅读。编译或调试 UNO 不需要这些程序，也不需要软件组的最终应用。

## 香橙派与 UNO-A

这套 Python 原型只连接前门。它展示一次按键如何触发外部处理，再把一个决定交还给单片机。

| 程序 | 读代码时关注的地方 |
| --- | --- |
| [face_bridge_runner.py](orange_pi/face_bridge_runner.py) | `probe_uno_a` 用状态行识别前门，`run_bridge` 组装采集与识别参数 |
| [doorbell_capture.py](orange_pi/doorbell_capture.py) | `serial_loop` 接收触发事件，`capture_best_frames` 按清晰度选帧，`process_trigger` 处理结果与串口回复 |
| [recognize_light.py](orange_pi/recognize_light.py) | `enroll` 生成本地样本，`verify` 输出带 `authorized` 的 JSON。默认依赖支持模板匹配，LBPH 分支另需带 `cv2.face` 的 OpenCV 构建 |
| [test_offline.py](orange_pi/test_offline.py) | 用替身模拟相机故障、识别结果、串口及参数传递，不打开硬件 |

### 推荐先离线跑一次

在仓库根目录、独立的 Python 3.10+ 环境中运行。若系统已经提供兼容的 NumPy、OpenCV 和 pyserial，可直接运行第二条。不同单板机的 Python 包支持情况不同。

```sh
python -m pip install -r experiments/orange_pi/requirements.txt
python experiments/orange_pi/test_offline.py -v
```

看 `test_serial_reply`。同一条触发事件，模拟返回布尔值 `true` 时应收到 `ACCESS.GRANT`，返回 `false` 时应收到 `ACCESS.DENY`。接下来读 `test_invalid_response_cannot_grant`，比较 JSON 布尔值与字符串。未配置识别器且未指定模拟结果时，原型不发送授权决定。

### 连接实物前

- 采集脚本使用 Linux V4L2。默认数据目录为当前工作目录下的 `captures/` 和 `faces_db/`。另选一个仓库外的私有目录保存，使用本人同意采集的实验素材。仓库不附照片、模板、识别结果或已登记身份。
- 自动查找模式会向候选串口发送 `STATUS`，可能触发设备复位。手动指定 `--port` 会跳过探测，务必先确认端口属于 UNO-A。避免与其他桥接服务争用端口。
- 只有可信本地程序才能设置 `--recognizer-cmd`。它接受可执行文件及参数，`{folder}` 作为采集目录传入。整理版使用参数列表执行，不能依赖 shell 管道、重定向或变量展开。
- 使用 `--mock-result grant` 会跳过实际识别并可能驱动舵机。练习优先用上面的离线测试。演示模型没有活体检测或实际门禁所需的安全保障。

## ASRPRO 与 UNO-B

[语音转发脚本](voice/asrpro_voice_bridge.ps1)是 Windows 端的实验工具。它只转发已识别出的文本，不包含识别模型、音频包或厂商工程。无需语音模块也能在 UNO-B 串口监视器里观察 `V:STATUS` 与普通 `STATUS` 的差异。

如果已经有能输出命令的 ASRPRO，先在脚本目录运行 `.\asrpro_voice_bridge.ps1 -List`。用 `-AsrPort` 指定语音端口并加 `-ListenOnly` 可单独检查文本。确认端口和报文后，关闭占用 UNO-B 的监视器，再用 `-UnoPort` 指定目标，移除 `-ListenOnly`。两端默认均为 9600 波特。

脚本只识别 `V:`、`ASR:`、`VOICE:` 前缀。UNO-B 在 SAFE 下忽略普通语音命令。仅完成脚本语法检查，本仓库不提供语音模块实机联调结论。
