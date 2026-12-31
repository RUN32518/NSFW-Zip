# 构建和测试 NSFW-Zip

## 从源码包构建

从 [GitHub Releases](https://github.com/RUN32518/NSFW-Zip/releases) 打开所需版本，在 **Assets** 中下载 **Source code (zip)** 或 **Source code (tar.gz)**。归档包含对应标签的源码、构建脚本和测试。

在 Windows x64 上安装 Visual Studio 2022 C++ Build Tools（含 MSVC x64 和 Windows SDK）与 PowerShell 7。将源码包完整解压到较短的可写路径，在包含 `C`、`CPP`、`scripts` 的根目录运行。

```powershell
.\scripts\build-release.ps1 -BinaryOnly
```

脚本建立独立的安装版和便携版源码副本，分别调用上游 NMAKE 工程。初次构建需要联网取得 7-Zip 26.06 语言与帮助资源、NSIS 3.13，脚本校验下载文件的 SHA-256。已有校验通过的 `build\7z2606-x64.exe` 和 `build\nsis-3.13.zip` 时可复用本地文件。结果位于 `dist\NSFW-Zip-v<版本号>-local`。

## 从 Git 构建发行包

在干净的 Git 检出目录运行 `.\scripts\build-release.ps1`。正式构建前先提交本次发行的所有改动。`-ReuseBuild` 只用于代码、资源、工具链均未变化的已验证构建。程序源文件变化后请完整重编译。

发布时，将 `v<版本号>` 标签指向本次构建使用的提交，推送该标签并在 GitHub 上选择它创建 Release。手动上传以下三个附件。

- `NSFW-Zip-v<版本号>-x64.exe`
- `NSFW-Zip-v<版本号>-x64-Portable.zip`
- `SHA256SUMS.txt`，只列出上述两个程序包的 SHA-256 校验值。

GitHub 会根据标签生成 ZIP 和 tar.gz 源码下载链接。发布后请核对这两个链接。v1.0.0 保留原来的独立源码包和三项校验记录。若目标目录已包含同版本的独立源码包，脚本会停止写入，避免覆盖原有发布文件。

正式发行包默认写入 `dist\NSFW-Zip-v<版本号>`。可在当前仓库运行 `git config --local nsfwzip.releaseRoot "D:\Releases\NSFW-Zip"` 指定本机的发行目录，脚本会在其中为每个版本单独建一个文件夹。该设置不影响 `-BinaryOnly`、`-Lab` 或其他人的检出目录。运行 `git config --local --unset nsfwzip.releaseRoot` 可恢复默认路径。

项目保留上游的 `26.06` 基线。桌面产品版本在 `C/NsfwZip.h`，引擎仍保留上游版本。GitHub 工作流仅限手动触发，构建后核验哈希和压缩往返，不自动发布。

## 验证

GUI 测试需要交互式 Windows 会话。串行运行，测试期间避免手动修改日常配置，以便判断本机配置是否发生意外变化。工作目录与合成数据在 `build`。大规模性能测试需要额外磁盘空间。首次使用 Python 3.14 x64 时在仓库根目录准备依赖。

```powershell
python -m pip install --target build\fixtures-lib pyzipper==0.4.0 py7zr==1.1.4 psutil
$pkg = (Invoke-RestMethod 'https://pypi.org/pypi/rarfile/4.2/json').urls | Where-Object packagetype -eq sdist
Invoke-WebRequest -Uri $pkg.url -OutFile build\rarfile-4.2.tar.gz
```

先运行一次完整构建。以下命令用新复制的便携程序及独立的配置文件验证解压、密码、删除、菜单与故障处理。遇到失败应停下并检查输出。未提供 RAR 样本时需单独记录跳过项。

```powershell
python -X utf8 tests/test-isolation.py
if ($LASTEXITCODE) { throw 'Isolation checks failed' }
foreach ($case in 'extraction','credentials','encrypted-output') {
    python -X utf8 "tests/test-$case.py"
    if ($LASTEXITCODE) { throw "$case failed" }
}
.\scripts\test-batch.ps1
.\scripts\test-batch.ps1 -Faults
```

故障测试仅改动副本。模拟磁盘空间不足、第二卷删除失败和回收站不可用。不要将故障构建用于日常文件。批量测试始终运行便携副本，保留旧参数 -Portable 兼容现有命令。不要设置 NSFW_APP 指向日常安装。缺少测试副本、隔离标记或配置文件无法创建时先排查隔离环境。

从固定的 26.06 标签生成独立的对照程序，先编译基线，再编译专用测试界面。中英文窗口只切换副本的语言。安装测试将卸载记录、关联、开始菜单及密码样本重定向到隔离位置。测试中的安装程序仅用于该测试目录。测试版用隔离注册表中的标记模拟重启请求。打包脚本会检查预处理后的 NSIS 脚本，确保测试版不包含重启指令。

```powershell
.\scripts\build-baseline.ps1 -WithResources
.\scripts\build-test-upstream.ps1
.\scripts\test-baseline.ps1
.\scripts\test-release.ps1
.\scripts\test-desktop.ps1
.\scripts\test-desktop-tools.ps1
python -X utf8 tests/benchmark-release.py
```

运行 `.\scripts\test-plugins.ps1` 时优先验证 build 目录内的 7z2606-src.7z，缺少时使用相同版本的固定 Git 提交。两个版本都验证命令行，图形界面只运行专用便携副本。测试插件只出现在临时目录。

### 从 1.4.0 升级到 1.4.1

先按上文准备 7-Zip 26.06 基线并重新构建普通版和便携版。在已配置发行目录的仓库中，从 1.4.0 正式包验证当前维护版升级。

```powershell
$releaseRoot = git config --local --get nsfwzip.releaseRoot
$previous = Join-Path $releaseRoot 'NSFW-Zip-v1.4.0\NSFW-Zip-v1.4.0-x64.exe'
.\scripts\test-release.ps1 -PreviousSetup $previous
```

脚本先核对旧安装包的固定 SHA-256，只解开其中的程序文件。两个版本用相同的安装脚本生成隔离向导，使用临时安装目录、独立测试注册表路径和模拟重启标记。旧扩展保持加载，升级后检查文件内容、卸载信息、关联、选项和模拟密码库。未指定旧包时只测当前版本的安装、修复及卸载。安装向导的查看器检测在加载用户配置前退出，便携程序用独立配置测试。不要直接运行正式安装包做无人值守验收。

测试会先确认 1.4.1 的文件管理器和解压程序均与 1.4.0 不同，再逐文件核对升级前后的安装目录及卸载信息中的版本号。后续变更目标版本时，同步更新 `scripts/build-release.ps1` 和 `tests/test-setup.py` 中的版本对应关系并复测。

### 1.2.0 升级到 1.3.0

历史复测使用 1.3.0 源码和构建，按上节步骤将旧包路径换成 `NSFW-Zip-v1.2.0\NSFW-Zip-v1.2.0-x64.exe`。不同目标版本的旧包不能混用。

## 预览测试

先执行 `.\scripts\build-desktop.ps1 -Portable`，再运行 `.\scripts\test-preview.ps1`。脚本使用隔离的便携配置和自动生成的样本，检查右键菜单、图标、排序、加密文件名和异常压缩包。图片测试在独立的源码副本中运行，检查 ZIP、固实 7z 和加密 7z 的临时图片内容、重名和起始位置。它不会注册扩展或启动外部查看器。

缩略图测试使用独立的便携配置，在交互桌面运行。脚本核对选项、右下角按钮、图像像素、翻页、错误密码、取消和重新解锁。双击用例仅在测试副本中拦截启动外部程序的步骤。

图片测试使用隔离的查看器替身，验证直读时只传递压缩包和图片路径，没有生成临时图片目录。手动测试可自行生成包含 1.jpg、2.png、10.bmp、nested/5.png 和说明.txt 的压缩包，分别使用 ZIP 传统加密、ZIP AES-256、7z 内容加密和 7z 文件名加密。在预览选项中选中 Honeyview，双击 2.png，在 Honeyview 中输入样本密码，向后翻两张应看到 10.bmp 和 nested/5.png。
