# Firmware settings: what each option does

English | [简体中文](settings-guide.zh-CN.md)

For the JLCLab (LCKFB) TaishanPi 4M. Not sure about an option? Leave the default: it is right for Windows and for Linux.

## Open the menu

Restart the board and do one of these while the logo or the list of systems is on the screen:

| You have | Do this |
|---|---|
| A USB keyboard | Press Esc or F2 |
| The 10.1 inch touch screen | Tap with two fingers |
| Neither, but a serial adapter | Connect it to the debug port, 1500000 baud, 8N1, and press Esc in the terminal. The menu appears there, in Chinese with a UTF-8 terminal |

In the menu: arrow keys and Enter, Esc to go back. On a touch screen drag up or down to move, tap for Enter, two fingers for Esc. The small key in the top right corner opens the on-screen keyboard.

To change the language, open **Select Language** on the first page.

## Save, and go back

- Save: F10, then Y. Restart the board: nearly every option works from the next start.
- Undo what you just changed: leave the page with Esc and answer N when it asks to save.
- Defaults for the open page: F9, then F10 to save.
- Defaults for everything: **Reset All Settings** on the first page, or F9 while the logo is on the screen. It asks first. It also forgets boot entries you added; systems and files stay.

## No picture after a change

1. With a USB keyboard: turn the board on and press the left Ctrl, left Shift and F6 together, about once a second for 15 seconds. All display settings go back to their defaults and the board restarts by itself.
2. Still dark: unplug all screens but one and restart. Also check the flat cable of the DSI screen.
3. With a serial adapter: open the menu in the terminal as above, or press F9 there while the board waits for a key, and answer Yes.

If the board shows the menu but Windows or Linux no longer starts, use **Reset All Settings**.

## The options

Names and defaults in these tables come from the menu's source, and CI checks them. Your firmware may be older and lack some options.

<!-- menu:options -->

### Front page

| Option | What it does | When to use it |
|---|---|---|
| **Select Language**<br>选择语言 | The language of the menus, English or 简体中文. | Any time; it does not change the system you start. |
| **Boot Settings**<br>启动设置 | Which system starts, and whether you are asked (below). | You have two systems. |
| **Boot Manager**<br>启动管理器 | Lists everything the board can start and starts the one you choose, once. | To start a USB stick, a card or the other system once. |
| **Device Manager**<br>设备管理器 | Network, security and tool pages (below). | See the tables below. |
| **Boot Maintenance Manager**<br>启动维护管理器 | The boot order and console settings (below). | See the table below. |
| **Continue**<br>继续 | Leaves the menu and starts the system. | When you are done. |
| **Reset**<br>重启 | Restarts the board. | After you saved a setting. |
| **Shut Down**<br>关机 | Turns the board off. | Before you pull the plug. |
| **Reset All Settings**<br>重置所有设置 | Puts every setting back to its default and forgets boot entries and Secure Boot keys. Systems and files stay. | The board does not start as it did and you do not know which setting it was. |

### Boot Settings

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Boot Style**<br>开机方式 | **Quick start (system picker)** lists the systems at power-on when there are two or more. **Normal boot** starts the default without asking. | Quick start (system picker) | Set **Normal boot** if you never want the list. |
| **Default System**<br>默认系统 | The system that starts when you choose nothing. | the first system in the boot order | The wrong system starts by itself. |
| **Start Last System Again**<br>再次启动上次的系统 | **On**: when you choose nothing, the system that ran last starts instead of the default. A system that restarts itself comes back, also after a power off. | Off | Updates or the first start of Armbian restart the board and it then starts the other system. |
| **OS Selection Timeout**<br>选择菜单等待时间 | How many seconds the list waits, 1 to 30. | 3 | You need more time to choose. |

### Platform Configuration

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Save OS variable changes at reset**<br>重启时保存系统对变量的修改 | Keeps the boot entries and the clock that Windows or Linux writes, when the firmware is on the eMMC. | Enabled | Leave it on. Disable it only to rule it out when a restart hangs. |

