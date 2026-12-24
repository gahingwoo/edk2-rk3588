# 固件设置：每个选项是做什么的

[English](settings-guide.md) | 简体中文

适用于 JLCLab (LCKFB) TaishanPi 4M。拿不准就保留默认值，默认值对 Windows 和 Linux 都合适。

## 进入菜单

重启本板，在屏幕上有标志或系统列表时：

| 你有 | 这样做 |
|---|---|
| USB 键盘 | 按 Esc 或 F2 |
| 10.1 寸触摸屏 | 双指轻点 |
| 都没有，但有串口线 | 接到调试串口，1500000 波特率、8N1，在终端里按 Esc。菜单会显示在终端里，中文需要 UTF-8 终端 |

在菜单里：方向键移动，Enter 选择，Esc 返回。触摸屏上下拖动是移动，轻点是 Enter，双指是 Esc。点右上角的小按键打开屏幕键盘。

换语言：首页的**选择语言**（英文界面里是 Select Language）。

## 保存和恢复

- 保存：按 F10，再按 Y。然后重启，几乎所有选项都在下次启动时生效。
- 撤销刚才的修改：按 Esc 离开页面，问是否保存时按 N。
- 当前页面恢复默认值：按 F9，再按 F10 保存。
- 全部恢复默认值：首页的**重置所有设置**，或在屏幕上有标志时按 F9。会先问你。自己加的启动项也会清除，系统和文件不动。

## 改完以后没有画面

1. 有 USB 键盘：给本板通电，然后同时按左 Ctrl、左 Shift 和 F6，每秒一次，按约 15 秒。所有显示设置恢复默认值，本板自动重启。
2. 还是没有：只留一个屏幕，其余拔掉，再重启。还要检查 DSI 屏幕的排线。
3. 有串口线：按上面的方法在终端里打开菜单，或在本板等待按键时按 F9，选“是”。

能看到菜单，但 Windows 或 Linux 不能启动：用**重置所有设置**。

## 全部选项

表里的名称和默认值来自菜单的源代码，CI 会核对。你的固件可能较旧，没有其中一些选项。

<!-- menu:options -->

### 首页

| 选项 | 作用 | 什么时候用 |
|---|---|---|
| **选择语言**<br>Select Language | 菜单的语言，English 或简体中文。 | 随时可以改，不影响启动的系统。 |
| **启动设置**<br>Boot Settings | 启动哪个系统、开机时是否询问（见下面）。 | 装了两个系统时。 |
| **启动管理器**<br>Boot Manager | 列出本板能启动的全部项目，选哪个就启动哪个，只这一次。 | 想从 U 盘、存储卡或另一个系统启动一次时。 |
| **设备管理器**<br>Device Manager | 网络、安全和工具页面（见下面）。 | 见下面的表。 |
| **启动维护管理器**<br>Boot Maintenance Manager | 启动顺序和控制台设置（见下面）。 | 见下面的表。 |
| **继续**<br>Continue | 离开菜单，启动系统。 | 设置完以后。 |
| **重启**<br>Reset | 重启本板。 | 保存设置以后。 |
| **关机**<br>Shut Down | 关闭本板。 | 拔电源之前。 |
| **重置所有设置**<br>Reset All Settings | 把全部设置恢复成默认值，并清除启动项和安全启动密钥。系统和文件不动。 | 本板启动不正常，又不知道是哪个设置引起的。 |

### 启动设置

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **开机方式**<br>Boot Style | **快速启动（选择系统）**：有两个或更多系统时开机列出来让你选。**常规启动**：不询问，直接启动默认系统。 | 快速启动（选择系统） | 不想看到列表时改成**常规启动**。 |
| **默认系统**<br>Default System | 不选择时启动的系统。 | 启动顺序里的第一个系统 | 自动启动的不是你要的系统时。 |
| **再次启动上次的系统**<br>Start Last System Again | **开启**：不选择时启动上次运行的系统，不是默认系统。系统自己重启后会回到它，关机再开机也一样。 | 关闭 | 更新或第一次启动 Armbian 时板子自己重启，然后进了另一个系统时。 |
| **选择菜单等待时间**<br>OS Selection Timeout | 列表等待的秒数，1 到 30。 | 3 | 来不及选择时。 |

### 平台配置

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **重启时保存系统对变量的修改**<br>Save OS variable changes at reset | 固件在 eMMC 上时，保留 Windows 或 Linux 写入的启动项和时钟。 | 启用 | 保持启用。只有重启卡住、需要排除原因时才禁用。 |

