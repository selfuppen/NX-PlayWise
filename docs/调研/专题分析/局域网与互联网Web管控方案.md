> 专题调研与执行计划：保留调查日期、固定源码基线及未证明边界，**不代表已实现、已发布能力或真机资格**。见[调研分类](../README.md)及[开发文档入口](../../开发/README.md)。

[调研分类](../README.md) · [文档索引](../../README.md) · [协议契约](../../设计/协议.md) · [在线更新契约](../../设计/在线更新.md)

# 局域网与互联网 Web 管控调研与执行计划

调查日期：2026-12-09（Asia/Shanghai）。本文基于当前 PlayWise 架构，评估增加**局域网（LAN）与互联网（WAN）Web 管控**的实现难度、休眠唤醒与网络自愈边界、核心架构调整方案，并给出分阶段执行计划与验收门禁。

## 固定基线与证据范围

| 仓库 / 依赖 | 固定版本 / Commit | 工作树状态说明 | 用途边界 |
| --- | --- | --- | --- |
| PlayWise 主仓库 | `6bd5d9a47822d2f105ffba386ec40e7b5f5dccd4`（`v3.4.6-3-g6bd5d9a4`） | 本次新增专题文档与索引前 | 核对 sysmodule 内存、权限、IPC、协议、冻结账本、浮窗唤醒与在线更新基线 |
| 上游 `../libnx` | `dbcc1beafc6b47b5ffbeb8ba82463a7d45da40bb`（`v4.12.0-12-gdbcc1bea`） | 干净（无修改） | 核对 `nifm.h` 与 `psc.h` 公开服务与结构定义；不用于推断未公开 PCTL 布局 |
| 上游 `../Atmosphere` | `8e96a489033b8597ec76c0055373642848d93af0`（`1.11.2-1-g8e96a4890`） | 仅含未跟踪 `bash.exe.stackdump`（未作为证据） | 仅引用绑定该 commit 的已跟踪源码 `psc_pm_module_id.hpp` |

---

## 1. 结论与方案对比

核心结论：**核心业务逻辑几乎无需重写，真正决定难度的是 Switch sysmodule 内存与稳定性边界、请求鉴权体系重构、浏览器同源安全约束，以及休眠/NAT 下的离线同步。**

- **局域网 Web 管控（LAN）**：综合难度 **中（★★★☆☆）**。适合作为第一阶段 MVP，在纯 `bsd:u` + `nifm:u` 下提供轻量非阻塞 HTTP 服务与 HMAC 鉴权。
- **互联网远程管控（WAN）**：综合难度 **中高～高（★★★★☆）**。Switch 位于家庭 NAT 后且休眠期断网冻结，不能由家长直连主机，必须采用 **Switch 主动出站连轻量零知识云中继（Outbound HTTPS/WSS + 端到端加密）**。
- **核心架构原则**：**严禁把网络栈直接塞进现有 `pctc-sysmodule (4200000000BD2300)`**。推荐拆分为**默认关闭、按需启用的独立可选网络伴生 sysmodule（如 `playwise-net`）**，仅作为现有 `pctc:u` IPC 客户端运行，与 PCTL 核心控制面完全故障隔离。

| 维度 | 方案 A：局域网 Web（LAN） | 方案 B：互联网 Web（WAN 中继） | 方案 C：LAN + 家庭网关代理 |
| --- | --- | --- | --- |
| **综合难度** | **中（★★★☆☆）** | **中高～高（★★★★☆）** | **中低（★★☆☆☆）** |
| **网络方向** | Switch 监听 HTTP（Inbound） | Switch 主动出站连中继（Outbound HTTPS/WSS） | Switch 只做 LAN，NAS/软路由/树莓派转发外网 |
| **内存与稳定性风险** | 低～中（纯 `bsd:u` 非阻塞 HTTP，无 TLS） | 高（常驻 TLS + DNS + 重连状态机） | 极低（Switch 端最轻） |
| **休眠期间能否下发** | 否（须亮屏连 Wi-Fi） | **可以**（中继暂存加密快照与指令队列，唤醒即拉取） | 取决于网关是否代存队列 |
| **运维成本** | 零服务器成本 | 需轻量中继（推荐开源自托管 Docker / Cloudflare Workers） | 零云成本，但要求家庭常开设备 |
| **典型风险与深坑** | HTTPS 页面不能直接 `fetch` HTTP 局域网地址（Mixed Content / PNA） | Switch 时间偏差导致 TLS 证书失败、国内网络波动、多端写冲突 | 普通家庭用户部署门槛高 |