### Platform Configuration > Display

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Preferred Mode**<br>首选模式 | The resolution of the menu. **Native** asks the monitor. | Native | The menu is blurred, cut off or missing on your monitor: try **1920 x 1080 @ 60 Hz**. |
| **Pixel Clock (kHz)**, **Horizontal Active**, **Horizontal Front Porch**, **Horizontal Sync Width**, **Horizontal Back Porch**, **Horizontal Sync Polarity**, **Vertical Active**, **Vertical Front Porch**, **Vertical Sync Width**, **Vertical Back Porch**, **Vertical Sync Polarity**<br>像素时钟 (kHz)、水平有效像素、水平前沿、水平同步宽度、水平后沿、水平同步极性、垂直有效行数、垂直前沿、垂直同步宽度、垂直后沿、垂直同步极性 | The timing used by **Custom**; shown only then. | 25175, 640, 16, 96, 48, -, 480, 10, 2, 33, - | Only when no listed mode works and you know the monitor's timing. |
| **Connector Priority**<br>接口优先级 | The order in which the firmware looks for a screen. The first one found shows the menu. | DSI 0, DSI 1, HDMI 0, HDMI 1, DP 0 | Two screens are connected and the menu is on the wrong one. |
| **Force Output**<br>强制输出 | Sends a picture even when no monitor is detected. | Enabled | Leave it on. Disable it on a board without a screen, for a slightly faster start. |
| **Duplicate Primary Display**<br>复制主显示 | Shows the menu on all connected screens, in the mode of the first. | Disabled | You want the menu on two similar monitors. Not with a DSI screen and a monitor together: the monitor cannot show the DSI screen's mode. |
| **Screen Rotation**<br>屏幕旋转 | Turns the menu. **Default** follows how a DSI screen is mounted. Windows and Linux are not affected. | Default | The menu is sideways or upside down. |
| **Signaling Mode**<br>信号模式 | **DVI** sends the picture without sound; **HDMI** sends both. | Auto | Wrong colours or no picture on an old monitor: try **DVI**. |

### Platform Configuration > CPU Performance

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **CPUL Clock Preset**, **CPUB01 Clock Preset**, **CPUB23 Clock Preset**<br>CPUL 频率档位、CPUB01 频率档位、CPUB23 频率档位 | The CPU clock the firmware sets: CPUL is the four small cores, CPUB01 and CPUB23 two pairs of big cores. | Maximum | The board gets too hot or restarts under load: **Custom** and a lower clock. Linux sets the clock itself. |
| **CPUL Custom Clock (MHz)**, **CPUB01 Custom Clock (MHz)**, **CPUB23 Custom Clock (MHz)**<br>CPUL 自定义频率 (MHz)、CPUB01 自定义频率 (MHz)、CPUB23 自定义频率 (MHz) | The clock used by **Custom**. | 1800, 2400, 2400 | Together with **Custom** above. |
| **CPUL Voltage Mode**, **CPUB01 Voltage Mode**, **CPUB23 Voltage Mode**<br>CPUL 电压模式、CPUB01 电压模式、CPUB23 电压模式 | **Automatic** takes the right voltage for the clock. | Automatic | Leave it. |
| **CPUL Custom Volt (uV)**, **CPUB01 Custom Volt (uV)**, **CPUB23 Custom Volt (uV)**<br>CPUL 自定义电压 (uV)、CPUB01 自定义电压 (uV)、CPUB23 自定义电压 (uV) | The voltage used by **Custom**, in microvolts. | 950000, 1000000, 1000000 | Do not. Too high can damage the chip, too low hangs the board. |

### Platform Configuration > PCIe/SATA/USB Combo PIPE PHY

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **PHY #0 Mode**<br>PHY #0 模式 | The Mini PCIe slot: PCIe cards, or an mSATA disk. | PCIe 2.1 x1 | You put an mSATA disk in: **SATA 3.1**. |
| **PHY #1 Mode**, **PHY #2 Mode**<br>PHY #1 模式、PHY #2 模式 | PHY #1 is the M.2 E-key slot (Wi-Fi card), PHY #2 the USB 3 Type-A port. | PCIe 2.1 x1 (fixed), USB 3.1 Gen 1 (fixed) | Shown for information, they cannot be changed on this board. |

### Platform Configuration > USB/DP Combo PHY

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **PHY #0 USB 3 SuperSpeed State**, **PHY #1 USB 3 SuperSpeed State**<br>PHY #0 USB 3 SuperSpeed、PHY #1 USB 3 SuperSpeed | USB 3 speed on the USB-C port (PHY #0) and on a USB Type-A port (PHY #1). | Enabled | A USB 3 device keeps disconnecting: disable it, the port then runs at USB 2 speed. |
| **USB-C DisplayPort** | A monitor, adapter or dock on the USB-C port works, in the menu and in the system. | Enabled | Leave it on. Disable it when a USB device on that port does not work. |