### 平台配置 > 显示

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **首选模式**<br>Preferred Mode | 菜单的分辨率。**原生**由显示器决定。 | 原生 | 菜单在显示器上模糊、显示不全或没有画面时，试试 **1920 x 1080 @ 60 Hz**。 |
| **像素时钟 (kHz)**、**水平有效像素**、**水平前沿**、**水平同步宽度**、**水平后沿**、**水平同步极性**、**垂直有效行数**、**垂直前沿**、**垂直同步宽度**、**垂直后沿**、**垂直同步极性**<br>Pixel Clock (kHz), Horizontal Active, Horizontal Front Porch, Horizontal Sync Width, Horizontal Back Porch, Horizontal Sync Polarity, Vertical Active, Vertical Front Porch, Vertical Sync Width, Vertical Back Porch, Vertical Sync Polarity | **自定义**使用的时序，只在选了它时出现。 | 25175, 640, 16, 96, 48, -, 480, 10, 2, 33, - | 只有列表里的模式都不行、并且知道显示器的时序时。 |
| **接口优先级**<br>Connector Priority | 固件查找屏幕的顺序，菜单显示在第一个找到的屏幕上。 | DSI 0, DSI 1, HDMI 0, HDMI 1, DP 0 | 接了两个屏幕，菜单却显示在另一个上时。 |
| **强制输出**<br>Force Output | 没有检测到显示器时也输出画面。 | 启用 | 保持启用。不接屏幕的板子可以禁用，启动会快一点。 |
| **复制主显示**<br>Duplicate Primary Display | 在所有接上的屏幕上显示菜单，都用第一个屏幕的模式。 | 禁用 | 想让两个相似的显示器都显示菜单时。DSI 屏幕和显示器同时接着时不要用：显示器不支持 DSI 屏幕的模式。 |
| **屏幕旋转**<br>Screen Rotation | 旋转菜单。**默认**按 DSI 屏幕的安装方向显示。不影响 Windows 和 Linux。 | 默认 | 菜单方向不对时。 |
| **信号模式**<br>Signaling Mode | **DVI** 只发送画面，没有声音；**HDMI** 两者都发送。 | 自动 | 旧显示器颜色不对或没有画面时，试试 **DVI**。 |

### 平台配置 > CPU 性能

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **CPUL 频率档位**、**CPUB01 频率档位**、**CPUB23 频率档位**<br>CPUL Clock Preset, CPUB01 Clock Preset, CPUB23 Clock Preset | 固件设定的 CPU 频率：CPUL 是四个小核，CPUB01 和 CPUB23 是两对大核。 | 最高 | 负载高时太热或重启，选**自定义**并降低频率。Linux 自己设定频率。 |
| **CPUL 自定义频率 (MHz)**、**CPUB01 自定义频率 (MHz)**、**CPUB23 自定义频率 (MHz)**<br>CPUL Custom Clock (MHz), CPUB01 Custom Clock (MHz), CPUB23 Custom Clock (MHz) | 选**自定义**时使用的频率。 | 1800, 2400, 2400 | 和上面的**自定义**一起用。 |
| **CPUL 电压模式**、**CPUB01 电压模式**、**CPUB23 电压模式**<br>CPUL Voltage Mode, CPUB01 Voltage Mode, CPUB23 Voltage Mode | **自动**按频率使用合适的电压。 | 自动 | 不要改。 |
| **CPUL 自定义电压 (uV)**、**CPUB01 自定义电压 (uV)**、**CPUB23 自定义电压 (uV)**<br>CPUL Custom Volt (uV), CPUB01 Custom Volt (uV), CPUB23 Custom Volt (uV) | 选**自定义**时使用的电压，单位是微伏。 | 950000, 1000000, 1000000 | 不要用。太高会损坏芯片，太低会死机。 |

### 平台配置 > PCIe/SATA/USB Combo PIPE PHY

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **PHY #0 模式**<br>PHY #0 Mode | Mini PCIe 插槽：PCIe 卡或 mSATA 硬盘。 | PCIe 2.1 x1 | 插的是 mSATA 硬盘时选 **SATA 3.1**。 |
| **PHY #1 模式**、**PHY #2 模式**<br>PHY #1 Mode, PHY #2 Mode | PHY #1 是 M.2 E-key 插槽（Wi-Fi 卡），PHY #2 是 USB 3 Type-A 接口。 | PCIe 2.1 x1（不能改）, USB 3.1 Gen 1（不能改） | 只供查看，这块板子上不能改。 |

### 平台配置 > USB/DP Combo PHY

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **PHY #0 USB 3 SuperSpeed**、**PHY #1 USB 3 SuperSpeed**<br>PHY #0 USB 3 SuperSpeed State, PHY #1 USB 3 SuperSpeed State | USB-C 接口（PHY #0）和一个 USB Type-A 接口（PHY #1）的 USB 3 速度。 | 启用 | USB 3 设备总是断开时禁用，接口改用 USB 2 速度。 |
| **USB-C DisplayPort** | USB-C 口上的显示器、转接器或扩展坞可以使用，菜单里和系统里都行。 | 启用 | 保持启用。这个口上的 USB 设备不工作时禁用。 |

