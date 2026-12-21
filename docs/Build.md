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

GUI 测试需要交互式 Windows 会话。建议使用独立测试账户，先关闭正在运行的副本。工作目录与合成数据在 `build`。大规模性能测试需要额外磁盘空间。首次使用 Python 3.14 x64 时在仓库根目录准备依赖。

```powershell
python -m pip install --target build\fixtures-lib pyzipper==0.4.0 py7zr==1.1.4 psutil
$pkg = (Invoke-RestMethod 'https://pypi.org/pypi/rarfile/4.2/json').urls | Where-Object packagetype -eq sdist
Invoke-WebRequest -Uri $pkg.url -OutFile build\rarfile-4.2.tar.gz
```

先运行一次完整构建。以下命令用新复制的便携程序及独立的配置文件验证解压、密码、删除、菜单与故障处理。遇到失败应停下并检查输出。未提供 RAR 样本时需单独记录跳过项。

```powershell
$env:NSFW_TEST_PORTABLE = '1'
try {
    foreach ($test in 'extraction','credentials','encrypted-output') {
        python -X utf8 "tests/test-$test.py"
        if ($LASTEXITCODE) { throw "$test failed" }
    }
} finally {
    Remove-Item Env:NSFW_TEST_PORTABLE -ErrorAction SilentlyContinue
}
.\scripts\test-batch.ps1 -Portable
.\scripts\test-batch.ps1 -Portable -Faults
```

故障测试仅改动副本。模拟磁盘空间不足、第二卷删除失败和回收站不可用。不要将故障构建用于日常文件。未指定便携模式的传统脚本会写入当前用户的测试设置，包括永久删除选项，只应在独立账户使用。

完整 Git 仓库可从原版标签建立对照程序。桌面测试会打开中英文窗口并临时切换设置。安装测试将卸载记录、关联、开始菜单及密码样本重定向到隔离位置。测试中的安装程序仅用于该测试目录。测试版用隔离注册表中的标记模拟重启请求。打包脚本会检查预处理后的 NSIS 脚本，确保测试版不包含重启指令。

```powershell
.\scripts\build-baseline.ps1 -WithResources
.\scripts\test-baseline.ps1
.\scripts\test-release.ps1
.\scripts\test-desktop.ps1
.\scripts\test-desktop.ps1 -Original .\dist\7zip-26.06-x64
python -X utf8 tests/benchmark-release.py
```

插件测试另需 [上游 26.06 源码归档](https://github.com/ip7z/7zip/releases/tag/26.06) 中的 `7z2606-src.7z`，放在 `build` 后执行 `.\scripts\test-plugins.ps1`。脚本先验证固定哈希，再在临时目录编译测试格式及方法，测试插件不会打入发行包。

## 预览测试

先执行 `.\scripts\build-desktop.ps1 -Portable`，再运行 `.\scripts\test-preview.ps1`。脚本使用隔离的便携配置和自动生成的样本，检查右键菜单、图标、排序、加密文件名和异常压缩包。图片测试在独立的源码副本中运行，检查 ZIP、固实 7z 和加密 7z 的临时图片内容、重名和起始位置。它不会注册扩展或启动外部查看器。

缩略图测试使用独立的便携配置，在交互桌面运行。脚本核对选项、右下角按钮、图像像素、翻页、错误密码、取消和重新解锁。双击用例仅在测试副本中拦截启动外部程序的步骤。

图片测试使用隔离的查看器替身，验证直读时只传递压缩包和图片路径，没有生成临时图片目录。手动测试可自行生成包含 1.jpg、2.png、10.bmp、nested/5.png 和说明.txt 的压缩包，分别使用 ZIP 传统加密、ZIP AES-256、7z 内容加密和 7z 文件名加密。在预览选项中选中 Honeyview，双击 2.png，在 Honeyview 中输入样本密码，向后翻两张应看到 10.bmp 和 nested/5.png。
