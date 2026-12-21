# NSFW-Zip 开发指南

NSFW-Zip 是基于 7-Zip 26.06 的 Windows x64 桌面程序。本文介绍修改入口和验证流程。搭建环境、依赖版本、离线缓存及完整命令见 [构建和测试](docs/Build.md)。首次参与请先读 [协作约定](AGENTS.md)。

## 快速开始

在 Windows 10 x64 或更高版本上准备 Visual Studio 2022 C++ Build Tools、Windows SDK 和 PowerShell 7。在仓库根目录运行以下命令，先启动具有独立配置的便携版。

```powershell
.\scripts\build-desktop.ps1 -Portable
& .\dist\NSFW-Zip-x64-Portable\NSFW-Zip.exe
```

不带 `-Portable` 时生成安装版所用程序，路径为 `dist\NSFW-Zip-x64`。此命令不执行安装。构建脚本把 `C`、`CPP` 和 `Asm` 复制到 `build` 下的独立目录，使用上游 NMAKE 工程编译。请修改仓库内源文件，构建副本中的编辑不会带到下一次构建。

如编译失败，在脚本打印的构建目录里找对应的 `*.log`。先处理最早的编译器或链接器错误。完整构建成功后，目录内的 `app` 和 `SHA256.csv` 供打包脚本校验使用。

## 源码入口

下表中以 `UI/` 开头的路径位于 `CPP/7zip/`。

| 改动方向 | 先读这些文件 | 需要同时考虑 |
| --- | --- | --- |
| 版本、程序名和注册标识 | `C/NsfwZip.h` | 桌面版本与上游编解码器版本分开维护 |
| 文件管理器及打开文件 | `UI/FileManager/FM.cpp`、`PanelItemOpen.cpp` | 外部查看器、嵌套包和临时文件生命周期 |
| 解压方式与批处理 | `UI/Common/PlanMode.h`、`UI/GUI/PlannedExtract.cpp`、`Batch.cpp` | 默认和删除变体、路径冲突、分卷及失败后的源文件 |
| 批量任务窗口 | `UI/GUI/BatchView.cpp`、`ExtractGUI.cpp`、`UI/Common/Extract.cpp`、`UI/FileManager/ProgressDialog2.cpp` | 任务统计、源文件状态、跳过与重试、共享进度窗口 |
| 编码、密码、选项 | `UI/FileManager/Desktop.cpp`、`Vault.cpp`、`PasswordDialog.cpp`、`OptionsDialog.cpp` | 资源文件 `DesktopPages.rc` 和 `DesktopRes.h`、双语显示和便携配置 |
| 两级菜单 | `UI/Explorer/MenuLayout.h`、`ContextMenu.cpp`、`UI/FileManager/MenuPage.cpp` | 旧布局迁移、启用位、分隔线和命令编号 |
| 右键预览 | `UI/Common/ArchivePreview.h`、`UI/FileManager/ArchivePreview.cpp`、`UI/Explorer/ContextMenu.cpp` | 共享内存布局、调用方校验、读取超时 |
| 看图和缩略图 | `UI/FileManager/ImagePreview.cpp`、`Thumbnails.cpp`、`Panel.cpp`、`PanelListNotify.cpp` | 原版文件关联、Honeyview、视图切换及密码会话 |
| 安装、便携与打包 | `packaging/NSFW-Zip.nsi`、`CPP/Windows/PortableSettings.h`、`scripts/build-release.ps1` | 外壳 DLL 占用、卸载归属、隔离设置和发行文件 |

为文件管理器增加编译单元时，同步检查 `UI/FileManager/FM.mak`。对照上游可用 `git diff 26.06 -- <路径>`，仅有 GitHub 源码归档时没有本地标签历史。

## 关键行为

### 解压

自动解压使用 `--auto`。四个重命名入口依次为 `--rename`、`--rename-collapse`、`--rename-merge`、`--rename-all`。[README](README.md) 提供同一组文件的输出示例。调整规划逻辑时同时验证空目录、单个散文件、多级目录内只有一个文件、同名文件和不安全路径。