### Platform Configuration > PCI Express 3.0

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Support State**<br>支持状态 | Turns the PCIe 3.0 slot (M.2 NVMe) on or off. | Enabled | Disable it when the slot is empty, for a slightly faster start. |
| **PHY Mode**<br>PHY 模式 | How the four PCIe 3.0 lanes are divided. | x4 (fixed) | Shown for information, it cannot be changed on this board. |

### Platform Configuration > ACPI / Device Tree

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Config Table Mode**<br>系统配置表模式 | How the hardware is described to the system: Windows needs **ACPI**, Linux uses **Device Tree**. | Both | Leave it on **Both**. With **Device Tree** alone Windows does not start. |
| **PCIe ECAM Compatibility Mode**<br>PCIe ECAM 兼容模式 | How PCIe devices are shown to the system in ACPI mode. | Auto | Leave it. Try **Single Device** when a system other than Windows does not see the NVMe drive. |
| **NVMe in Windows**<br>Windows 中的 NVMe | Whether Windows sees an NVMe drive. Linux and the firmware always do. | Enabled | Windows freezes at start with a drive in the slot, because it has no NVMe driver for this board or an update replaced it: **Disabled**, start Windows, install the woa-rockchip driver, then **Enabled**. Keep it enabled when Windows is on the NVMe drive. |
| **Windows graphics driver**<br>Windows 使用显卡驱动 | Whether Windows uses the graphics driver (wddm-mali) or its own basic display driver. Linux is not affected. | On | Windows hangs or shows nothing because of the graphics driver: **Off**, start Windows, update or remove the driver, then **On**. **Off, next start only** goes back to **On** by itself. While it is off there is one resolution and no 3D, and the monitor does not switch off. |
| **NPU (experimental)**<br>NPU（实验性） | Turns on the AI processor for the Windows NPU driver. | Enabled | Disable it if you do not use the NPU and want to save power. |
| **NPU Clock**<br>NPU 时钟 | The highest NPU clock a Windows driver may use. | 1 GHz | Set **750 MHz** when the board gets too hot during AI work. |
| **Video decoder (experimental)**<br>视频解码器（实验性） | Turns on the video decoder for the Windows driver. | Disabled | You installed the decoder driver of woa-rockchip. |
| **eMMC HS200 in Windows (experimental)**<br>Windows 下的 eMMC HS200（实验性） | Lets Windows run the eMMC in its fast mode. | Disabled | Only for a test, after a backup. Set it back when Windows does not start or reports disk errors. |
| **Hibernation (experimental)**<br>休眠（实验性） | Gives Windows the table it needs for hibernation and Fast Startup. | Disabled | Leave it off; not tested yet. Keep hibernation and Fast Startup off in Windows too. |
| **Hardware watchdog (experimental)**<br>硬件看门狗（实验性） | Restarts the board when Windows hangs for about 3 minutes. | Disabled | The board runs unattended and must come back by itself. |
| **Video encoder (experimental)**<br>视频编码器（实验性） | Turns on the video encoder for a Windows test driver. | Disabled | You use the encoder driver of woa-rockchip. |
| **CPU Frequency Scaling**<br>CPU 频率调节 | Lets Windows lower the CPU clock when idle and when hot. | Disabled | You want a cooler, quieter board under Windows. |
| **Thermal Sensor Driver**<br>温度驱动 | Windows reads the temperature through the rktsadc driver. | Disabled | Only after that driver is installed. Disable it before you install Windows again, or Windows loses its shutdown at 105 C. |
| **GPU Thermal Throttling**<br>GPU 温度降频 | Above 85 C Windows asks the GPU driver to slow down. | Disabled | The board gets hot in games. Needs a wddm-mali driver with `GpuDvfs` 1 or 2. |
| **Compatibility Mode**<br>兼容模式 | Which device tree Linux gets: **Mainline** for normal kernels, **Vendor** for Rockchip's 6.1 kernel. | Mainline (fixed) | It cannot be changed: this firmware has the **Mainline** tree only. |
| **Force UEFI GOP Display**<br>强制使用 UEFI GOP 显示 | Linux keeps the firmware's picture and does not drive the screen itself. | Disabled | Linux starts but the screen goes black: an older kernel without a driver for it. Slower, without a choice of resolution. |
| **Support DTB override & overlays**<br>支持替换 DTB 和 overlay | Loads a device tree and overlays from the disk instead of the built-in one. | Disabled | You need an overlay, or a device tree of your own, for Linux. |
| **Firmware Fix-ups**<br>固件修正 | Applies the firmware's corrections to the device tree you load. Shown only with the option above. | Enabled | Disable it if your device tree must stay exactly as it is. |
| **Preferred Base DTB Path**, **Preferred Overlays Path**<br>首选基础 DTB 路径、首选 overlay 路径 | The folder or file to look for first. Shown only with the option two rows up. | empty | Your files are not in `\dtb` or `\dtb\overlays`. |

