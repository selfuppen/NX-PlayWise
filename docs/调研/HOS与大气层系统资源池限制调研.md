> 长期参考：保留原调查日期、本地固定源码基线、上游查询快照及未证明边界，不代表 HOS 23.x 真机资格或可绕过内核限制的承诺。见[调研分类](README.md)及[开发文档入口](../开发/README.md)。

[文档索引](../README.md) · 调研记录（源码静态核查与上游发布/提交对照，不替代真机验证）

# HOS 与大气层系统资源池限制调研（含 HOS 22.5.0 与 23.0.0–23.6.0）

调研日期：2026-12-27。本文用于回答标准 4GB 零售机在 HOS `22.5.0` 上能否通过配置或用户态手段扩大系统资源池（`PoolPartition_System`），并探查最新 HOS `23.0.0–23.6.0`（对应 Atmosphère `1.12.0–1.12.3`）下的系统内存池变化、实现代价以及其他内核与系统服务层新限制。

## 结论速览

| 核查问题 | 结论 | 关键依据 |
| --- | --- | --- |
| 标准 4GB 零售机能否通过配置文件调大 System 池？ | **不能** | `ExtraSystemMemoryForAtmosphere` 始终是内核 Mesosphere 的编译期常量；`system_settings.ini`、`stratosphere.ini`、`exosphere.ini`、`hekate_ipl.ini` 均无相关开关 |
| HOS `22.5.0` 的额外系统内存池上限是多少？ | **`7 MiB`** | 本地固定 Atmosphère `1.11.2-1-g8e96a4890` 中 `ExtraSystemMemoryForAtmosphere_21_0_0 = 7_MB` |
| HOS `23.0.0–23.6.0` 的额外系统内存池上限是多少？ | **原生 `< 7 MiB`；打补丁后 `40 MiB`** | Atmosphère `1.12.1–1.12.3` 通过 `loader` 内置浏览器 Applet 缩堆补丁，将 `TargetFirmware >= 23_0_0` 恢复为 `ExtraSystemMemoryForAtmosphere_23_0_0 = 40_MB` |
| 升级到 Atmosphère `1.12.3` 能否惠及 HOS `22.5.0`？ | **不能** | 内核按 `kern::GetTargetFirmware() >= ams::TargetFirmware_23_0_0` 分支选择；停留在 `21.0.0–22.5.0` 仍只划拨 **`7 MiB`** |

> [!IMPORTANT]
> **边界提示**：
> - **`40 MiB` 不是原生回退，而是临时补丁**：HOS `23.0.0` 原生可从 Applet 池扣除的额度实际已**跌破 `7 MiB`**，不打补丁连 eShop 都无法启动。当前 `40 MiB` 强依赖按浏览器 NSO Build ID 硬编码的指令补丁，属官方源码注明“随时可能调整或废弃（`still subject to change`）”的策略，且每次任天堂重编译浏览器小版本均须跟随更新。
> - **不构成 HOS `23.x` 真机资格**：本文仅做源码与上游发布/提交静态对照，未在 HOS `23.0.0–23.6.0` 真机上执行 PlayWise 验收。

## 一、HOS 各版本系统资源池划拨演进实证

在 `libraries/libmesosphere/source/board/nintendo/nx/kern_k_system_control.cpp` 的 `KSystemControl::Init::GetAppletPoolSize()` 中，Atmosphère 通过从 Applet 池扣除 `ExtraSystemMemoryForAtmosphere`（以及调试跟踪用的 `KTraceBufferSize`）来为自定义 sysmodule 腾出 System 物理内存池空间。标准 4GB 零售机（`MemoryArrangement_4GB`）的基数固定为：

- `Application` 池：`3285_MB`
- `Applet` 池：`507_MB - ExtraSystemMemoryForAtmosphere - KTraceBufferSize`

对照本地固定基线（`8e96a489033b8597ec76c0055373642848d93af0`）与上游 `master`（`5a18bc2f00f87a53d229c65d8060e29eeff40b17`），各 HOS 版本分支演进如下：

