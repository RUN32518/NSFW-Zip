# NSFW-Zip 1.0.0 的可选解压插件

本页记录 Windows 10 x64 上的兼容性测试。插件来自 [TC4Shell 作者的插件目录](https://www.tc4shell.com/en/7zip/)，由用户按需选装。正式版中没有这些第三方 DLL。

## 先看文件类型

普通 ZIP、7z、RAR、LZH、ISO、XZ 和独立的 `.zst` 已有内置解压支持。若遇到特殊算法压缩的 7z、单独的 `.br` 或 `.lz4`，建议先看 Modern7z。若需要查看 Electron 应用资源，可选 Asar7z。具体兼容性取决于插件版本、文件结构和压缩方法。

| 插件和作者页面 | 本次验证通过的样本 | 安装文件 |
| --- | --- | --- |
| [Modern7z](https://www.tc4shell.com/en/7zip/modern7z/) 1.9.2 | `.br`、`.lz4`、`.lz5`、`.liz`、`.jsonlz4`，以及使用 LZ4、Brotli、Zstandard 方法的 7z 包 | 将压缩包中 `64` 文件夹**里面的全部内容**复制到 `Codecs`，保留子目录 |
| [Asar7z](https://www.tc4shell.com/en/7zip/asar/) 1.5 | Electron 的 `.asar` 资源包 | `Formats/Asar.64.dll` |
| [Iso7z](https://www.tc4shell.com/en/7zip/iso7z/) 1.8.7 | CSO 压缩镜像和 CUE/BIN 组合。请将配套文件放在一起 | `Formats/Iso7z.64.dll` |
| [eDecoder](https://www.tc4shell.com/en/7zip/edecoder/) 1.20.8 | 提取 `.eml` 邮件附件和 `.mhtml` 网页内嵌资源 | `Formats/eDecoder.64.dll` |
| [Lzip7z](https://www.tc4shell.com/en/7zip/lzip/) 1.6 | `.lz`、`.tar.lz` 的外层 | 将 `Lzip.64.dll` 和 `lzip.ini` 一起放到 `Formats` |
| [Grit7z](https://www.tc4shell.com/en/7zip/grit7z/) | Chromium 的 GRIT 资源包 `.pak`。其他同扩展名的游戏包可能使用不同格式 | `Formats/Grit7z.64.dll` |
| [Py7z](https://www.tc4shell.com/en/7zip/py7z/) 1.2.1 | PyInstaller CArchive 数据样本 `.pydata`。未验证从任意 EXE 中提取 | `Formats/Py7z.64.dll` |
| [ExFat7z](https://www.tc4shell.com/en/7zip/exfat7z/) 1.1 | exFAT 文件系统镜像中的文件 | `Formats/ExFat7z.64.dll` |

## 兼容性限制

- 自动解压处理本次的 `.tar.lz4`、`.tar.br`、`.tar.lz` 样本后得到 `.tar`。再解压一次即可取出其中的文件。
- [Phar7z](https://www.tc4shell.com/en/7zip/phar7z/) 1.0 仅部分通过。单独构造的无压缩样本可提取。Deflate、BZip2 及插件自身默认打包的样本能列出文件，提取时报 `Unsupported Method`。
- [KsiZip7z](https://www.tc4shell.com/en/7zip/ksizip7z/) 1.0 能注册 KsiZip 格式。缺少合适的 KSIZIP 样本，未确认提取结果。
- Grit7z 下载页面标注 1.1，本次下载的 DLL 文件版本为 1.3.0.0。请以实际文件和兼容性测试为准。
- 本次测试中，未加插件的 NSFW-Zip 已能读取独立的 Zstandard 流、使用 Zstandard 的 ZIP 样本及 Base64 文件。使用 Zstandard 方法的 **7z 容器**另需兼容的编解码器。

## 如何安装和撤销

1. 先关闭程序。建议用新解开的便携版副本进行试用。只从可信来源获取与 7-Zip 26.06 接口兼容的 x64 版本。本次下载的插件 DLL 未带 Authenticode 签名。
2. 在包含 `NSFW-Zip.exe` 和 `7z.dll` 的目录中按表格新建 `Codecs` 或 `Formats`，复制列出的文件。不要覆盖原有的 `7z.dll`。安装版与便携版各自加载本目录的插件。
3. 在程序目录打开 PowerShell，运行 `.\7z.exe i`，检查 Libs、Formats 和 Codecs。列表中出现插件说明已加载。请再用一份已知内容的样本验证实际提取，首次测试保留源文件。
4. 撤销时关闭程序，移走该插件及其专属依赖，再重新打开程序。不要删除其他插件共用的文件。

## 测试范围

2026-12-18 使用未修改的 1.0.0 x64 便携发行包副本，在 Windows AppContainer 中对比未加载、单插件和同时加载十个插件的结果。样本包含独立构造的数据和插件生成的压缩包。十个插件共存时，另选 27 个样本分别执行普通解压和自动解压，比对输出内容 SHA-256，54 次均一致。这组复测不包含上文失败或缺少样本的情形。只验证了列出的场景，未验证所有第三方变体、文件关联、右键入口及解压后删除。