### 平台配置 > PCI Express 3.0

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **支持状态**<br>Support State | 打开或关闭 PCIe 3.0 插槽（M.2 NVMe）。 | 启用 | 插槽空着时可以禁用，启动会快一点。 |
| **PHY 模式**<br>PHY Mode | 四条 PCIe 3.0 通道怎样分配。 | x4（不能改） | 只供查看，这块板子上不能改。 |

### 平台配置 > ACPI / 设备树

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **系统配置表模式**<br>Config Table Mode | 用哪种方式向系统描述硬件：Windows 需要 **ACPI**，Linux 使用**设备树**。 | 两者都提供 | 保持**两者都提供**。只选**设备树**时 Windows 不能启动。 |
| **PCIe ECAM 兼容模式**<br>PCIe ECAM Compatibility Mode | ACPI 模式下怎样向系统提供 PCIe 设备。 | 自动 | 不要改。Windows 以外的系统找不到 NVMe 硬盘时，试试**单设备**。 |
| **Windows 中的 NVMe**<br>NVMe in Windows | Windows 能不能看到 NVMe 硬盘。Linux 和固件始终能看到。 | 启用 | 插着硬盘时 Windows 启动就停住（没有本板的 NVMe 驱动，或被更新换掉了）：选**禁用**，进 Windows 装好 woa-rockchip 的驱动，再选**启用**。Windows 装在 NVMe 硬盘上时保持启用。 |
| **Windows 使用显卡驱动**<br>Windows graphics driver | Windows 使用显卡驱动（wddm-mali），还是自带的基本显示驱动。不影响 Linux。 | 开启 | 因为显卡驱动，Windows 停止响应或没有画面时：选**关闭**，进 Windows 更新或卸载驱动，再选**开启**。**仅下次启动关闭**会自动恢复为**开启**。关闭期间只有一种分辨率，没有 3D，显示器不会自动关闭。 |
| **NPU（实验性）**<br>NPU (experimental) | 为 Windows 的 NPU 驱动打开 AI 处理器。 | 启用 | 不用 NPU、想省电时禁用。 |
| **NPU 时钟**<br>NPU Clock | Windows 驱动可以使用的最高 NPU 时钟。 | 1 GHz | 运行 AI 任务太热时改成 **750 MHz**。 |
| **视频解码器（实验性）**<br>Video decoder (experimental) | 为 Windows 驱动打开视频解码器。 | 禁用 | 装了 woa-rockchip 的解码驱动时启用。 |
| **Windows 下的 eMMC HS200（实验性）**<br>eMMC HS200 in Windows (experimental) | 让 Windows 以高速模式使用 eMMC。 | 禁用 | 只用于测试，先备份。Windows 不能启动或报告磁盘错误时改回来。 |
| **休眠（实验性）**<br>Hibernation (experimental) | 向 Windows 提供休眠和快速启动需要的表。 | 禁用 | 保持禁用，还没有测过。Windows 里的休眠和快速启动也要保持关闭。 |
| **硬件看门狗（实验性）**<br>Hardware watchdog (experimental) | Windows 卡死约 3 分钟后重启本板。 | 禁用 | 板子无人看管、需要自己恢复时。 |
| **视频编码器（实验性）**<br>Video encoder (experimental) | 为 Windows 测试驱动打开视频编码器。 | 禁用 | 使用 woa-rockchip 的编码器驱动时。 |
| **CPU 频率调节**<br>CPU Frequency Scaling | 让 Windows 在空闲和过热时降低 CPU 频率。 | 禁用 | 想让板子在 Windows 下更凉、更安静时。 |
| **温度驱动**<br>Thermal Sensor Driver | Windows 通过 rktsadc 驱动读取温度。 | 禁用 | 装好该驱动以后才能启用。重装 Windows 之前要禁用，否则 Windows 到 105 C 时不会关机。 |
| **GPU 温度降频**<br>GPU Thermal Throttling | 超过 85 C 时，Windows 让显卡驱动降频。 | 禁用 | 玩游戏时太热可以启用。需要 `GpuDvfs` 为 1 或 2 的 wddm-mali 驱动。 |
| **兼容模式**<br>Compatibility Mode | Linux 得到哪种设备树：**主线**用于普通内核，**厂商**用于 Rockchip 的 6.1 内核。 | 主线（不能改） | 不能改：本固件只有**主线**设备树。 |
| **强制使用 UEFI GOP 显示**<br>Force UEFI GOP Display | Linux 沿用固件的画面，不自己控制屏幕。 | 禁用 | Linux 启动后黑屏，说明内核太旧、没有显示驱动。启用后较慢，也不能换分辨率。 |
| **支持替换 DTB 和 overlay**<br>Support DTB override & overlays | 从磁盘加载设备树和 overlay，代替固件自带的。 | 禁用 | Linux 需要 overlay 或自己的设备树时。 |
| **固件修正**<br>Firmware Fix-ups | 对你加载的设备树也做固件的修正。启用上一项后才出现。 | 启用 | 要让自己的设备树保持原样时禁用。 |
| **首选基础 DTB 路径**、**首选 overlay 路径**<br>Preferred Base DTB Path, Preferred Overlays Path | 优先查找的目录或文件。启用上上项后才出现。 | 空 | 文件不在 `\dtb` 或 `\dtb\overlays` 里时。 |