| HOS 版本区间 | 原生 Applet 池余量趋势 | `ExtraSystemMemoryForAtmosphere` | 关键依据与上游提交 |
| --- | --- | --- | --- |
| `< 20.0.0` | 常规 | **`40 MiB`**（`40_MB`） | 直接从 Applet 池扣除 |
| `20.0.0–20.x` | 浏览器 Applet 需求大增 | **`14 MiB`**（`14_MB`） | 较早期减少 `26 MiB` 以保证浏览器正常启动 |
| `21.0.0–22.5.0` | 浏览器需求进一步增长 | **`7 MiB`**（`7_MB`） | `540d00e097357f36b65c8dc88d03bd8197aa7aff`、`d9fc6e99ebb09956f72dc560aae7e97284c0dcf1` |
| `23.0.0` 初版（Atmosphère `1.12.0`，2026-09-27） | 原生可扣余量**跌破 `7 MiB`**，不打补丁连 eShop 都崩溃 | **`16 MiB`**（实验性，已废弃） | `59e7786a4598c524bb04cbca41e3c06ed6dea61d` 首次引入 `WebMemoryPatches` 仅回收 `9 MiB` 保留区；eShop 媒体播放与 `LibAppletOff` 仍触发 OOM |
| `23.0.0–23.6.0`（Atmosphère `1.12.1–1.12.3`） | 仍极紧，依赖浏览器缩堆补丁 | **`40 MiB`**（`40_MB`） | `0165f5dcc1f2f587b7c42a177fb46c6925ebf3da` 重构补丁策略；`23.5.0`（`c721b0d2f6dc14eb4932b14200aef41ad4b0da31`）与 `23.6.0`（`dd966c14f4768cc05f189fb74c772774a534b6f0`）持续同步补丁表 |

上游 `master` 中 `GetAppletPoolSize()`（L363–L375）按以下顺序判断：

1. `kern::GetTargetFirmware() >= ams::TargetFirmware_23_0_0` → 扣除 `ExtraSystemMemoryForAtmosphere_23_0_0 = 40_MB`；
2. `kern::GetTargetFirmware() >= ams::TargetFirmware_21_0_0` → 扣除 `ExtraSystemMemoryForAtmosphere_21_0_0 = 7_MB`；
3. `kern::GetTargetFirmware() >= ams::TargetFirmware_20_0_0` → 扣除 `ExtraSystemMemoryForAtmosphere_20_0_0 = 14_MB`；
4. 更早版本 → 扣除 `ExtraSystemMemoryForAtmosphere = 40_MB`。

因此，即使将 Atmosphère 升级到最新 `1.12.3`，只要主机 HOS 仍停留在 `21.0.0–22.5.0`，内核仍然只会命中 `7_MB` 分支，不会自动获得 `40 MiB`。

## 二、为何无法通过配置或 PM 接口扩大标准 System 池

### 2.1 配置文件核查

核对上游 `master`（`5a18bc2f00f87a53d229c65d8060e29eeff40b17`）的 `config_templates/system_settings.ini`、`config_templates/stratosphere.ini`、`config_templates/exosphere.ini` 及 `hekate_ipl.ini`：均不存在用于调节 `ExtraSystemMemoryForAtmosphere` 或标准 `System` 内存池上限的配置项。

### 2.2 `pm` 的 `BoostSystemMemoryResourceLimit` 边界

核查 `stratosphere/pm/source/impl/pm_spec.cpp`（最近一次改动仍为 2025-05-03 的 `memlet` 提交 `b7ec64ea164b85a72902f05664bc95c90ae585f1`）：

- 在 `HOS >= 5.0.0`（含 `22.5.0` 与 `23.x`）下，`InitializeSpec()` 启动时向内核动态查询 `total_memory`、`Application` 和 `Applet` 物理内存大小，并按 `System = total_memory - (Application + Applet + 5_MB)` 计算标准 System 上限。
- `BoostSystemMemoryResourceLimitLocked()` 在 `HOS >= 5.0.0` 上调用 `svc::SetUnsafeLimit`，只是从 `Application` 池借用给 `Unsafe` / `SystemNonSecure` 池，**无法**扩大标准 `System` 池供 `hid` 或常规 sysmodule 使用。

### 2.3 `exosphere.ini` 的 `enable_mem_mode` 适用范围澄清

Atmosphère `1.11.0+` 新增了 `exosphere.ini` 配置项 `enable_mem_mode`（commit `5dd9816e3cf8a4d5793968759537d5b6d7372668`，合入 PR `#2748` / merge `8987d642d114080afa82a1b766f5599c70ffd21d`）：

- 它仅用于让**已硬件改装 6GB/8GB RAM 的零售机**（或开发机）按 boot config 解除 4GB 上限；6GB/8GB 模式下 `MemoryArrangement_6GB` / `MemoryArrangement_8GB` 拥有更大的 System 物理池。
- 对**标准 4GB 零售机**，即便开启 `enable_mem_mode=1`，内核仍落入 `MemoryArrangement_4GB`，不能凭空扩大标准 System 池。

