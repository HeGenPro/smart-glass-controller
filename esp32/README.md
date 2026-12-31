# 用手机直连雾化玻璃控制器

**适合想摆脱电脑常驻的低压演示。** 原项目使用 Arduino Uno 和红外遥控。这次补写的版本增加一块 ESP32，负责建立热点、展示手机页面、收发串口指令。原 Uno 继续处理传感器、红外和输出切换。首次刷写与读取热点密码需要电脑，日常控制不需要电脑或路由器。

| 要解决的问题 | 这版怎么做 |
|---|---|
| 手机上怎样操作 | 连入 `Glass-xxxxxx`，浏览器打开 `http://192.168.4.1/`，点“雾化”“透明”或“自动” |
| 手机能看到什么 | Uno 当前模式、目标、已执行的逻辑输出、传感器数据、等待切换提示 |
| 怎样验证动作 | 默认模拟模式下观察 Uno 板载 D13 指示灯，亮表示透明，灭表示雾化 |
| 实际完成度 | 两端程序及手机页面可供复现。ESP32 目标编译与模拟回包测试已通过，尚未在实物上验证热点、串口、电平和玻璃动作 |

**本指南只覆盖低压逻辑台架。** 测试全程物理断开继电器、玻璃驱动器和负载，保留新固件的 `ENABLE_D6 = false`。页面只显示控制器的逻辑输出。要知道玻璃实际上是否变透明，还需要独立的光学反馈。不要靠网页状态判断设备是否带电。涉及原高压系统的检查交给具备资质的专业人员，参阅 [HSE 电气安全指引](https://www.hse.gov.uk/electricity/faq.htm)。

## 1　先分开烧录两块板

1. 找一块 **Uno R3（ATmega328P）**、一块经典 **ESP32-WROOM-32 系列 DevKit**，以及适配推挽 UART、支持 115200 波特率的双通道 5 V ↔ 3.3 V 电平转换器。两个信号方向相反。经典 ESP32 此处选 GPIO16/17，部分 WROVER 板把它们留给内部存储器。[乐鑫 DevKitC 引脚与供电说明](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html)
2. **板间串口保持断开。** 按[固件说明](../firmware/README.md)刷写 `GlassUno/GlassUno.ino`。可在 Uno 串口监视器设置 115200 和换行，发 `STATUS`。检查一行 JSON 里有 `"ack":"STATUS"`、`"enabled":false`，随后关闭 Uno 串口监视器。原 `core_integration.ino` 无此协议，无法直接与热点版配合。
3. ESP32 可任选下列一种方式烧录，上传会覆盖原固件，请使用可重刷的实验板，刷写前核对板型和串口。

   - **Arduino IDE**  按[乐鑫安装说明](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html)安装 esp32 开发板包，参考本次配置选 2.0.17 与 ESP32 Dev Module。用库管理器安装 [ArduinoJson](https://arduinojson.org/v7/how-to/install-arduinojson/) 7.4.2。打开 [GlassBridge.ino](GlassBridge/GlassBridge.ino)，保留同目录 `Page.h` 和 `Protocol.h`，编译、上传。
   - **PlatformIO**  打开本目录的 [platformio.ini](platformio.ini)，在终端用 `pio run` 编译，再用 `pio run -t upload --upload-port COM7` 上传。将 COM7 换为 ESP32 的端口。工程锁定 [esp32dev](https://docs.platformio.org/en/latest/boards/espressif32/esp32dev.html) 与 espressif32 6.12.0。若工具链不识别中文或长目录，复制本文件夹到简短英文路径运行。
4. 打开 **ESP32 自己的 USB 串口监视器**，波特率 115200，发送半角 `?`。保存回显的热点名和 32 位十六进制口令。每块板第一次启动后独立生成，随后保留在 [NVS](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/preferences.html)。重启后可以再次发送 `?` 查询。请勿公开串口截图。若泄露，可在备份后由设备所有者重新配置该板的凭据。
5. 此时手机可以先连热点，选择“保持连接”或“无需互联网仍使用”，手动输入带 **http** 的完整地址。Uno 尚未连上，页面应提示“未收到 Uno 状态”并禁用三个按钮。这一步可以单独排查手机和热点。

## 2　断电后接入低压串口

[Uno 的 D0/D1 与板载 USB 转串口共享，工作电平为 5 V](https://store.arduino.cc/products/arduino-uno-rev3)。[乐鑫给出的 GPIO 耐压为 3.6 V](https://docs.espressif.com/projects/esp-faq/en/latest/hardware-related/hardware-design.html)。禁止 Uno TX 直接接 ESP32 RX。先断开两板电源，按转换器数据手册确认方向、供电、使能和接地，再连接信号。

| 低压信号源 | 转换方向 | 接收脚 |
|---|---|---|
| Uno D1 / TX | 5 V → 3.3 V | ESP32 GPIO16 / RX2 |
| ESP32 GPIO17 / TX2 | 3.3 V → 5 V | Uno D0 / RX |

普通非隔离转换器两侧低压逻辑共地，使用隔离型模块则遵循模块的隔离供电与接地要求。两板各用符合开发板规格的低压电源，每板仅用一种供电方式，不互接电源输出。接好后不要让电脑 USB 网桥或串口监视器同时向 Uno 写数据。重刷 Uno 时先断电并断开 D0、D1 的板间连线。

## 3　验收时逐步观察

先让两板正常运行至少 3 秒。手机连回热点并刷新页面。用下表在低压台架上记录自己实际看到的结果。

| 动作 | 预期现象 | 若不符合 |
|---|---|---|
| 读取状态 | 显示“已连接 Uno”和“模拟输出” | 保持负载断开，检查新固件、115200 8N1、RX/TX 方向和转换器 |
| 点透明 | 透明按钮选中，序号加一，最终输出透明、D13 亮 | 若只显示等待，观察约 3 秒以上并等下一轮刷新 |
| 点雾化 | 目标变雾化，随后 D13 灭 | 回执超时也可能已经执行，先看新状态，再决定是否重试 |
| 点自动 | 模式变自动，原因随环境变化 | 未接传感器时可能显示异常并选择雾化。此时可继续验证手动命令 |
| 用原红外遥控切换 | 页面下一轮读到新模式，串口控制序号保持不变 | 检查遥控码、红外接收和供电 |
| 两板断电后移除串口，再单独启动热点 | 页面清空状态、禁用控制 | 若还能控制，核对是否误连了其他设备或演示页 |
| 只断开手机 Wi-Fi | 网页失去回报，旧值失效，Uno 继续独立运行 | 已经发出的命令不会因手机断线而自动撤回 |

回到自动模式后再结束演示，避免下一位同学误把手动保持当成传感器异常。若 ESP32 重启，旧页的会话令牌会失效，请刷新浏览器。热点仅允许一台终端接入。

## 4　按一条“透明”指令读源码

1. 在 `Page.h` 找 `sync(cmd)`。页面禁用重复点击，用 `POST /api/mode` 发送 `CLEAR`。普通轮询使用 `GET /api/status`。两个接口均校验页面会话请求头。
2. 在 `GlassBridge.ino` 找 `handleApi()`。ESP32 先向 Uno 发 `STATUS\n`，假设收到控制序号 41。通信正常才发 `CLEAR\n`，上次读数不能替代本次预检。
3. 在 `Protocol.h` 找 `FrameReader::push()`。只有字段合法、`ack` 和 `mode` 都为 `CLEAR`，且 `seq` 变成 42，才确认这条命令。周期上报的空回执、超长行、错序、坏数据都会被忽略。每次等回执最多 900 毫秒，不自动重发。
4. 此时可能仍有 `target=CLEAR`、`output=FOG`、`pending=true`。这表示控制器已接受透明模式，正在等待最短保持时间。等下一轮刷新看到 `output=CLEAR`，才说明 Uno 报告逻辑切换完成。手机约每 1.5 秒重新查询，读失败时清空数据，过期 5 秒也会禁用操作。
5. 为什么保留两颗芯片？传感器和红外已有原接线，控制策略留在 Uno。ESP32 只负责通信，网页连接异常时本地控制仍能继续。代价是需要电平转换、串口协调和额外供电。

ESP32 只启用[本地 SoftAP](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/wifi.html)，不加入外部路由器。热点口令与每次启动的网页令牌分别使用[开启无线电后的随机数](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/random.html)生成。页面使用本地 HTTP，任何持有热点口令且成功接入的人都能打开页面操作。请求头校验不提供用户身份管理，只在本人控制的隔离演示环境使用。

## 5　验证记录与复现方法

- 完整编译使用 PlatformIO、Arduino-ESP32 2.0.17、ArduinoJson 7.4.2。静态 RAM 占用 45,224 / 327,680 字节，程序占用 798,225 / 1,310,720 字节。静态占用不含运行时 Wi-Fi、堆和栈峰值。
- 主机 C++ 测试通过 30 项检查，包括断帧、错序、序号回绕、无效测量值和目标输出不一致。附带的 `uno_sample.jsonl` 来自新版 Uno 程序在模拟硬件上的输出。18 行全部能解析，其中 5 条匹配查询或控制回执，其他 13 条不会被当成成功回执。
- 手机页面在 Edge 模拟视口下用模拟接口验证过三种模式、等待切换、断线、恢复，以及 320、375、430、768 像素宽度。没有进行真实射频、上板串口或高压负载测试。

在本目录打开终端。具备 PlatformIO 和 g++ 时，运行以下命令可重新检查解析器。最后一条页面测试另外需要 Windows、Edge、Python 3.11 和 Playwright，不连接实际设备。

```powershell
pio run
g++.exe -std=c++11 -I.pio/libdeps/esp32dev/ArduinoJson/src check_protocol.cpp -o check.exe
.\check.exe uno_sample.jsonl
py -3.11 check_page.py
```