### 平台配置 > 散热风扇

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **风扇模式**<br>Fan Mode | **常开**是全速。**性能**、**均衡**、**静音**由 Windows 在 50、60 或 70 C 时打开风扇。**关闭**则一直不转。 | 常开 | Windows 下风扇太吵时选**均衡**。只有散热片足够大时才选**关闭**。Linux 自己控制风扇。 |

### 平台配置 > 调试串口

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **波特率**<br>Baud Rate | 串口控制台的速度。 | 1500000 | 串口线不支持 1500000 时。记住新的值，串口菜单也用它。 |

### 启动维护管理器

| 选项 | 作用 | 什么时候用 |
|---|---|---|
| **高级启动选项**<br>Advanced Boot Options | 添加、删除启动项，调整顺序。 | 缺少启动项或顺序不对时。 |
| **从文件启动**<br>Boot From File | 从磁盘启动一个 EFI 文件，只这一次。 | 磁盘上有系统，但**启动管理器**里没有时。 |
| **设置下次启动项**<br>Set Boot Next Value | 只用于下一次启动的启动项。 | 重启后想进一次另一个系统时。 |
| **设置超时时间**<br>Set Time Out Value | 开机标志等待按键的时间，默认 5 秒。 | 来不及进菜单时。系统列表的等待时间在**启动设置**里。 |
| **启动设备发现策略**<br>Boot Discovery Policy | 启动时查找哪些设备，默认是**连接所有设备**。 | 不要改。选得少了，可能找不到系统或 USB 键盘。 |
| **驱动程序选项**<br>Driver Options | 启动时加载额外的 EFI 驱动程序。 | 不要改。 |
| **控制台选项**<br>Console Options | 菜单显示在哪里、从哪些键盘读取。 | 不要改：设错了就看不到菜单。 |

### 设备管理器 > 网络协议栈配置

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **网络协议栈**<br>Network Stack | 固件自己的网络功能。不影响 Windows 和 Linux 的网络。 | 勾选 | 从不用网络启动、想快一点启动时关闭。 |
| **IPv4 协议栈**<br>IPv4 Stack | 用 IPv4 从网络启动。 | 勾选 | 不要改。 |
| **IPv6 协议栈**<br>IPv6 Stack | 用 IPv6 从网络启动。 | 勾选 | 启动服务器使用 IPv6 时。 |
| **PXE 启动**<br>PXE Boot | 从网络里的 PXE 服务器启动。 | 不勾选 | 有 PXE 服务器时打开。 |
| **HTTP 启动**<br>HTTP Boot | 从网址启动。 | 不勾选 | 有 HTTP 启动服务器时。 |

### 设备管理器 > 调试报告

| 选项 | 作用 | 什么时候用 |
|---|---|---|
| **保存调试报告（含全部设置页面）**<br>Save Debug Report with All Setup Pages | 把日志、硬件信息和每个页面的截图存到 U 盘，需要一两分钟。 | 报告问题时。运行期间不要按键。 |
| **保存调试报告（不含设置页面）**<br>Save Debug Report without Setup Pages | 同样的内容，不含截图，立即完成。 | 报告问题、不需要页面截图时。 |

### 设备管理器，其他页面

| 选项 | 作用 | 什么时候用 |
|---|---|---|
| **EFI 内存属性协议**<br>EFI Memory Attribute Protocol | 给引导程序用的内存保护接口，默认打开。 | 旧的 Linux 启动时停在 "Synchronous Exception"：取消勾选**启用协议**。 |
| **RAM 盘配置**<br>RAM Disk Configuration | 在内存里建一个磁盘，重启后消失。 | 只用于测试。 |
| **网络设备列表**<br>Network Device List | 每个网口的地址、VLAN 和 HTTP 启动地址。 | 从网络启动并需要固定地址时。 |
| **TLS 认证配置**<br>TLS Auth Configuration | 从 https 网址启动时使用的证书。 | 用 https 启动时。 |
| **iSCSI 配置**<br>iSCSI Configuration | 从 iSCSI 网络磁盘启动。 | 有 iSCSI 服务器时。 |

<!-- /menu:options -->

## 更多

- [README](../README.md)（英文）：加载设备树和 overlay、更新固件、排错