## 三、HOS 23+ 恢复 40 MiB 的浏览器补丁机制与脆弱点

任天堂在 HOS `22.0.0` 重构浏览器后，系统中仅剩 3 个浏览器 Applet：`systemWeb`、`openWeb`、`LibAppletOff`。Atmosphère 在 `stratosphere/loader/source/ldr_patcher.cpp` 与 `stratosphere/loader/source/ldr_embedded_web_patches.inc` 中对这 3 个 NSO 内嵌了 6 项 ARM64 指令补丁（commit `0165f5dcc1f2f587b7c42a177fb46c6925ebf3da`）：

| 补丁序号 | 作用 | 原值 → 新值 |
| --- | --- | --- |
| `#1` | 伪造浏览器可见总内存门槛检查 | `TotalAvailableMemorySize` 设为 **`1 GB`** |
| `#2` | 清除未使用的 root heap `"Reserved"` 保留区 | `0x43E000` → **`0`** |
| `#3` / `#4` | 压缩初始内存块分配与 heap 大小 | `0xB400000`（180 MiB）→ **`0xB000000`**（176 MiB） |
| `#5` / `#6` | 压缩浏览器引擎内存容量与分配大小 | `0xAA00000`（170 MiB）→ **`0x9000000`**（144 MiB，净减 26 MiB） |

由此带来的三类新限制与维护风险：

1. **强绑定小版本 Build ID**：`WebMemoryPatches` 使用精确 `module_id` + 固定指令偏移匹配，截至 `master` `5a18bc2f00f87a53d229c65d8060e29eeff40b17` 已分别维护 `23.0.0–23.0.1`、`23.5.0`、`23.6.0` 三套补丁。未来只要任天堂在小版本更新中重新编译这三个浏览器，未更新补丁前，`40 MiB` 的 Applet 池扣除将直接导致浏览器或 eShop 崩溃。
2. **无配置开关的临时方案**：`ldr_patcher.cpp` 无条件应用 `WebMemoryPatches`，没有运行时开关；源码注释明确标记为临时方案（`TODO: Remove this if/when a cleaner solution is figured out.`、`still subject to change`）。
3. **浏览器自身堆空间收缩**：浏览器引擎堆减少 `26 MiB`。官方初步测试未见明显媒体播放或渲染回退，但重负载网页或依赖 `LibAppletOff` 的游戏理论上更接近 144 MiB 上限，存在边缘 OOM 风险。

## 四、HOS 23.0.0–23.6.0 的其他内核与系统服务新限制

除系统内存池外，对比 Atmosphère `1.12.0`–`1.12.3` 发布说明及关键提交，HOS `23.x` 在底层引入了以下值得关注的新限制与行为变更：

| 领域 | 引入版本 | 具体变化与限制 | 上游依据 |
| --- | --- | --- | --- |
| **42-bit 地址空间与 `ShadowStack`** | `23.0.0` | 内核支持 42-bit 虚拟地址空间并新增 `ShadowStack` 内存区域与进程标志 `EnableShadowStack`；线程初始化额外分配 ShadowStack，SVC 拒绝用户态 syscall 访问 ShadowStack；启用 64KB 页进程隔离 | Release `1.12.0`、`4e917d700fc25b1f992f67993b2d368f653d5e68`、`7e58f5fbae70971d5f84df61122ef3983345288f` |
| **进程退出标签与内核 RNG** | `23.0.0` | `ExitProcess` / `TerminateProcess` 引入 exit tag 及新 `ProcessInfoType_Unknown1`；内核 RNG 切换为 CTR-DRBG | `2d0fc65fd8d1bde6224efc67aaebc8c39672caaf` |
| **安全监控 `ConfigItem`** | `23.0.0` | Exosphère 新增自 HOS `5.0.0` 以来首个新的 `ConfigItem` | `e6a3d71692d54a4d3aa66092672420321fbde510` |
| **IPC 会话句柄传递校验** | `23.6.0` | `KSession` 新增连接态跟踪，官方内核在 IPC 拷贝/移动句柄到目标 `KHandleTable` 时增加校验：仅允许**未连接**的 `KClientSession` 被传递 | `2fad392c0cef38629d84e8188d6e51f425572953` |
| **`c-ares` 异步 DNS 解析** | `23.0.0` | `sfdnsres` 新增基于 `c-ares` 的异步解析命令且被多数系统模块采用；`1.12.1` 重写 `dns.mitm` 以拦截，仍有 23.0.1 场景在追踪 | Release `1.12.1`、issue `#2899` |
| **文件系统 `BatchRead` 与 `ro`** | `23.0.0` | 文件系统广泛切至 `IStorageForBatchRead`（`BatchRead`），`ro` 新增对 LZ4 frame 压缩 NRO 的支持 | Release `1.12.0`、`1.12.1` |
| **干净 IPC 退出约束** | `22.0.0` 延续至 `23.x` | Application / Applet 须通过 IPC 干净退出，当前仍依赖 `ldr_embedded_am_patches.inc` 维持现有 hbmenu/libnx 兼容 | Release `1.11.0`、`ldr_patcher.cpp` |