批量提取在 `NSFWZIP_PLANNER` 下接入原进度窗口。单包、测试和哈希操作沿用原流程。`Batch.cpp` 继续负责分卷、校验和删除。任务表根据首卷名称预分组，再按引擎实际打开的卷合并，不能用预分组决定删除范围。工作线程记录结果，窗口线程通过快照和虚拟列表显示，避免跨线程操作控件。总进度按本轮输入大小计算，当前包进度根据引擎报告折算。

任务视图保留原始索引到可见行的映射。筛选实时更新，保留仍可见的选择，整批统计、复制失败列表和重试范围独立于视图。删除失败出现在异常列表，且不计入提取失败。筛选状态只在本批次有效。

重试在上一轮线程退出后重建进度窗口和回调状态，清除本轮密码。保留原始输入索引以维持分卷查找和源文件保护，只调度失败和跳过的包。删除失败单独记录，禁止因此重跑成功的提取。任务只在当前进程内保留。

### 预览与查看器

1. 外壳扩展通过 `--menu-preview` 启动独立的元数据读取进程。当前等待上限为 350 毫秒。`ContextMenu.cpp` 在外壳进程内保留最多 16 条成功的目录预览，生成后 30 秒失效。缓存命中和写入前检查路径、文件标识、大小、修改时间及预览设置和文件名编码。锁内只处理内存数据，避免等待子进程时阻塞其他菜单。更改共享结构时同步修改读写端和映射名称版本，避免升级期间已加载的旧 DLL 误读新数据。
2. 安装程序调用 `NSFW-Zip.exe --detect-honeyview`。退出码 0 表示找到了有效程序。安装器把检测结果写到 `HoneyviewDetected`。选项页明确保存的 `UseHoneyview` 优先。首次运行的便携版沿用文件关联。
3. 双击图片时，原版方式临时提取选中的文件。Honeyview 可直接读取支持的压缩包，无法直读时需先询问是否临时提取。只在 Honeyview 中输入的密码无法解锁文件管理器的缩略图。
4. 大图标模式复用独立的后台读取器，避免与主面板争用流位置。优先按包内索引合并当前屏幕的请求，便于固实包共享解压过程。完成一张即可显示，空闲时预读前后各一屏，页面不再重叠时取消过期请求。Windows 图像组件优先取足够大的内嵌缩略图，并按 EXIF 方向变换。缩略图槽按 80 MiB 像素预算和数量上限复用，实际进程内存还包括解码器和系统控件。
5. Ctrl 加滚轮按 16、32、64、128、256 逻辑像素切换，设置项为 `ThumbnailSize`，初始 64。切换到详情时暂停读取，同一面板保留 30 秒。离开目录或改变尺寸时释放旧状态。检查加密解锁、快速滚动和关闭后源文件占用。

### 右键预览的排序与绘制

- 树形模式按深度、父路径和自然名称排序保留前 N 项，每个父目录内文件夹优先。对入选路径再按树形顺序排序，避免深层图片挤掉根目录项目。元数据读取器只保留有限候选。关闭树形时保留原有平铺及单目录展示规则。
- V3 共享内存在 V2 末尾增加逐行深度。升级期间读取器仍可按 V2 的缓冲区大小响应旧扩展，新的整块绘制需等系统加载新 DLL。
- 每个菜单层级的预览只占一个打开命令。`IContextMenu2/3` 处理本扩展的测量和绘制消息，按系统字体和实际行数确定高度。图标和文字一起缩进，使用 `DrawIconEx` 保留透明通道和遮罩，避免直接取颜色位图产生黑框。悬停色取自 Windows 系统高亮色。
- `tests/shell-layout.cpp` 在内存中绘制常规和选中两种状态，逐像素对比系统图标。`tests/test-preview.py` 检查层级名额、缩进、双层菜单及旧映射边界，`tests/test-batch.py` 验证预览命令打开选中压缩包。

## 测试矩阵

