# 从零编译

[返回首页](../README.md) · [整合接线](wiring.md) · [单模块练习](../examples/README.md)

选择开发板 **Arduino Uno**，平台为 **Arduino AVR Boards**，完整标识是 `arduino:avr:uno`。每个含同名 `.ino` 的文件夹都是一份独立程序。编译时不用连接开发板。

## 安装哪些库

| 依赖 | 本次使用版本 | 哪些程序需要 |
| --- | --- | --- |
| [Arduino AVR Boards](https://github.com/arduino/ArduinoCore-avr) | 1.8.8 | 全部。`Wire`、`SPI`、`EEPROM` 随平台提供 |
| [MFRC522](https://github.com/miguelbalboa/rfid) | 1.4.12 | UNO-A、RFID 单测 |
| [Adafruit NeoPixel](https://github.com/adafruit/Adafruit_NeoPixel) | 1.15.5 | UNO-B、灯环与光控单测 |
| [DHTlib · Rob Tillaart](https://github.com/RobTillaart/DHTlib) | 0.1.38 | 仅 `FanModuleTest`。请找提供小写 `dht.h` 的这个库 |

整合版用 `Wire` 与 SHT31 通信。它与独立风扇示例中的 DHT11 型号不同。键盘扫描、TM1637、OLED 发送和舵机脉冲由相应程序实现。

## 使用 Arduino IDE

1. 在开发板管理器中安装 Arduino AVR Boards，选 Arduino Uno。
2. 按上表从库管理器安装对应依赖。只跑键盘映射时，安装开发板平台就够了。
3. 打开一个独立的 `.ino`，先点击“验证”。例如门禁主程序在 [UnoDoorAccessIntegrated](../firmware/UnoDoorAccessIntegrated/UnoDoorAccessIntegrated.ino)。
4. 如果要烧录，先断电核对[引脚和负载](wiring.md)，确认连接的是目标板，再选端口上传。给两块板分别贴 A、B 标签可以省去不少排查时间。
5. 打开串口监视器，设为 **9600 波特，换行符 LF**。对整合版发送 `STATUS`，[核对回包](serial.md)。独立示例各有自己的输出。

烧录单模块会覆盖这块板上的整合程序。换回整合接线时也要换回对应固件。EEPROM 里的旧设置可能仍然存在。

## 使用 Arduino CLI

在仓库根目录运行。下面的安装命令会在当前 CLI 环境中下载相应版本，已装好时可以跳过。

```sh
arduino-cli core update-index
arduino-cli core install arduino:avr@1.8.8
arduino-cli lib update-index
arduino-cli lib install "MFRC522@1.4.12" "Adafruit NeoPixel@1.15.5" "DHTlib@0.1.38"
```

单独编译两块板，不需要 Python。

```sh
arduino-cli compile --fqbn arduino:avr:uno firmware/UnoDoorAccessIntegrated
arduino-cli compile --fqbn arduino:avr:uno firmware/UnoEnvLightGarageIntegrated
```

有 Python 3.9 或更高版本时，可用[批量脚本](../tools/compile_all.py)。它只编译，不安装依赖，也不会访问串口。按环境将 `python` 换成 `python3`。

```sh
python tools/compile_all.py --firmware-only
python tools/compile_all.py
```

只编译整合固件预期 `2/2`，整套预期 `12/12`。若 CLI 不在 PATH 中，用 `--cli` 指定可执行文件路径。使用独立的 CLI 配置时追加 `--config-file` 和配置文件路径。

## 常见报错

| 现象 | 先查什么 |
| --- | --- |
| 找不到 `MFRC522.h` 或 `Adafruit_NeoPixel.h` | 用 `arduino-cli lib list` 核对当前用户下的库。IDE 与 CLI 可能使用不同的库目录 |
| 找不到 `dht.h` 或 `read11` | 检查是否装成了另一个同名温湿度库。确认作者为 Rob Tillaart |
| 编译成功但上传失败 | 检查板型与端口，先关闭其他占用串口的监视器或桥接程序 |
| 串口显示另一块板的状态 | 重新用 `STATUS` 识别，不按端口顺序推断板卡 |