## 五、对 PlayWise 架构设计的约束启示

1. **继续按 `7 MiB` 紧张预算约束常驻模块**：只要 PlayWise 仍以 HOS `21.0.0–22.5.0` 作为最低兼容及当前验证基线，主后台 `pctc-sysmodule` 以及未来可能引入的可选伴生模块（如[独立轻量 VI 受限原因弹窗](独立轻量VI受限原因弹窗可行性评估.md)、[LAN/WAN 网络管控模块](专题分析/局域网与互联网Web管控方案.md)）都必须按 `7 MiB` 天花板控制静态堆、帧缓冲与传输内存，不能假设所有用户都运行在 HOS `23.x` 的 `40 MiB` 环境中。
2. **不把 `40 MiB` 当作永久保证**：即使未来迁移至 HOS `23.x` 基线，也应把 `40 MiB` 视为依赖 Atmosphère 浏览器补丁的外部条件，保留最小内存占用与优雅降级策略。
3. **关注 HOS `23.6.0` IPC 会话传递校验**：未来若涉及跨进程代理或传递 `KClientSession` 句柄，需注意不得依赖传递已连接会话。

## 六、事实、推论与未证明边界

| 分类 | 具体条目 |
| --- | --- |
| **源码已证实事实** | 1. 本地 Atmosphère `1.11.2-1-g8e96a4890` 中，`HOS < 20.0.0` 为 `40 MiB`，`20.0.0` 为 `14 MiB`，`21.0.0+`（含 `22.5.0`）为 `7 MiB`。<br>2. 上游 `master` `5a18bc2f00f87a53d229c65d8060e29eeff40b17` 中，`TargetFirmware >= 23_0_0` 扣除 `40_MB`，但 `21.0.0–22.5.0` 分支仍为 `7_MB`。<br>3. `ldr_patcher.cpp` 无条件加载 `WebMemoryPatches`，当前硬编码覆盖 `23.0.0–23.0.1`、`23.5.0`、`23.6.0` 三个版本的 `systemWeb`、`openWeb`、`LibAppletOff`。<br>4. `system_settings.ini`、`stratosphere.ini`、`exosphere.ini` 均无标准 4GB 零售机扩容 System 池的配置开关；`pm` 的 `BoostSystemMemoryResourceLimit` 在 `HOS >= 5.0.0` 调用 `svc::SetUnsafeLimit`。<br>5. 上游 HOS `23.0.0–23.6.0` 引入 42-bit VA、`ShadowStack`、CTR-DRBG、`c-ares` DNS、`IStorageForBatchRead` 以及 `23.6.0` 未连接 `KClientSession` 传递校验。 |
| **工程推论** | 1. 对标准 4GB 零售机，PlayWise 不应设计任何依赖修改内核常量、绕过浏览器补丁或滥用 `SetUnsafeLimit` 来扩容 System 池的方案。<br>2. 未来若任天堂发布新的 `23.x` 小版本并重编译浏览器，Atmosphère 在补丁跟进前存在浏览器 OOM 窗口期。<br>3. 在 `21.0.0–22.5.0` 基线下叠加多个第三方常驻 sysmodule 时，系统内存池仍是最主要的稳定性瓶颈之一。 |
| **未证明边界** | 1. 尚未在 HOS `23.0.0–23.6.0` + Atmosphère `1.12.1–1.12.3` 真机上执行 PlayWise 的全量 PCTL 读写、Overlay 呼出、休眠唤醒及多 sysmodule 内存压力验收。<br>2. 尚未实测 `WebMemoryPatches` 将浏览器堆压至 `144 MiB` 后，在极端网页或 `LibAppletOff` 游戏场景下的真实 OOM 阈值。<br>3. 尚未核查未来 Atmosphère 版本是否会替换或移除 `WebMemoryPatches` 策略，以及该变动后 `ExtraSystemMemoryForAtmosphere_23_0_0` 的取值。 |