---

## 2. 当前架构的复用基础与五大硬约束

### 2.1 可直接复用的现有资产

1. **统一请求/回执总线**：所有家长管控能力已收敛为约 40 个标准 JSON 请求（[request_type.h](../../../common/protocol/request_type.h)），[sysmodule_core.h](../../../sysmodule/sysmodule_core.h) 是唯一安全边界与执行器，统一处理前像备份、PCTL 回读确认、失败回滚与 `disable.flag` 白名单。Web 端只需作为**新的请求入口适配器**，不复制规则引擎，也不直接触碰 PCTL。
2. **现成密钥与静态前端**：已有设备专属 32 字节 `grant_secret`（`credentials.json`）、家长 PIN 哈希体系（`auth.json`），以及零构建依赖的三语移动端前端 [tools/ptc_frontend/](../../../tools/ptc_frontend/pairing.js)。
3. **已有 Switch HTTPS 实践**：[companion/nro/Makefile](../../../companion/nro/Makefile) 与[在线更新契约](../../设计/在线更新.md)已验证 Switch 上 `libcurl + mbedcrypto + 原生 CertStore/应用级补充 CA` 的 TLS 链路（但当前**仅在 NRO 进程内使用**，未进入 sysmodule）。

### 2.2 决定实现难度的五大硬约束

1. **sysmodule 极度严苛的内存与系统池预算（最大工程瓶颈）**
   - 主后台 [sysmodule/source/main.c](../../../sysmodule/source/main.c) 静态堆仅为 `PTC_INNER_HEAP_SIZE = 0x80000`（512 KiB），运行在 `pool_partition: 2`（[sysmodule.json](../../../sysmodule/sysmodule.json)），与全主机所有 sysmodule（Ultrahand/Tesla、ftpd、MissionControl、sys-con 等）共享有限的系统内存池。
   - 当前 `sysmodule.json` 仅申请 `fsp-srv`、`time:u`、`set:sys`、`spl:`、`pctl`、`pctl:s`、`omm`，**零网络服务权限**（无 `bsd:u`、`nifm:u`、`sfdnsres`、`ssl`）。
   - 在 Switch 上初始化 `bsd` 需要额外的 transfer memory；若再引入 TLS 栈，很容易将单进程内存推高至 1.5–4 MiB，与常见插件共存时存在开机黑屏或崩溃风险。