需要 GUI 的测试在交互桌面中串行运行。先按 [依赖准备和验收步骤](docs/Build.md#验证) 准备 Python 测试环境。需要两个版本的测试先各编译一次。

| 修改范围 | 推荐命令或入口 | 重点检查 |
| --- | --- | --- |
| 右键、看图、缩略图 | `.\scripts\test-preview.ps1` | 树形与数量限制、缓存命中和失效、图片像素、加密、缩放与持久化 |
| 安装器和便携设置 | `.\scripts\test-release.ps1` | 独立注册表、模拟重启、升级与卸载、文件关联 |
| 批量解压和菜单 | `.\scripts\test-batch.ps1 -Portable` | 两级菜单、分卷、目标和删除、混合结果、实时筛选、选中行映射及选择性重试 |
| 删除与异常恢复 | `.\scripts\test-batch.ps1 -Portable -Faults` | 磁盘空间、回收失败及部分分卷失败 |
| 解压、密码、加密输出 | `tests/test-extraction.py`、`test-credentials.py`、`test-encrypted-output.py` | 遵循下方隔离命令 |
| 引擎与插件 | `.\scripts\test-plugins.ps1` | 准备对应 26.06 上游源码归档后再运行 |

```powershell
$previous = $env:NSFW_TEST_PORTABLE
try {
    $env:NSFW_TEST_PORTABLE = '1'
    foreach ($case in 'extraction','credentials','encrypted-output') {
        python -X utf8 "tests/test-$case.py"
        if ($LASTEXITCODE) { throw "$case failed" }
    }
} finally {
    $env:NSFW_TEST_PORTABLE = $previous
}
```

预览自动化使用查看器替身，双击测试在专用构建中拦截最终的外部启动。验证具体 Honeyview 版本的翻页、全屏或密码弹窗时，还需用自制样本做实际查看器测试。安装测试使用隔离的实验版，重启请求只写入测试标记。

## 开发状态

1.2.0 相对 v1.1.0 的改动见[版本说明](docs/Release-1.2.0.md)。

- 1.2.0 本地试用包通过完整性和载荷比对，安装程序、文件管理器、解压程序及外壳扩展的版本均为 1.2.0。从便携 ZIP 解出的程序通过混合批次筛选、选择性重试和分卷删除异常测试。安装包仅解开验证，未在现有系统上执行安装。
- 预览修订版从打包后的便携版复测了 45 个 ZIP 和 1 个 7z，检查分层选取、可见行顺序、缩进、按行高度及两种背景下的图标像素。已验证打开命令和旧版 V2 扩展与新读取器组合。绘制测试使用独立菜单宿主，未在日常使用的资源管理器中安装并手测。
- 已验证普通及便携 x64 构建。使用隔离便携配置验证解压、密码、加密输出、批处理和故障模拟。预览测试覆盖 650 张图片的快速翻页、五档缩放、方向标记为 6 的 TIFF、加密图片和重试解锁。菜单探针在同一进程中检查缓存命中、改写、同大小同时间替换、设置变化和超时。设置 `NSFW_PREVIEW_TTL=1` 后运行预览测试可包含 30 秒到期用例。
- 批量测试覆盖运行中筛选、切换前后统计与选择、分卷合并、跳过密码后重试、删除失败不重试。复制和打开目录仅检查了按钮状态，未操作系统剪贴板或启动真实资源管理器。尚未做大型固实包速度对照、多屏不同 DPI 和真实安装升级验收。

## 发布流程

1. 修改 `C/NsfwZip.h` 的版本字符串和数字字段，同步 README、使用说明及 `docs/Release-<版本号>.md`。记录需要用户了解的兼容性变化。
2. 完成验证后提交本次发布内容。检查 `git status --short` 和 `git rev-parse HEAD`，核对远端分支、标签与已有 Release，确认没有版本冲突。
3. 用 `git config --get nsfwzip.releaseRoot` 查看本机输出目录。未配置时默认为 `dist`。运行 `.\scripts\build-release.ps1` 从当前提交全量构建。只需要本地试用包时使用 `-BinaryOnly`。
4. 核对输出目录中的安装程序、便携 ZIP 和校验清单。逐项运行 `Get-FileHash -Algorithm SHA256` 校验，测试便携包完整性，并确认两个程序包中的可执行文件与本次构建一致。
5. 经授权后把 `main` 和指向本次提交的 `v<版本号>` 标签推送至目标仓库。使用该标签创建 GitHub Release，上传三个附件。GitHub 自动生成两种源码归档，保留 v1.0.0 的历史附件。
6. 发布后核对远端提交、标签指向、Release 可见性、下载链接和附件摘要。GitHub Actions 的手动构建只做验证，不会自动发布。