## 七、证据来源与绑定版本

本次调查遵循“本地固定源码与仓库文档 → 上游 GitHub 发布说明与提交（因需核对本地尚未包含的 HOS `23.x` / Atmosphère `1.12.x` 上游状态）”顺序，未修改任何运行时代码或执行真机操作。

| 来源 | 绑定版本 / 标识与状态 | 核查日期 |
| --- | --- | --- |
| 本地 `../Atmosphere` | `8e96a489033b8597ec76c0055373642848d93af0`（`1.11.2-1-g8e96a4890`，已跟踪源码干净，仅含 1 个未跟踪 `bash.exe.stackdump`） | 2026-12-27，本地 |
| GitHub `Atmosphere-NX/Atmosphere` Releases | [`1.12.0`](https://github.com/Atmosphere-NX/Atmosphere/releases/tag/1.12.0)（2026-09-27）、[`1.12.1`](https://github.com/Atmosphere-NX/Atmosphere/releases/tag/1.12.1)（2026-10-16）、[`1.12.2`](https://github.com/Atmosphere-NX/Atmosphere/releases/tag/1.12.2)（2026-11-11）、[`1.12.3`](https://github.com/Atmosphere-NX/Atmosphere/releases/tag/1.12.3)（tag `48d32d17722d8d5785a9e35f4fdaf66df88a06a2`，2026-12-11） | 2026-12-27，联网核对 |
| GitHub `Atmosphere-NX/Atmosphere` `master` | [`5a18bc2f00f87a53d229c65d8060e29eeff40b17`](https://github.com/Atmosphere-NX/Atmosphere/commit/5a18bc2f00f87a53d229c65d8060e29eeff40b17)（2026-12-13） | 2026-12-27，联网核对 |
| 关键上游提交与 Issue | [`540d00e0`](https://github.com/Atmosphere-NX/Atmosphere/commit/540d00e097357f36b65c8dc88d03bd8197aa7aff)、[`d9fc6e99`](https://github.com/Atmosphere-NX/Atmosphere/commit/d9fc6e99ebb09956f72dc560aae7e97284c0dcf1)、[`59e7786a`](https://github.com/Atmosphere-NX/Atmosphere/commit/59e7786a4598c524bb04cbca41e3c06ed6dea61d)、[`0165f5dc`](https://github.com/Atmosphere-NX/Atmosphere/commit/0165f5dcc1f2f587b7c42a177fb46c6925ebf3da)、[`c721b0d2`](https://github.com/Atmosphere-NX/Atmosphere/commit/c721b0d2f6dc14eb4932b14200aef41ad4b0da31)、[`dd966c14`](https://github.com/Atmosphere-NX/Atmosphere/commit/dd966c14f4768cc05f189fb74c772774a534b6f0)、[`b7ec64ea`](https://github.com/Atmosphere-NX/Atmosphere/commit/b7ec64ea164b85a72902f05664bc95c90ae585f1)、[`5dd9816e`](https://github.com/Atmosphere-NX/Atmosphere/commit/5dd9816e3cf8a4d5793968759537d5b6d7372668)、[`4e917d70`](https://github.com/Atmosphere-NX/Atmosphere/commit/4e917d700fc25b1f992f67993b2d368f653d5e68)、[`7e58f5fb`](https://github.com/Atmosphere-NX/Atmosphere/commit/7e58f5fbae70971d5f84df61122ef3983345288f)、[`2d0fc65f`](https://github.com/Atmosphere-NX/Atmosphere/commit/2d0fc65fd8d1bde6224efc67aaebc8c39672caaf)、[`e6a3d716`](https://github.com/Atmosphere-NX/Atmosphere/commit/e6a3d71692d54a4d3aa66092672420321fbde510)、[`2fad392c`](https://github.com/Atmosphere-NX/Atmosphere/commit/2fad392c0cef38629d84e8188d6e51f425572953)、[`#2899`](https://github.com/Atmosphere-NX/Atmosphere/issues/2899) | 2026-12-27，联网核对 |
| 关联仓库调研 | [系统与大气层最低版本依赖调研](系统与大气层最低版本依赖调研.md)、[独立轻量 VI 受限原因弹窗可行性评估](独立轻量VI受限原因弹窗可行性评估.md)、[指定游戏使用时间控制可行性评估](指定游戏使用时间控制可行性评估.md)、[局域网与互联网Web管控方案](专题分析/局域网与互联网Web管控方案.md) | 2026-12-27，本地 |