### Platform Configuration > Cooling Fan

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Fan Mode**<br>风扇模式 | **Always on** is full speed. **Performance**, **Balanced** and **Quiet** let Windows switch the fan on at 50, 60 or 70 C. **Off** keeps it off. | Always on | The fan is too loud under Windows: **Balanced**. **Off** only with a large heatsink. Linux controls the fan itself. |

### Platform Configuration > Debug Serial Port

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Baud Rate**<br>波特率 | The speed of the serial console. | 1500000 | Your adapter cannot do 1500000. Remember the new value: the serial menu needs it. |

### Boot Maintenance Manager

| Option | What it does | When to use it |
|---|---|---|
| **Advanced Boot Options**<br>高级启动选项 | Add, delete and reorder boot entries. | An entry is missing or in the wrong place. |
| **Boot From File**<br>从文件启动 | Starts one EFI file from a disk, once. | A system is on the disk but not in **Boot Manager**. |
| **Set Boot Next Value**<br>设置下次启动项 | The entry for the next start only. | You want another system once, after a restart. |
| **Set Time Out Value**<br>设置超时时间 | How long the logo waits for a key. The default is 5 seconds. | You miss the moment to enter the menu. The list of systems has its own time in **Boot Settings**. |
| **Boot Discovery Policy**<br>启动设备发现策略 | Which devices the firmware looks for at start. The default is **Connect All Devices**. | Leave it. With less, a system or a USB keyboard may not be found. |
| **Driver Options**<br>驱动程序选项 | Loads extra EFI drivers at start. | Leave it. |
| **Console Options**<br>控制台选项 | Where the menu is shown and which keyboards it reads. | Leave it: a wrong value leaves you without a menu. |

### Device Manager > Network Stack Configuration

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Network Stack**<br>网络协议栈 | The network inside the firmware. The network of Windows and Linux is not affected. | on | Disable it for a faster start if you never start from the network. |
| **IPv4 Stack**<br>IPv4 协议栈 | IPv4 for starting from the network. | on | Leave it. |
| **IPv6 Stack**<br>IPv6 协议栈 | IPv6 for starting from the network. | on | Your boot server uses IPv6. |
| **PXE Boot**<br>PXE 启动 | Starting from a PXE server in your network. | off | You have a PXE server. |
| **HTTP Boot**<br>HTTP 启动 | Starting from a web address. | off | You have an HTTP boot server. |

### Device Manager > Debug Report

| Option | What it does | When to use it |
|---|---|---|
| **Save Debug Report with All Setup Pages**<br>保存调试报告（含全部设置页面） | Saves the log, hardware information and a picture of every page to a USB stick. Takes a minute or two. | You report a problem. Do not press anything while it runs. |
| **Save Debug Report without Setup Pages**<br>保存调试报告（不含设置页面） | The same without the pictures, at once. | You report a problem and the pages do not matter. |

### Device Manager, other pages

| Option | What it does | When to use it |
|---|---|---|
| **EFI Memory Attribute Protocol**<br>EFI 内存属性协议 | A memory protection interface for boot loaders. On by default. | An older Linux stops at start with "Synchronous Exception": untick **Enable Protocol**. |
| **RAM Disk Configuration**<br>RAM 盘配置 | Makes a disk in memory; it is gone after a restart. | For tests only. |
| **Network Device List**<br>网络设备列表 | Addresses, VLAN and HTTP boot address of each network port. | You start from the network and need a fixed address. |
| **TLS Auth Configuration**<br>TLS 认证配置 | Certificates for starting from an https address. | You start over https. |
| **iSCSI Configuration**<br>iSCSI 配置 | Starting from an iSCSI network disk. | You have an iSCSI server. |

<!-- /menu:options -->

## More

- [README](../README.md): loading device trees and overlays, updating the firmware, troubleshooting
