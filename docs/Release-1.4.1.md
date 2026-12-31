# NSFW-Zip 1.4.1

**Windows x64 · 简体中文 / English · 基于 7-Zip 26.06**

## 相比 1.4.0 的变化

### 解压与文件保护

- 解压确认窗口和右键菜单会写明「移至回收站」或「永久删除」。任务开始后修改设置，只影响新任务。回收失败时保留源文件。
- 修复分卷编号从 9 到 10、99 到 100 等情况下的分组和首卷提示。删除范围仅限引擎实际打开并确认属于本组的分卷。
- 写入中断时会说明输出目录和完成范围，并保留源包。恢复原文件时若同一路径已有新文件，会保留新文件并提示原文件的备份位置。
- 批量列表和详情会在原状态旁标记「已指定密码」，等待指定密码的时间不再计入后续任务用时。「仅显示异常任务」和「复制异常列表」都包含解压失败、跳过和源包删除失败。重试会略过已经成功解压的包。

### 密码与设置

- 多个窗口同时编辑密码库时，旧列表无法覆盖新记录。下拉列表过期会提示重新选择。切换记录或关闭窗口前，可以保存、继续编辑或放弃更改。
- 修复双面板及嵌套压缩包中密码提示、ZIP 密码编码和缩略图解锁跟错压缩包的问题。
- 常规、预览和编码设置先校验整页。写入失败时尝试恢复原值，恢复不完整会明确提示。

### 搜索与浏览

- 大包搜索减少重复刷新，中文输入法组词期间暂缓筛选。状态栏显示搜索进度、匹配和选中数量，空目录与无匹配结果有不同提示。
- 改善窄面板布局和 Tab、Shift+Tab、Enter、Esc 操作。关闭搜索后保留浏览位置和选区，定位同路径重名文件时能区分具体条目。
- 已在第一个或最后一个压缩包，或没有其他可切换的压缩包时，状态栏会短暂提示。

### 预览与看图

- 大包解压预览改为后台读取、分批显示。修改路径、模式或过滤条件时尽量保留展开状态和选择。比较重名图片时，确认大小不同后即可显示结论，无需等图片加载。
- 修复高分辨率窗口中部分可见图片缺少缩略图的问题。将鼠标停在图片上可查看加载状态、未解锁或加载失败等原因。
- Honeyview 需要临时提取时，确认窗口会说明图片数量、预计空间、明文暂存和清理时机。默认取消。

## 升级与使用提示

安装版请先结束任务并退出程序，再覆盖安装到原目录。资源管理器可能在下次登录后才使用新菜单。更新便携版时请保留原有的 `Config` 目录。大型预览取消时可能需要等待当前读取结束。解压预览只读，正式解压仍会复查目标文件。

## English · Changes since 1.4.0

- **Extraction and file safety** — The confirmation dialog and context menu identify the deletion method. Each batch and its retries keep that choice. Volume grouping handles changes in digit count. If a write fails, the source archive is kept and the dialog reports the output location, progress and any backup that could not be restored.
- **Batch tasks** — Password assignments appear alongside the task status. Later tasks exclude time spent waiting for the assignment dialog. The issue filter and copied list include extraction failures, skipped tasks and source deletion failures. Retrying skips successful extractions.
- **Passwords and settings** — Concurrent edits can no longer silently replace a newer password list. Stale selections require a new choice, and the manager protects unsaved edits. Password prompts, ZIP password encoding and thumbnail unlocking follow the active archive in each pane. Settings pages validate all fields before saving and report incomplete recovery.
- **Search and navigation** — Large searches refresh less often and wait for text composition to finish. Search now provides clearer counts, empty states, keyboard navigation and narrow layouts. Closing search restores the previous view position and selection, including duplicate paths. The status bar indicates when there is no adjacent archive.
- **Previews and images** — Extraction previews load in the background and preserve tree selections where possible. Image comparisons can report a size difference before the previews finish loading. More visible thumbnails load in large windows, with status details on hover. Honeyview prompts explain how many images will be extracted, the space required and when temporary plaintext files are removed.

Finish active tasks and close the app before upgrading in place. Explorer may retain the old menu until the next sign-in. Keep the existing `Config` folder when updating a portable copy. Cancelling a large preview may wait for an active read to finish. Extraction rechecks the destination after preview.
