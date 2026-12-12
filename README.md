# Pixel Tensor Android 17 / 18 游戏调度与自动温控

**简体中文** | [English](README.en.md)

面向 **Pixel 10 系列（Tensor G5）**（Android 17 SDK 37 / Android 18 SDK 38）的 KernelSU 集成游戏调度与自动温控模块项目。

- **最新版本**：[v0.9.0](https://github.com/sungho-moon/pixel10proxl-android17-thermal-encore/releases/tag/v0.9.0)（正式版）
- **实机验证**：Pixel 10 Pro XL（Android 17 SDK 37 & Android 18 Beta 1 DP21）

## 核心特性

- **Encore 四域原生投票调度**：仅通过 Tensor 原生 `vote_manager/debug_min_freq` 控制 CPU（4 簇）、GPU、DSU、IRM 频率下限，配 journal 崩溃恢复、外部写入者让权（YIELD）和退出自动恢复，并支持临时解除系统默认游戏帧率限制。
- **eBPF 帧感知反馈（`fas-rs` v4.9.1 + `frame-analyzer`）**：动态解析当前 `libgui.so` ELF 导出符号（含纯 Rust ELF64 `.dynsym` 动态回退，已适配 Android 17 `0x106ce0` 与 Android 18 Beta 1 `0x16fe10`）；采用持久化 `RingBuf`/`epoll` 零热路径重映射 + ARM64 按 `ANativeWindow*` 分图层主 Surface 追踪（杜绝双图层叠加虚高），支持 `poll()` 事件驱动 + 30ms Jank 即时唤醒、自动目标帧率滞回与 3 秒切小窗宽限期。
- **轻量级关键线程护航（`ThreadEscort`）**：通过 `SYS_sched_setattr` 仅对前台游戏最活跃的 Top 3 热点线程施加带 `SCHED_FLAG_RESET_ON_FORK` 的独立哨兵值 `uclamp.min`（`257/385/513`，不与系统 ADPF 冲突），不碰频率节点、退出 100% 恢复。
- **GPU 独立负载感知 + 稳态柔性压频（`SoftUclampCap`）**：结合 GPU 实时频点独立调节 GPU 提频档位；帧率持续锁满且温度 ≥ 37°C 时柔性限制 `top-app/cpu.uclamp.max = 85`（带崩溃 Journal 自动恢复），遇掉帧或外部写入立即解除。
- **自动温控与 Metamodule 自适应**：按系统指纹自动发现并校验唯一 `thermal_info_config*.json`（保留原厂 `PollingDelay=300s` 日常零唤醒开销、保留 52°C 原厂 CPU/GPU 紧急保护，仅优化温控触发态 `PassiveDelay=5s`），支持 fail-closed 安全隔离；自动适配 Hybrid Mount `magic` 模式并在补装 KernelSU Metamodule 重启后自动解除隔离。
- **全功能 WebUI（首次打开自动弹窗选语言）**：支持 ReSukiSU / KernelSU 首次进入弹窗选择中/英及其他语言，实时查看 FPS、频率投票、温控状态与最近对局记录，提供温控档位切换（放宽 / 原厂）、单游戏 `fas-rs` 性能模式、自定义 Auto 候选帧率、关键线程护航/稳态压频开关与一键导出诊断日志。
- **低功耗日常待机**：息屏跳过 `dumpsys activity`，非游戏态 7 项频率投票归零且卸载 eBPF；支持 `/data/app` inotify 去抖事件自动登记新装游戏、对局遥测 `match-history.jsonl` 与日志自动轮转。

## 当前版本（`main`）

`main` 分支当前为 `v0.9.0` 正式版（已通过 Pixel 10 Pro XL Android 17 SDK 37 与 Android 18 Beta 1 DP21 长局实机验证，包体精简至 ~3.5 MB）：

- **Android 17 / 18（SDK 37 & 38）前瞻兼容**：模块安装、温控校验与原生控制器均已支持 SDK 37/38；`libgui.so` 动态 ELF 符号解析实机适配 Android 18 Beta 1 新偏移（`0x16fe10`）。
- **事件驱动 `poll()` + 30ms Jank 即时唤醒**：`pixel-fas-rs-bridge` 检测到掉帧 Jank 时立刻向管道冲刷快照，`pixel-control` 通过 `poll(pipefd)` 毫秒级唤醒调频；稳态保持 200ms 节流，兼顾响应与功耗。
- **轻量级关键线程护航（`ThreadEscort`）**：通过 `SYS_sched_setattr` 对前台游戏最活跃的 Top 3 线程施加 `uclamp.min`（`256/384/512`），并自动回收派生子线程继承的 `uclamp.min`，不写任何频率节点，退出 100% 恢复。
- **GPU 独立负载感知 + 稳态柔性压频（`SoftUclampCap`）**：根据 `34f00000.gpu0/cur_freq` 独立决定 GPU 提频档位；帧率持续锁满且温度 ≥ 37°C 时轻度限制 `top-app/cpu.uclamp.max = 85`，遇掉帧或外部写入立即让权恢复。
- **Hybrid Mount 自适应与 Metamodule 自动恢复**：无 VFS 内核驱动时自动切换至 `magic` 模式；补装 Metamodule 重启后自动解除 `no_metamodule` 隔离状态。
- **热路径与日常待机优化**：缓存 `gamelist.json` 与 sysfs 频点表、去除状态文件多余 `fsync`、息屏跳过 `dumpsys activity`、3 秒切小窗宽限期保活 eBPF、充电时过热降档提前至 43.5°C、支持自定义 `fas-modes.conf` / 外部 `fas-rs-targets.json` 与对局遥测 `match-history.jsonl`。
- **WebUI 全链路控制**：新增实时 FPS、温控档位一键切换（放宽/原厂）、关键线程护航与稳态压频开关、单游戏性能模式/自定义候选帧率编辑、最近对局记录与一键导出诊断日志。

历史 `0.8.5-fasrs-preview4` 基线说明：集成固定版本的上游 fas-rs 4.9.1 与 eBPF（frame-analyzer）帧采集管道，加入自动目标切换滞回（3 FPS 滞回带与 2 秒稳定确认）并保留帧缓冲。

- **实机运行表现**：已在 Pixel 10 Pro XL（Android 17 SDK 37）实机刷入并完成真实对局（三角洲行动 / 和平精英）全链路验证。`pixel-fas-rs-bridge` 通过 eBPF 稳定采帧并与主控制器闭环联动，120 FPS 目标档位下稳态帧率 118.5 ~ 119.8 FPS；集成温控自动适配 Hybrid Mount VFS 挂载，39.6°C ~ 40.5°C 下 GPU 上限释放至 921 ~ 998 MHz，CPU/GPU/DSU/IRM 四域按需梯级提升与平滑回落。
- **双速率动态轮询（Dual-rate Polling）**：游戏运行态循环休眠自适应压缩至 200ms（与 fas-rs 桥接器的 200ms 发射频率对齐），卡顿与掉帧调频响应延迟缩短 10 倍；日常待机保持 2.0 秒低频巡检，待机功耗 0 增加。
- **轻量级进程存活探针（Fast-path Validation）**：游戏运行期间优先通过 `/proc/$pid/stat` 校验进程 starttime 存活状态（<0.1ms），常规轮询省去 90% 的 dumpsys 开销；对局退出或崩溃在 200ms 内瞬间感知并恢复原厂频率。
- **CPU-GPU-DSU 协同梯级联动**：彻底修复原先 fas-rs 接管时非 CPU 节点强制归零的问题；根据 CPU 调频负载联动计算 GPU/DSU 提升阶梯，允许 GPU 自适应爬升至峰值 921 MHz，DSU 爬升至 1.84 GHz，消除高负载下的图形与内存总线瓶颈。
- **42.0°C ~ 44.5°C 软性温控削峰平滑**：在 42°C 以上柔性进入 `GAME_LITE` 能效控温模式，避免退出调度后原厂 governor 剧烈冲频触发 45.0°C 硬件强制限频断崖。
- **实时帧率看板状态**：`$C/status` 实时同步输出目标帧率 `target=` 与 eBPF 渲染帧率 `fps=`，提供全链路可观测性。
- **构建说明与源码**：参见 `src/fas-rs-bridge/README.md`。

## 最新更新与工程修复

当前构建包含以下关键优化与架构加固：

- **开机延迟动态优化**：移除历史版本固定的 25 秒写死等待，改为对频率节点接口的高频动态探测（`pixel-control probe`），系统就绪即刻启动，缩短开机等待 20+ 秒。
- **线程后端生命周期同步**：修复 WebUI 或动作按钮暂停时线程端未同步的问题，增加 `$C/pause` 监听；引入 `trap cleanup` 机制，确保任何被调控的线程在进程退出时 100% 恢复默认 uclamp 属性。
- **温控隔离状态透明化**：温控触发 fail-closed 防御性隔离时实时记录详细原因并写入 `thermal-quarantined`，同时在 WebUI / `ui-state.sh` 中增加 `thermal_status` 节点，直观展示温控运行健康度。
- **配置防损坏容错**：优化游戏列表更新机制，防止异常中断产生的 0 字节空文件导致校验崩溃。
- `0.8.4-thread-elf`：在 0.8.3 的基础上修复 Thermal OTA 重发现、候选配置歧义、游戏包名迁移转义和异常温度保护；以 Android NDK r30 重建原生组件，并通过 Pixel 10 Pro XL Android 17 实机验证。
- `0.8.2-thread-elf`：线程帧采样器改为从当前 `libgui.so` 动态解析入口和文件偏移，修复系统更新后持续 `samples=0`；解析失败时停用线程后端。源码、构建脚本和 ELF 回归测试位于 `work/guardian-build/`。
- 通用兼容性构建 `0.8.1-generic`：温控和调度合并为一个模块；安装提示中英双语。
- 安装时音量上键放宽温控（推荐），音量下键保留原厂温控；5 秒无操作默认放宽。安装前停用独立温控模块。
- Encore 目标帧率按游戏配置：WebUI 可选自动、30、60、90、120 FPS；fas-rs 后端默认以自动模式（`target_fps: 0`）结合 `fas-rs-targets.json` 候选档位动态匹配。
- 新安装的游戏如果出现在上游列表中，会在 APK 安装事件后自动加入。
- 调度起始频率改为按需模式：GPU 约 512 MHz 起步，FAS 根据持续帧时间不足逐档提升，稳定后逐档回落。
- 动态线程后端继续运行，线程级 uclamp 与 Encore 共用同一游戏目标。
- FAS 回落改为逐级、带迟滞的平滑控制，减少高档与完全释放之间的周期性帧率波动。
- 自动温控 `v1.7.2-soc-smooth`：CPU SOC Ceiling 在 45/46.5°C 使用 1632/2188 与 1363/1670 MHz 平滑降级，GPU 保持 748 → 633 → 512 MHz，52°C 最高保护档保持原厂。

源码请查看仓库中的 `src/` 目录；发布页只提供可安装模块 ZIP，不放源码压缩包或 SHA256 文件。

固定游戏包名列表来自 [Rem01Gaming/encore 的 gamelist.txt](https://github.com/Rem01Gaming/encore/blob/main/gamelist.txt)。模块安装时和新 APK 安装事件后，会将其中已安装的包合并到本机列表；列表不依赖运行时联网。

安装包下载：

- [模块 Releases](https://github.com/sungho-moon/pixel10proxl-android17-thermal-encore/releases)

## 兼容范围

本模块针对 **Pixel 10 系列（Tensor G5：`policy0/2/5/7`、`34f00000.gpu0`、`200c0780.dsufreq`、`irm_gmc_freq`）** 设计，不包含 Pixel 10 Pro XL 专属白名单，也不按机型或固定指纹拒绝同系其他变体（Pixel 10 / 10 Pro / 10 Pro XL / 10 Pro Fold）。`encore_pixel_cp41` 仅作为历史配置目录与模块 ID 保留，不兼容 Tensor G3/G4（Pixel 8/9）。

基础调度检查以下条件：

1. Android SDK 为 `37` 或 `38`（Android 17 / Android 18）；
2. 当前设备为 arm64，且 CPU、GPU 或其他频率域必须通过运行时能力检查；
3. Thermal JSON 必须通过本机 schema 检查。

集成温控基于 v1.7.2-soc-smooth 参数进一步加固：保留原厂空闲 `PollingDelay=300s`（日常待机零额外唤醒），仅将 `VIRTUAL-SKIN-SOC` 与 `VIRTUAL-SKIN-SOC-EXTREME` 的触发态 `PassiveDelay` 调至 5 秒；按完整系统指纹重新建立 stock 缓存，校验虚拟皮肤传感器、冷却设备与温度阈值单调性。SOC 第 4/5 档采用有效离散频率平滑降级，第 6 档（52°C 紧急保护）CPU/GPU 及 `SOC-EXTREME` 全程保持原厂。未知结构会隔离温控 overlay，调度继续运行；若开机后才发现校验失败，温控恢复原厂需要下次重启。

## 目录结构

- `src/encore-fas/`：主调度控制器（C++）、WebUI（Vue + Vite）、KernelSU 模块脚本与打包测试脚本。
- `src/fas-rs-bridge/`：基于上游 `fas-rs` v4.9.1 与 `frame-analyzer` eBPF 的 Rust 帧采集桥接器。
- `src/thermal-auto/`：RapidJSON 温控配置生成器、独立温控模块目录和构建脚本。
- [GitHub Releases](https://github.com/sungho-moon/pixel10proxl-android17-thermal-encore/releases)：集成调度与温控的可安装模块 ZIP 发布页面。
- `docs/`：兼容性、安装和回滚说明。

## 安装前须知

- 请先停用其他会写入相同 `debug_min_freq`、uclamp 或温控 JSON 的模块。集成包同时负责 Encore 调度和 Thermal JSON 温控，避免与独立温控或调度模块叠加。
- **KernelSU / ReSukiSU Metamodule 说明**：新版 KernelSU 需要安装一个挂载元模块（如 `meta-overlayfs` 或 `hybrid_mount`）才能挂载放宽温控配置。若暂未安装，调度与 eBPF 帧反馈仍可正常运行，温控会自动安全隔离；补装 Metamodule 并重启后会自动解除隔离并激活。
- 当前实机验证设备为 Pixel 10 Pro XL（Android 17 SDK 37 与 Android 18 Beta 1 DP21）。Pixel 10 全系可按“运行时能力校验”方式尝试安装；其他变体仍需分别确认 CPU policy、GPU/DSU/IRM devfreq 节点和 Thermal JSON 冷却设备是否存在。`libgui.so` 符号解析失败只停用 FAS 帧探针，不影响基础调度；频率或温控能力不匹配时会安全停用对应后端，不写入未经校验的节点。

详细步骤见 [兼容性与安装说明](docs/兼容性与安装.md)。

## 许可证

Encore 上游代码遵循其原许可证；FAS-rs 相关说明和许可证随源码保留。Pixel 适配部分为本项目的本地修改。