2. **威胁模型与请求鉴权边界彻底变化（最大安全改造）**
   - [协议：威胁模型与信任边界](../../设计/协议.md#威胁模型与信任边界)明确当前 `pctc:u` IPC 与 `inbox/pending/` 文件队列**无请求级密码学鉴权**，家长 PIN 只在客户端校验。
   - 一旦开放局域网（同 Wi-Fi 下任意终端可探测访问）或公网入口，必须把鉴权下沉至服务端，引入**密码学签名、防重放与失败锁定**，不能信任前端“自称通过 PIN”。
3. **Switch 休眠冻结与网络易变性（最大体验边界）**
   - 休眠期用户态 sysmodule 停止调度且 Wi-Fi 断开；切飞行模式、进局域网联机（LDN）或切路由后 IP 会变更且监听 socket 会失效。
4. **单线程串行主循环不可阻塞**
   - `sysmodule_core` 主循环承担 1 秒级电视模式采样、护眼期限、自动原因通知与 10 秒热加载 `quiesce`。任何阻塞型网络 I/O 都严禁进入主循环。
5. **现有 IPC 回执的 8192 字节上限**
   - [ipc_protocol.h](../../../common/protocol/ipc_protocol.h) 规定 `PTC_IPC_MAX_RESULT_SIZE = 8192u`，标准 `status` 回执不包含完整周计划、指定日期、上课时段表或 30 天日摘要（NRO 是直接从 SD 读文件的）。Web 端做完整展示与编辑时，必须设计只读脱敏快照读取通道。

---

## 3. 休眠唤醒与网络状态恢复专项调研

针对“系统是否支持休眠唤醒”及“监控网络接口与休眠唤醒后重建监听”的问题，必须严格区分两层含义：

| 问题 | 是否支持 | 工程结论与推荐做法 |
| --- | --- | --- |
| **被动感知休眠→唤醒，并重建监听/连接** | **支持**（本仓库已有真机实证 + `libnx` 公开 API 支持） | 采用 **单调时钟跳变检测 + `nifm` 状态/IP 核对 + socket 错误自愈**，不挂系统电源同步握手 |
| **休眠期间维持常驻 Web 服务，或从手机远程唤醒休眠中的 Switch** | **不支持 / 不可依赖** | 深度休眠期用户态 sysmodule 会被内核冻结；支持“休眠期家长下发指令”只能走**云中继离线队列，唤醒后自动拉取** |

### 3.1 证据一：本仓库已验证“休眠冻结 → 唤醒检测”机制

- **后台冻结账本**（[power_ledger.h](../../../sysmodule/power_ledger.h)）：2026-10-20 真机 `POWER` 休眠实测表明，主机真正挂起期间后台进程完全不被调度（138 秒无任何采样），但**系统单调时钟继续前进**。通过比较相邻循环 `armTicksToNs(armGetSystemTick())` 间隔与预期等待时长（`PTC_POWER_LEDGER_GAP_NS`），无需任何电源服务权限即可可靠识别“发生过真实休眠并刚刚唤醒”。
- **浮窗唤醒复查**（[自动原因通知契约](../../设计/自动原因通知.md#可选-ipc-唤醒)）：`playwise.ovl` 已在 HOS `21.0.0+` / `22.5.0` 上落地单调时钟跳变检测（`sleepJumpDetected`，覆盖 3 秒以上短休眠与长休眠），用于唤醒后的自动复查，证明该模式在生产环境稳定可用。

### 3.2 证据二：`libnx` `nifm` 网络监控与休眠网络接口边界

依据本地 `../libnx`（commit `dbcc1beafc6b47b5ffbeb8ba82463a7d45da40bb`）中的 `nx/include/switch/services/nifm.h`：

- **可安全使用的只读状态与 IP 查询**（`nifm.h:254-283`）：
  - `nifmGetCurrentIpAddress` / `nifmGetCurrentIpConfigInfo`：查询当前 IPv4、子网掩码、网关和 DNS，直接判定 IP 是否变更；
  - `nifmGetInternetConnectionStatus`：查询当前连接类型（Wi-Fi / 有线）及连接态（飞行模式或无网络时返回 `0xd46ed`）；
  - `NifmRequest`（`nifm.h:69-76`）提供 `event_request_state` 系统事件句柄监听网络请求状态切换。
- **不适用于普通 Web 常驻的接口边界**（`nifm.h:295-363`）：
  - `nifmRequestSetKeptInSleep` 与 `nifmSetWowlDelayedWakeTime`（后者且要求 `nifm:s` / `nifm:a` 权限）面向 HOS 内部特定系统任务；它们**不能**让普通自制 sysmodule 在深度休眠下持续跑 HTTP Server 或响应手机随时远程唤醒。

### 3.3 证据三：HOS 原生 `psc:m` 服务存在，但明确**不建议**使用

依据 `../libnx/nx/include/switch/services/psc.h`（第 12–101 行）与 `../Atmosphere/libraries/libstratosphere/include/stratosphere/psc/psc_pm_module_id.hpp`（第 22–83 行）：

- HOS 底层确有 `psc:m`（Power State Control）向系统模块分发 `PscPmState_ReadySleep`、`ReadyAwaken`、`Awake`、`ReadyShutdown` 等事件（`WlanSockets`、`Nifm`、`Pctl` 等均在内置 `PmModuleId` 列表中）。
- **明确不建议 PlayWise 网络模块直接注册 `psc:m` 的三条理由**：
  1. `PscPmModuleId` 为系统内置枚举，没有为第三方自制程序预留官方 ID，存在冲突风险；
  2. 注册模块必须参与内核休眠/唤醒同步 `Acknowledge`，一旦网络线程阻塞或死锁，可能**直接导致整机无法休眠或黑屏无法唤醒**；
  3. Web 管控根本不需要在“即将休眠前”做同步拦截，仅需在**唤醒恢复调度后**自愈重建即可，避免引入高危电源面（与本仓库一贯不碰电源服务的策略一致）。

### 3.4 推荐的网络与休眠自愈状态机

在网络模块主循环中采用**三信号联合判定 + 幂等重建**：

1. **单调时钟跳变**：相邻轮次单调时间差超出预期等待 `>= 3 秒` → 标记 `wake_detected`，主动核对网络与监听套接字；
2. **`nifm` 状态与 IP 轮询**（例如每 2–5 秒或唤醒后立即检查）：发现断网、切网或 IPv4 变更 → 清理旧监听/旧长连接，等待新 IP 就绪后重新 `bind/listen`（LAN）或触发重连与状态补报（WAN）；
3. **socket 错误兜底**：`poll()`/`accept()`/`recv()` 返回 `ENETDOWN` / `ECONNABORTED` / `EBADF` 等异常 → 指数退避（1s → 2s → 5s → 15s 上限）重建，不无限空转消耗 CPU。

---

## 4. 目标架构设计

### 4.1 进程划分：独立伴生模块 `playwise-net`（推荐）

```text
[家长手机/电脑浏览器]
   ├─(局域网 HTTP + Challenge-HMAC，同源静态页)──────────┐
   └─(互联网 HTTPS PWA)──▶ [零知识轻量云中继] ◀───(出站 HTTPS/WSS + E2EE)─┐
                                                                         ▼
                                            [playwise-net (独立可选 sysmodule，默认关闭)]
                                            · 服务权限: bsd:u / nifm:u / fsp-srv / pctc:u
                                              (WAN 阶段按需增加 sfdnsres / ssl)
                                            · 职责: 轻量 HTTP、鉴权/解密、只读快照、中继轮询
                                                                         │
                                                                  pctc:u IPC 通道
                                                                         ▼
                                            [pctc-sysmodule (4200000000BD2300，保持零网络)]
                                            · 维持 512 KiB 堆、最小权限、单线程串行事务与恢复
```

- **默认关闭**：标准安装包不默认启用 `playwise-net` 的 `boot2.flag`；由家长在 NRO “安全与偏好 → 远程管控”通过 PIN 确认后显式开启。
- **故障隔离**：网络模块 OOM、异常退出或被扫描冲击，不影响核心计时、就寝、护眼、电视模式及本地 Overlay 恢复。
- **与热加载协同**：主后台进入 `quiesce` 时通过现有 `PTC_IPC_SUBMIT_QUIESCING` 拒收新请求；`playwise-net` 感知后暂停投递并返回“后台维护中”，不破坏现有热加载事务。

### 4.2 安全与鉴权设计

1. **密钥域分离（不暴露 `grant_secret` 明文）**
   - 从设备根密钥经 HMAC/HKDF 域分离派生独立 `remote_lan_key` 与 `remote_wan_key`（或在 `credentials.json` 扩展独立 `remote_secret`），支持单独轮换远程密钥而不影响既有离线加时码配对。
2. **统一远程请求信封（`common/protocol/remote_auth`）**
   - 纯 C 实现、零平台依赖，可在 Host 侧完整单测：
     ```json
     {
       "envelope_version": 1,
       "device_id": "kid-switch",
       "request_id": "<uuid>",
       "timestamp": 1796780000,
       "nonce": "<16-hex>",
       "seq": 42,
       "expected_day_index": 2380,
       "expected_rules_sha256": "<64-hex-or-empty>",
       "payload": { "...标准 PtcRequest JSON..." },
       "signature": "<HMAC-SHA256-hex>"
     }
     ```
   - **LAN 鉴权（规避 HTTP 明文泄露）**：首次通过 NRO 二维码导入 `remote_secret` 到家长浏览器本地；日常访问先 `GET /api/v1/challenge` 获取 60 秒随机挑战值并换取短时 Session Token，写请求携带 `HMAC(session_key, request_id + seq + body)`，服务端做防重放与失败退避锁定，**永不在 HTTP 明文中传输 PIN 或密钥**。
   - **WAN 端到端加密（Zero-Knowledge Relay）**：家长浏览器（原生 `WebCrypto` `AES-256-GCM`）与 Switch（`mbedcrypto`）直接对状态快照与指令信封做 AEAD 加解密；中继服务器只保存密文、设备路由 ID 与过期时间，即使中继被攻破也无法读取规则或伪造控制请求。
3. **远程请求白名单与高危隔离**
   - **允许远程执行**：`status`、`add_today_minutes`、`set_today_limit`、`disable_today_limit`、`restore_today_policy`、`skip_bedtime` / `clear_bedtime_skip`、`skip_school` / `clear_school_skip`、`skip_eye_care_break`、`waive_dock_policy_today`，以及（Phase 2）周计划/指定日期/节假日/就寝/上课/护眼/电视模式规则写入。
   - **禁止远程执行**：修改家长 PIN、导出/轮换密钥、`complete_setup`、`restore_install_snapshot`、触发在线更新安装、导入未签名配置归档（避免远程误操作或凭据泄露后锁死设备）。
   - **`disable.flag` 语义不变**：停用态下远程同样只允许只读状态查询与既有恢复白名单。

### 4.3 数据视图、冲突保护与浏览器兼容

- **只读脱敏快照**：突破现有 8 KiB 单次 IPC 回执限制，由核心后台（或只读 IPC/同步脱敏视图）提供白名单脱敏快照，包含 `status`、`rules`、`activity` 与 `daily-summaries`，严格排除 `auth.json`、`credentials.json`、`used_nonces.jsonl` 及事务原像。
- **乐观锁防多端覆盖**：规则编辑类请求携带 `expected_rules_sha256`；若家长在手机编辑期间主机本机已修改规则，返回明确冲突错误码，要求前端刷新后再提交。
- **规避 Mixed Content / Private Network Access**：
  - **LAN 模式**：Switch 内置 HTTP Server 直接同源提供 `sdmc:/switch/playwise/web/index.html.gz`（gzip 单页约 30–50 KiB，4 KiB 分块流式发送，零常驻页面内存），家长扫码打开 `http://<switch-ip>:8787/#...` 即可，无跨域和混合内容拦截；
  - **WAN 模式**：直接复用部署在 HTTPS（GitHub Pages / 自托管）的家长 PWA，同为 HTTPS 访问中继 API，兼容 `WebCrypto`。

### 4.4 互联网零知识中继最小数据模型（Phase 3）

中继保持完全无业务状态，仅维护 3 个带 TTL 的键空间（可用 Cloudflare Workers + KV/DO 或单容器 Docker + SQLite/Redis 实现，开源供用户自托管）：

1. `state:<device_id>`：Switch 上报的最新**加密状态快照** + `updated_at`（休眠期家长仍可看到“最后在线时间 + 已用/剩余分钟”）；
2. `queue:<device_id>`：家长提交的**加密指令信封列表**（带 `request_id`、TTL、最大条数上限，如 16 条）；
3. `receipt:<device_id>:<request_id>`：Switch 执行完回传的**加密回执**（沿用现有 `request_id` 幂等，不换 ID 重发）。

---

## 5. 仓库模块级改造清单

| 模块路径 | 改动内容 | 备注 |
| --- | --- | --- |
| `common/protocol/remote_auth.{h,c}` | 远程信封解析、HMAC/防重放校验、远程白名单、冲突摘要校验 | 纯 C、无平台依赖，Host 全量单测 |
| `common/protocol/error_code.{h,c}` | 增补远程鉴权/重放/锁定/规则版本冲突/不允许远程等稳定错误码 | 同步更新 [协议.md](../../设计/协议.md) |
| `sysmodule/` | 增加只读脱敏快照同步或只读 IPC 读取命令；支持 `expected_rules_sha256` 校验 | 保持零网络权限与 512 KiB 堆不变 |
| `net_companion/`（新增） | 独立可选 `playwise-net` sysmodule：非阻塞 HTTP Server、`nifm` + 时钟跳变自愈、`pctc:u` 客户端、WAN 出站轮询 | 独立 Title ID、独立 `boot2.flag`（默认不启） |
| `companion/nro/` | “安全与偏好 → 远程管控”设置页：启停开关、IP/端口与配对二维码、密钥轮换、中继 URL 配置 | 遵守双主题、三语、动态测量与字形门禁 |
| `tools/ptc_frontend/` | 扩展现有家长网页：新增看板、快捷控制、规则编辑器、LAN/WAN 传输适配层 | 同步生成 LAN 精简单页与离线 HTML 检查 |
| `relay/`（Phase 3 新增） | 开源零知识中继参考实现（Cloudflare Workers + 单容器 Docker） | 无业务状态、仅转发加密载荷 |
| `tools/build/` & `tests/` | 打包门禁纳入 `playwise-net` 与 `web/` 资产校验；Host 侧 HTTP 解析/鉴权/模糊与边界测试 | 确保默认包不静默开启监听端口 |

---

## 6. 分阶段执行计划与验收门禁

### 阶段 0：前置协议冻结与内存摸底（1–2 周）

- **目标**：在不改动主后台生产路径的前提下，确定协议契约与 Switch 系统内存池预算。
- **关键任务**：
  1. 冻结远程信封格式、错误码、白名单与脱敏快照 schema，补入设计草案。
  2. 编写最小 `playwise-net` 原型（仅 `bsd:u` + `nifm:u` + `pctc:u`），在真机实测最小可用的 `SocketInitConfig` transfer memory 与物理常驻内存（目标总占用控制在 `<= 512 KiB–1 MiB`）。
  3. 在 Host 侧完成 `remote_auth` 校验、防重放与畸形包测试。
- **退出门禁**：真机与 Ultrahand + 常见 sysmodule 共存启动正常、无 OOM，且内存基线有实测数据留档。

### 阶段 1：局域网只读看板 + 快捷控制（LAN MVP，2–3 周）

- **目标**：交付高价值、低风险的局域网远程管控闭环。
- **功能范围**：
  - 看板：查看今日剩余/已用、当前受限原因、护眼/就寝/上课/电视模式状态、近期家庭活动；
  - 快捷操作：快速加时、设置今日额度、今日不限时、恢复今日计划、跳过/恢复就寝与上课、跳过护眼休息、今日豁免电视模式；
  - 入口：NRO 显示局域网开关、当前 IP/端口二维码与远程密钥轮换。
- **Host 回归门禁**：
  - HTTP 状态机边界测试（慢速分片、超长头/体、非法方法、并发打满、半关闭连接）；
  - Challenge 过期、重放攻击、错误签名锁定、白名单外高危请求拒绝、`disable.flag` 拒绝写入；
  - 幂等性测试（相同 `request_id` 重复提交不重复加时）。
- **真机验收门禁**：
  - 反复真休眠（短休眠 10 秒 + 长休眠数分钟）唤醒后自动恢复访问，验证时钟跳变与 `nifm` 自愈；
  - 飞行模式切换、路由器重连/换 IP 后自动重建监听；
  - 主后台标准热加载（`quiesce/ready`）期间无死锁、无误写，加载后自动恢复连接；
  - 确认关闭开关时零常驻进程、零开放端口。

### 阶段 2：局域网完整规则管理（2–3 周）

- **目标**：在手机浏览器完成大表单规则编辑，解决主机手柄录入繁琐的痛点。
- **功能范围**：
  - 周计划、指定日期额度、节假日策略、跨夜就寝、多段上课时段、护眼休息、电视模式规则的完整读取与编辑；
  - `expected_rules_sha256` 并发冲突提示与刷新合并；
  - 手机端实时预览“保存后对今日额度的影响”（与主机端规则合成逻辑对齐）。
- **验收门禁**：与主机 NRO 交替编辑同一份规则无脏写覆盖，保存前后的规则哈希、PCTL 写入与恢复事务完全通过现有回归。

### 阶段 3：互联网端到端加密中继（WAN，3–4 周）

- **目标**：解决“家长外出无法管控”与“Switch 休眠期间无法提前下发指令”两大痛点。
- **关键任务**：
  1. 开发并开源极简零知识中继（Cloudflare Workers + Docker Compose）。
  2. 在 `playwise-net` 增加出站 HTTPS 轮询客户端（复用 NRO 在线更新已验证的 TLS/CA 校验策略，严格验证证书与主机名，处理时间偏差错误提示）。
  3. 实现 `AES-256-GCM` 端到端加密快照上报与离线指令队列拉取（带 TTL、跨日 `expected_day_index` 过期拒绝、执行回执回传）。
  4. 前端 PWA 增加“离线快照最后更新时间”与“指令排队中 / 已送达 / 已执行 / 已过期”状态流。
- **真机验收门禁**：
  - Switch 休眠期间家长在手机下发多条指令 → 唤醒联网后按序幂等执行并回传回执；
  - 跨日过期指令（昨日加时/今日跳过）在次日唤醒后被明确拒绝而不误执行；
  - 断网/中继不可达时指数退避、不影响主机本地使用与耗电，无内存泄漏；
  - TLS 接入后重新实测与常见 sysmodule 共存的系统内存池余量。

---

## 7. 待决策项与未证明边界

### 待决策项（实施阶段 0 前确认）
1. **Title ID 与打包形态**：`playwise-net` 随标准包附带（默认无 `boot2.flag`，NRO 内一键启用），还是作为独立扩展包按需安装？
2. **局域网发现体验**：首版是否只用“NRO 展示 IP:端口 二维码 + 固定端口”，还是需要引入轻量 mDNS（如 `playwise.local`）减少 IP 变更带来的重新扫码？
3. **WAN 中继策略**：仅提供自托管开源模板（Workers / Docker），还是同时提供社区公益中继节点（需评估域名、限流与防滥用成本）？

### 明确未证明边界
- 本文为基于固定源码与协议文档的架构评估与执行计划，**尚未实现代码，也未完成 Switch 真机网络并发、内存池共存与 TLS 常驻稳定性实测**。
- `bsd:u` + `ssl` 在 HOS `21.0.0+` / Atmosphère `1.10.0+` 下作为常驻 sysmodule 的精确内存占用、长时待机唤醒稳定性及与主流第三方 sysmodule 的共存极限，必须以阶段 0 与阶段 3 的真机实测数据为准，不得仅凭静态估算宣告可发布。
