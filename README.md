<div align="center">
  <img src="tools/ptc_frontend/playwise_logo.svg" alt="任我玩 PlayWise" width="180">

  # 任我玩 PlayWise

  **Play Wise. Play More.**

  [简体中文](README.md) | [English](README_en.md)
</div>

任我玩（项目仓库名 NX-PlayWise：[GitHub](https://github.com/selfuppen/NX-PlayWise) · [Gitee 国内镜像](https://gitee.com/selfuppen/nx-playwise)）是面向已安装自定义固件（推荐 Atmosphère）的 Nintendo Switch 本地游玩时间管理工具。家长可设置每周、节假日等额度计划，也可生成当天有效的 8 位加时码供孩子在 Switch 上兑换。生成和兑换无需 Switch 联网，也不需要 Nintendo Account 或 PlayWise 服务器。

> **设计理念**：固定计划让日常安排清晰、可预期；临时调整则为特殊情况留出弹性。即使家长不在身边，也能按约定把额外游玩时间作为奖励交给孩子自主领取，而不必反复修改长期规则。临时调整只在当天生效，次日继续按原计划执行。
>
> **适用前提**：仅适用于已安装自定义固件的 Nintendo Switch（官方固件 HOS `21.0.0+` + 匹配 Atmosphère `1.10.0+`），需先开启 Nintendo 官方家长控制；未破解零售主机不可用，详情见[环境要求与注意事项](#环境要求与注意事项)。

## 主要功能

### 额度与长期计划

- **长期计划**：支持每周计划、可[手动导入的地区节假日日历](docs/使用/自制节假日日历格式.md)和指定日期额度；保存前可预览对今日额度的影响。
- **当天调度**：支持设置今日额度、快速加时、今日不限时、清除今日调整，跳过当前或下一段就寝/上课时段，以及休息期间跳过本次护眼。
- **今日安排与规则预览**：查看全天就寝与上课时段双重时间轴、当前模式下的持续使用推演、总额度与非电视模式余额，以及护眼、就寝与上课倒计时；可展开规则来源与并发限制原因。
- **自主缓冲**：可选的每日一次 5/10/15 分钟自主缓冲，以及今天、明天和规则来源说明（默认关闭）。

### 作息与视力守护

- **禁玩时段（就寝与上课）**：在同一入口分别管理跨夜「就寝时间」（每周、节假日就寝与指定日期）及日间多段「上课时段」（支持每日多段禁用、工作日/周末模板、法定假日自动暂停与指定日期换课/停课）；新安装均默认关闭。家长可跳过或恢复当前/下段限制，也可在游戏内浮窗快捷操作。
- **护眼休息提醒**：自定义连续使用 1–240 分钟、休息 1–60 分钟的周期，达到使用时长后暂停使用，休息结束且无其他限制时恢复。默认关闭，预设为使用 40 分钟、休息 10 分钟；孩子区与浮窗显示倒计时，家长可验证密码后在今日安排或浮窗跳过本次休息。
- **电视模式规则（视力保护）**：限制掌机/桌面小屏幕使用，引导接电视大屏；支持仅电视模式、非电视每日限额（0–1440 分钟）及家长密码今日豁免，非电视用量计入每日总额度。

### 离线加时与游戏内体验

- **离线加时**：Switch 本机或家长网页生成 8 位离线加时码；成功兑换一次后失效。每日上限可能使实际增加少于代码面额。
- **游戏内浮窗（Overlay）**：每日额度耗尽或受限时，通过 Ultrahand / Tesla 快捷键打开浮窗兑换加时码、领取自主缓冲；家长验证任我玩家长密码后可单次授权增加分钟、设为今日不限时，或跳过/恢复限制与恢复安装前设置。
- **游玩受限提醒（实验）**：时间用完、处于禁玩时段（就寝或上课）、需要护眼休息，或当前模式不符合电视模式规则时，任我玩可自动说明受限原因。**详细说明**展示当前状态及可用操作（优先）；**简要提示**在屏幕左上方短暂显示原因、提醒时的时间信息和查看详情的入口（兜底）；持续护眼、就寝或上课期间每分钟更新剩余时间简要提示，并提供环境检查与试发测试，见[开启步骤](docs/使用/使用指南.md#提示预览与开启步骤)。

### 安全备份与本地体验

- **配置备份与导入**：安全与偏好提供完整备份、十二组选择恢复、PIN 与长按确认、事务回滚、日历恢复及配对密钥轮换。
- **活动记录**：本机家庭活动记录和 7/30 天额度消耗估算。统计范围是“本机使用”，缺失日期保持未知；按游戏明细尚不可用。
- **界面与交互偏好**：支持简体中文、繁體中文和 English；主机应用可跟随系统或选择浅色、深色主题，搭配四套设计风格，提供家长区入口快捷键预设与 12 档原生风格操作音效。
- **支持与恢复**：提供[应用内在线更新](docs/使用/使用指南.md#应用内在线更新)（自动／手动检查、版本通道、更新前独立备份与失败回退）、诊断导出、紧急停用、恢复安装前设置，以及完整覆盖安装后的安全加载新版。

每日总额度、禁玩时段（就寝与上课）、护眼休息和电视模式规则独立生效；加时码、快速加时、自主缓冲及“今日不限时”均不会自动解除其他限制。具体页面使用说明与[时间管控核心逻辑](docs/使用/使用指南.md#时间管控核心逻辑)（四级优先级判定与四大独立关卡把关），参见[使用指南](docs/使用/使用指南.md)。

### 界面与场景预览

| 孩子查看今日余额与规则 | 家长查看全天安排与护眼休息推演 |
| --- | --- |
| ![孩子区首页](docs/images/usage/child/child-light.png) | ![深色全天安排预览](docs/images/usage/parent/today-planning-dark.png) |

| 四级额度来源与独立限制 | 多项限制并发时查看具体原因 |
| --- | --- |
| ![决策与规则流程预览](docs/images/usage/parent/parent-details-rules-light.png) | ![多项限制并发预览](docs/images/usage/parent/today-multiple-limits-light.png) |

| 提醒设置与详细说明示意（实验） | 左上方简要提示示意（实验） |
| --- | --- |
| ![游玩受限提醒：自动显示受限原因与详细说明预览](docs/images/usage/settings/settings-notifications-ready-light.png) | ![深色设置页中左上方的简要提示预览](docs/images/usage/settings/settings-notifications-short-dark.png) |

以上为当前代码渲染的界面预览。更多[正常使用、休息、就寝与状态待确认示例](docs/使用/使用指南.md#查看今日详情)，以及[浮窗兑换、家长验证和用量详情](docs/使用/使用指南.md#游戏内浮窗-overlay)见使用指南。

## ROADMAP

| 功能特性 | 当前状态 | 计划 / 进度 |
| :-- | :-- | :-- |
| 游玩受限提醒（实验） | 实验中；自动详细浮窗与左上方简要提示已可用，官方限制遮罩上的显示效果仍在完善中 | 持续完善 |
| 自定义快捷键录制 | 验证中；预设组合已开放，录制入口暂未发布 | 待定 |
| 按游戏时间统计 | TODO；`pdm:qry` 真机证据门禁中，当前显示不可用 | 待定 |

<details>
<summary>查看已实现功能里程碑（15 项）</summary>

| 功能特性 | 当前状态 | 实现时间 |
| :-- | :-- | :-- |
| 禁玩时段（就寝 + 多个上课时段支持） | 已实现；在同一入口管理跨夜就寝与日间多段上课禁用（工作日/周末、假日暂停、指定日期换课、双时间轴与单段跳过/撤销） | 2026-12 |
| [应用内在线更新](docs/使用/使用指南.md#应用内在线更新) | 已实现；自动／手动检查、版本通道、PIN 与长按安装、更新前独立备份及失败回退；“软件有新版本”提示与数据刷新状态分区展示 | 2026-10-28 |
| 护眼休息提醒 | 已实现；支持连续使用与休息周期、浮窗与今日安排跳过 | 2026-10 |
| 配置备份与导入 | 已实现；安全与偏好提供完整备份、十二组选择恢复、PIN 与长按确认、事务回滚、日历恢复及配对密钥轮换 | 2026-10-06 |
| 电视模式规则 (视力保护) | 已实现；支持仅电视模式、非电视模式每日限额（0–1440 分钟）和家长密码今日豁免，非电视用量计入每日总额度 | 2026-10-06 |
| 地区法定节假日日历 | 已实现；内置 2026–2027 年中国大陆日历，支持在线补充年份和[自制 JSON 导入](docs/使用/自制节假日日历格式.md) | 2026-10-04 |
| 多语言国际化 (繁体中文 / 英文) | 已实现；支持界面与文档双语切换、系统语言解耦与动态切换 | 2026-10-02 |
| 危险操作长按充能确认与保护 | 已实现；清除调度与安全重置支持长按充能进度及连续音效反馈 | 2026-10-02 |
| 全景操作音效体系 (audout 引擎) | 已实现；内置 12 档原生风格音效与拨轮音，保留既有音效偏好 | 2026-10-01 |
| 今日安排看板与决策链路即时预览 | 已实现；优化卡片分组、临时额度即时预览与决策流下钻 | 2026-09-29 |
| 浮窗儿童加时兑换与家长快捷操作 | 已实现；受限时支持浮窗兑换加时码、领取缓冲与快捷解限 | 2026-09-28 |
| 就寝时间（bedtime） | 已实现；已提供跨夜计划、后台限制和浮窗恢复；新安装默认关闭 | 2026-09-11 |
| 日期计划、规则预览、每日自主缓冲 | 已实现；自主缓冲默认关闭 | 2026-08-24 |
| 家庭活动记录、7/30 天额度消耗估算 | 已实现；缺失日期标为未知 | 2026-08-24 |
| 主机应用暗黑模式 | 已实现三态主题；浮窗保持固定暗色 | 2026-08-13 |

</details>

## 快速开始

1. 开启官方家长控制：设置 → 家长监护设置（Parent Control 设置）→ Parental Controls设置（监护人实施的使用限制）→ 未持有智能手机 → 下一步 → 下一步。按系统提示完成后，验证亮屏使用会计入额度、到时会限制使用；首次设置也可打开“开启家长控制说明”查看步骤。
2. 准备 Atmosphère、Homebrew Menu，以及 Ultrahand 或其他 Tesla 浮窗管理器。PlayWise 安装包不包含浮窗管理器。
3. 首次使用下载 `playwise-complete-<版本>.zip`：其中的 `playwise-<版本>.zip` 安装 Switch 端，`playwise-offline.html` 是备用的离线家长网页。将标准包内的 `atmosphere` 和 `switch` 目录合并到 SD 卡根目录后重启。
4. 从 Homebrew Menu 打开“任我玩”，按三步向导选择语言并核对环境、设置任我玩家长密码、确认启用或进入支持排障。孩子需要加时时，按下文选择主机应用或游戏内浮窗兑换。

完整的[安装、首次设置、使用与升级步骤](docs/使用/使用指南.md)见使用指南。

已安装用户可按[手动热更新步骤](docs/使用/使用指南.md#手动热更新操作步骤)完整覆盖后，在“支持与恢复 → 软件信息”加载新版；[版本与构建 ID 的区别](docs/使用/使用指南.md#热更新后版本与软件信息如何变化)也在该指南中说明。

## 核心操作演示

### 家长生成加时码：手机扫码或离线网页

> **生成加时码**：
> 使用公开家长网页扫码配对时，家长的手机或电脑需能访问 GitHub Pages；
> 也可使用 `playwise-complete-<版本>.zip` 中的单文件离线网页 `playwise-offline.html`，配对后设备 ID 与密钥保存在浏览器本地，全程无需联网。步骤与密钥保护见[使用指南：在手机或电脑上生成](docs/使用/使用指南.md#在手机或电脑上生成)。

在 Switch 家长区打开“离线加时 → 手机/电脑生成”，验证任我玩家长密码后显示配对二维码。用可信的家长手机或电脑扫码，在打开的[家长网页](https://selfuppen.github.io/NX-PlayWise/)确认“导入此设备”；选好与 Switch 本地日期一致的日期和加时分钟数，即可在浏览器本地生成 8 位码并告诉孩子。配对一次即可反复生成，不向 PlayWise 业务后端提交密钥或代码。

<details open>
<summary>查看手机扫码配对与家长网页示意</summary>

| ![手机或电脑扫码配对页面，二维码使用公开演示配置](docs/images/usage/parent/pairing-qr-demo-light.png) | ![家长网页生成加时码的历史界面示意](docs/images/usage/parent/web-code-demo.jpg) |
| :---------------------------------------------------------------------------------------------: | :-----------------------------------------------------------------------------: |

</details>

第一张图中的二维码使用**公开演示配置**，请勿用于实际设备。若公开网页无法访问，可用完整交付包中的 `playwise-offline.html` 导入配置，或在 Switch 家长区直接生成。步骤与密钥保护见[使用指南：在手机或电脑上生成](docs/使用/使用指南.md#在手机或电脑上生成)。

### 孩子使用加时码：受限时用游戏内浮窗

> **使用加时码**：在 Switch 生成或兑换加时码均无需联网。

每日额度耗尽后，Nintendo 原生弹窗可能使 Homebrew 和 PlayWise 主机应用无法继续使用。用预先设置的 Ultrahand/Tesla 快捷键打开浮窗管理器，选择“任我玩”（`playwise.ovl`）；输入家长给的 8 位码，核对预计结果并确认兑换。家长还可在浮窗中输入任我玩家长密码，单次授权增加分钟或设为今日不限时。就寝限制可跳过本次、关闭计划或恢复安装前设置。

<details open>
<summary>查看游戏内浮窗操作示意</summary>

| ![历史真机示意：在 Ultrahand 中选择任我玩浮窗](docs/images/usage/overlay/ultrahand-entry.jpg) | ![当前代码生成的浮窗输入预览](docs/images/usage/overlay/playwise-code-entry-snapshot.jpg) |
| :-------------------------------------------------------------------------------------------: | :---------------------------------------------------------------------------------------: |
| ![游戏内浮窗护眼休息示意](docs/images/usage/overlay/overlay-eye-rest.jpg) | ![游戏内浮窗概览示意](docs/images/usage/overlay/overlay-general.jpg) |

</details>

> 上图为操作示意（部分由当前界面代码渲染生成），详见[受限时使用游戏内浮窗](docs/使用/使用指南.md#受限时使用游戏内浮窗)。

### 开启游玩受限提醒（实验）

在首次设置第二步或“安全与偏好 → 游玩受限提醒”中可开启“自动显示受限原因”（**默认关闭**）。页面下方提供“1 检查环境 → 2 测试简要提示”，用于核对配置并试发测试通知；环境未就绪或测试失败时按 `B` 跳过即可。

自动详细说明需要任我玩浮窗已加载并保持隐藏，输入密码或加时码时不会被打断；浮窗未就绪时，会改发一条兼容 Ultrahand 的简要提示。若未看到测试提示，重新打开一次浮窗管理器即可，无需重启主机。

该功能处于实验阶段，实测环境为 **Ultrahand 2.5.3 + nx-ovlloader 2.0.2**（简要提示需 Ultrahand `v2.3.0+`，推荐 `2.5.3+`；原版 Tesla 不兼容简要提示，详见[浮窗管理器兼容性与版本要求](docs/使用/使用指南.md#浮窗管理器兼容性与版本要求)）。简要提示在官方限制遮罩上的显示效果仍在完善中，详见[游玩受限提醒](docs/使用/使用指南.md#游玩受限提醒实验)、[提示预览与开启步骤](docs/使用/使用指南.md#提示预览与开启步骤)及[最新真机测试记录](docs/开发/验收记录/2026-11/自动化与交互/驻留简要提示修复与远程续验-20261114.md)。

## 环境要求与注意事项

### 推荐环境与版本要求

- **最低版本要求**：**官方固件 HOS `21.0.0+`**，以及匹配当前固件的 **Atmosphère `1.10.0+`**（当前核心 PCTL 读写固定使用 HOS `21.0.0+` 的 `0x44` 字节 `145601`/`195101` 接口，免重启热加载与在线更新同时依赖 Atmosphère `1.10.0+` 的 `pm:shell` 进程查询；低于 HOS `21.0.0` 无法通过启动预检，详见[系统与大气层最低版本依赖调研](docs/调研/系统与大气层最低版本依赖调研.md)）。
- **参考环境与兼容性**：开发与测试参考环境为 **Nintendo Switch OLED、HOS 22.5.0、Atmosphère 1.11.2**。满足上述最低要求的其他 HOS / Atmosphère 版本（含 `23.0.1` / `1.12.1`）同样可以使用：只要主机侧家长控制与恢复检查通过，PlayWise 就会正常工作；版本不同时界面仅做兼容提示。旧版如曾停用，刷新状态后在“支持与恢复”中选择“重新检测并接管”或“重试修复”即可。发布包的验机状态以包内 `build.json` 与同目录 `qualification.json` 为准，打包说明见[开发环境指南](docs/开发/开发环境指南.md#switch-完整构建)。
- **浮窗管理器兼容性**：手动浮窗兼容常规 Tesla 与 Ultrahand；若启用实验性“游玩受限提醒”简要提示，需 **Ultrahand `v2.3.0+`**（实测推荐 `2.5.3` + `nx-ovlloader 2.0.2`，不兼容原版 Tesla），详见[浮窗管理器兼容性与版本要求](docs/使用/使用指南.md#浮窗管理器兼容性与版本要求)。
- **外部工具准备**：推荐使用 [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay) 管理 PlayWise 游戏内浮窗，也可参考[大气层包安装与使用说明](https://docs.qq.com/doc/DVW9PVE5sU0FEd0tP)准备运行环境，交流群为“switch大气层超频折腾群”（QQ群 `1051287661`）。以上外部工具需单独安装，不包含在 PlayWise 安装包内。

### 使用前必读注意事项

> [!IMPORTANT]
> 本项目基于 Nintendo 官方家长控制运行，请先开启官方家长控制。如果主机时间未同步，家长控制可能无法正常计时或限制，可联网用 DBI 或 QuickNTP 校时。操作步骤：[开启官方家长控制](docs/使用/使用指南.md#开启官方家长控制) · [同步 Switch 时间](docs/使用/使用指南.md#同步-switch-时间)。

> [!WARNING]
> 未破解的零售主机无法使用。安装前请确认官方家长控制已开启，并用非关键游戏验证计时和到时限制效果。限制生效后，PlayWise 主机应用可能无法打开，请事先安装并试用游戏内浮窗（Tesla Overlay）。

- **独立密码与官方计时规则**：任我玩家长密码独立于 Nintendo 官方家长控制密码，仅用于进入本应用的家长区，不影响官方密码和手机 App 绑定。Nintendo 官方计时按主机亮屏使用时间累计，HOME 和系统设置等界面同样会计入额度，见[官方说明](https://support.nintendo.com/jp/switch/parentalcontrols/app/setting_change.html)。
- **应急解锁与恢复**：除通过游戏内浮窗解除限制外，也可在 Nintendo 原生弹窗中输入官方家长控制密码临时解锁；若浮窗和后台同时不可用，可通过电脑和 SD 卡恢复。

## 常见问题

**支持哪些 Switch 系统（HOS）、大气层（Atmosphère）和浮窗管理器版本？**
硬性最低要求为 **官方固件 HOS `21.0.0+`** 及匹配当前固件的 **Atmosphère `1.10.0+`**（低于 HOS `21.0.0` 无法通过启动预检）；系统升级后若提示环境变化，在“支持与恢复”重新检测接管即可。手动浮窗兼容常规 Tesla 与 Ultrahand，实验性简要提示需 **Ultrahand `v2.3.0+`**（实测推荐 `2.5.3` + `nx-ovlloader 2.0.2`，不兼容原版 Tesla）。完整兼容说明见[推荐环境与版本要求](#推荐环境与版本要求)、[浮窗管理器兼容性与版本要求](docs/使用/使用指南.md#浮窗管理器兼容性与版本要求)及[系统与大气层最低版本依赖调研](docs/调研/系统与大气层最低版本依赖调研.md)。

**如果开机引导不进虚拟系统，或启动了纯官方系统，PlayWise 会失效吗？**
PlayWise 使用任天堂自带的家长控制来执行限制，同时依赖 Atmosphère 加载自己的后台。即使是同一台已经装了大气层的 Switch，只要这次启动的是纯官方系统，PlayWise 的自动规则、8 位离线加时码兑换和游戏内浮窗就不会运行。固件版本有硬性要求，最低要求为 **官方固件 HOS `21.0.0+`** 及匹配当前固件的 **Atmosphère `1.10.0+`**。建议关掉开机的系统选择界面，默认直接进入大气层虚拟系统；更多说明见[使用指南的常见问题](docs/使用/使用指南.md#常见问题)。

**设置今日总额度后显示“已到限制”、还可玩 0 分钟，但游戏仍能打开？**
先确认 Nintendo 官方家长控制已开启且未处于“临时解除限制”状态；若设置无误，可联网用 DBI 或 QuickNTP 校准 Switch 时间（[开启官方家长控制](docs/使用/使用指南.md#开启官方家长控制) · [同步 Switch 时间](docs/使用/使用指南.md#同步-switch-时间)），刷新 PlayWise 状态后用非关键游戏复测。如仍未解决，请导出诊断包并参考[使用指南的常见问题](docs/使用/使用指南.md#常见问题)和[相关 Issue #1](https://github.com/selfuppen/NX-PlayWise/issues/1)。

## 项目文档

完整目录与推荐阅读顺序见[文档索引](docs/README.md)（[English](docs/README_en.md)），按使用、开发、设计和调研分类。

- 安装与日常操作：[使用指南](docs/使用/使用指南.md)（[English](docs/使用/USER_GUIDE.md)）
- 开始开发：[开发环境指南](docs/开发/开发环境指南.md)（[English](docs/开发/DEVELOPMENT_ENVIRONMENT_GUIDE.md)）

## 致谢与许可

实现思路参考 [gmaitxqqq/switch-pctltcp-remoteandlocal](https://github.com/gmaitxqqq/switch-pctltcp-remoteandlocal) 和 [tailiang2008/NX-Pctl-Manager](https://github.com/tailiang2008/NX-Pctl-Manager)。项目采用 Apache License 2.0，与 Nintendo、Atmosphère、libnx 或 Ultrahand Overlay 无隶属或背书关系。

## 下载统计

[![Total Downloads](https://img.shields.io/github/downloads/selfuppen/NX-PlayWise/total?style=flat-square&color=6f42c1)](https://github.com/selfuppen/NX-PlayWise/releases)
[![Latest Release Downloads](https://img.shields.io/github/downloads/selfuppen/NX-PlayWise/latest/total?style=flat-square&color=blue)](https://github.com/selfuppen/NX-PlayWise/releases/latest)
[![playwise-complete.zip Downloads](https://img.shields.io/badge/dynamic/json?style=flat-square&color=green&label=playwise-complete.zip&query=$.assets[1].download_count&url=https://api.github.com/repos/selfuppen/NX-PlayWise/releases/latest)](https://github.com/selfuppen/NX-PlayWise/releases/latest)
[![playwise.zip Downloads](https://img.shields.io/badge/dynamic/json?style=flat-square&color=orange&label=playwise.zip&query=$.assets[0].download_count&url=https://api.github.com/repos/selfuppen/NX-PlayWise/releases/latest)](https://github.com/selfuppen/NX-PlayWise/releases/latest)

国内用户也可通过 [Gitee 仓库](https://gitee.com/selfuppen/nx-playwise) 与 [Gitee Releases](https://gitee.com/selfuppen/nx-playwise/releases) 访问文档及下载安装包。
