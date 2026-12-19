# HPControl

[English](../README.md) · **简体中文** · [हिन्दी](README.hi.md) · [Español](README.es.md) · [العربية](README.ar.md) · [Français](README.fr.md) · [বাংলা](README.bn.md) · [Português](README.pt.md) · [Bahasa Indonesia](README.id.md) · [اردو](README.ur.md) · [Русский](README.ru.md)

用单面自动送稿器扫描一叠双面文件，生成可搜索的 PDF，打印前还能查看碳粉余量。HPControl 是一款独立开发的 Windows 11 x64 应用，适用于兼容的 HP 打印机和扫描仪。

**[下载安装程序](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64-Setup.exe)** · [免安装 EXE](https://github.com/beanbo/HPControl/releases/download/v1.1.0/HPControl-1.1.0-x64.exe) · [SHA256SUMS](https://github.com/beanbo/HPControl/releases/download/v1.1.0/SHA256SUMS) · [所有版本](https://github.com/beanbo/HPControl/releases/latest)

![HPControl 概览，使用示例数据展示四种碳粉的余量、纸张、页数和打印队列](../docs/images/hpcontrol-overview.png)

## 快速上手

1. 为当前用户安装，或直接运行独立的 EXE 文件。两种文件均未进行数字签名。运行前，请将文件的 SHA-256 哈希值与 `SHA256SUMS` 中的记录进行比对。
2. 先在 Windows 中添加打印机，再到 **Devices** 中选择设备。如果找不到网络打印机，请尝试 **Connect by IP**。打印需要兼容的 Windows 驱动程序。
3. 打开 **Scan → Scanner** 预览页面或导入图像。退出前请保存文件。默认情况下，关闭窗口后 HPControl 会留在系统托盘中。要彻底退出，请在托盘菜单中选择 **Quit**。

## 主要功能

- **双面扫描** — 在 **Scan → Two sides** 中先扫描正面，翻转整叠纸后扫描背面。核对第一对和最后一对页面。如有需要，可将背面逆序排列或旋转 180°。正反面页数相同后才能合并。
- **可搜索的文档** — **Scan → OCR** 使用 Windows OCR 在本机识别英文和俄文。检查建议的文件名和识别结果，再导出可搜索的 PDF、TXT 或 CSV。使用表格前请核对单元格。
- **证件和护照复印** — **Scan → ID copy** 可将证件正反面或护照的两组跨页放在一张 A4 纸上。拖动裁剪框，预览确认后再保存或打印。
- **省粉打印** — 把深色背景的截图粘贴到 **Print & queue → Economy print**。将浅色版本与原图对比后，可以直接打印或保存为 PNG。百分比表示图像的平均暗度。
- **打印机管理** — 查看碳粉余量、使用记录和低碳粉提醒。更改默认打印设置，暂停或取消打印任务。

## 快速扫描快捷键

HPControl 运行时，在任何应用中按 `Ctrl+Shift+S` 即可开始扫描。在 **Preferences → Quick scan shortcut** 中直接输入组合键，或选择 **Record** 后按下组合键，再选择 **Apply**。按 **Esc** 取消录制。关闭开关会保留组合键，**Clear** 会移除绑定，**Reset** 会恢复默认值。如果 Windows 拒绝新的组合键，原快捷键仍然有效。

![快捷键设置，包括录制、应用、清除和重置](../docs/images/hpcontrol-shortcut.png)

## 兼容性与数据

界面提供英文和俄文。OCR 需要对应的 Windows 语言组件。设备发现和状态读取已在 HP Color Laser MFP 179fnw 上验证。扫描和打印流程使用模拟扫描任务及虚拟打印机进行了测试。eSCL、WIA、耗材信息和维护功能的支持情况取决于机型和驱动程序。

设置和碳粉使用记录保存在 `%LOCALAPPDATA%\HPControl`。扫描文件默认保存在 `Pictures\HPControl Scans`。请在可信的局域网中使用本应用。部分打印机协议使用明文 HTTP。需要密码的维护操作要求使用受信任的 HTTPS 证书。HPControl 与 HP 公司无隶属关系。

[构建与测试](../BUILDING.md) · [反馈问题](https://github.com/beanbo/HPControl/issues) · [第三方声明](../THIRD-PARTY-NOTICES.txt)
