# 文档图片与预览场景全量索引

[文档索引](../README.md) · [中文使用指南](../使用/使用指南.md) · [English User Guide](../使用/USER_GUIDE.md)

本目录按“**自动渲染双语黄金图**”与“**手工静态资产**”彻底分离：

| 目录 | 资产性质 | 数量 | 维护方式 |
| --- | --- | --- | --- |
| `usage/` | 简体中文自动渲染图（8 个导航目录） | 130 张 | `tools/build/sync_doc_previews.py` 自动同步与孤儿清理 |
| `usage-en/` | 英文自动渲染图（与 `usage/` 严格对称） | 130 张 | 同上 |
| `web/` | 浏览器网页端截图（公开演示数据） | 4 张 | 基于本地预览服务手工采集 |
| `device/` | 真机实拍（无法由 Host 渲染器替代） | 1 张 | 真机拍摄维护 |
| `diagrams/` | 矢量操作示意图 | 1 张 | 随键位规范维护 |

## 生成与同步

完整同步清单位于 [`tools/build/sync_doc_previews.py`](../../tools/build/sync_doc_previews.py) 的 `PREVIEW_FILES`。主机应用由 [`tests/ui_preview/render.c`](../../tests/ui_preview/render.c) 渲染，浮窗由 [`tests/overlay_preview/render.cpp`](../../tests/overlay_preview/render.cpp) 渲染，均直接调用生产绘制代码并带 `HOST PREVIEW / SAMPLE DATA` 水印。

```text
python tools/package_remote.py --with-previews --preview-scope docs
python tools/build/sync_doc_previews.py --scope docs --check
```

路径映射：简体中文 `build/ui-previews/<目录>/<文件>` → `docs/images/usage/<目录>/<文件>`；英文 `build/ui-previews/en/<目录>/<文件>` → `docs/images/usage-en/<目录>/<文件>`。同步时若 `usage/` 或 `usage-en/` 存在不在 `PREVIEW_FILES` 中的多余文件，`--check` 会直接报错，正常同步会自动删除并清理空目录。

---

## 一、真机实拍、网页截图与示意图（手工维护）

| 相对路径 | 来源与用途 |
| --- | --- |
| `device/ultrahand-entry.jpg` | 真机实拍：在 Ultrahand 菜单中选择“任我玩”浮窗 |
| `diagrams/pin-joystick-layout.svg` | 矢量示意：Joy-Con 摇杆盲输键位（左右摇杆 1–8、X=0、Y=9、ZL 退格、+ 确认） |
| `web/offline-code-generator.png` | 新版离线加时码生成网页（公开演示配置） |
| `web/lan-dashboard.png` | 局域网遥控 Web：今日看板（`lan_preview.py --scenario normal`） |
| `web/lan-schedule.png` | 局域网遥控 Web：月历与 24 小时周课表 |
| `web/lan-rules.png` | 局域网遥控 Web：8 类规则管理与今日影响预览 |

---

## 二、首次设置 `setup/`（6 组）

下表路径均同时对应 `usage/` 与 `usage-en/`。

| 路径 | 画面与用途 |
| --- | --- |
| `setup/setup-step-1-light.png` | 第 1 步：语言、主机环境与时间校时指引 |
| `setup/setup-pctl-help-light.png` | 开启官方家长控制步骤弹窗 |
| `setup/setup-step-2-light.png` | 第 2 步：家长密码、主题、快捷键、护眼/就寝/提醒/局域网入口 |
| `setup/setup-notifications-light.png` | 第 2 步可选入口：游玩受限提醒 |
| `setup/setup-step-3-light.png` | 第 3 步：确认并启用 / 暂不启用进入支持页 |
| `setup/setup-review-light.png` | 升级后补充设置确认引导 |

---

## 三、孩子区与加时码兑换 `child/`（15 组）

| 路径 | 画面与用途 |
| --- | --- |
| `child/child-light.png` | 孩子区首页（常规可用） |
| `child/child-exhausted-light.png` | 今日额度耗尽受限 |
| `child/child-details-light.png` | 孩子区只读详情面板 |
| `child/child-buffer-claimed-light.png` | 已领取当日自主缓冲 |
| `child/dock-restricted-light.png` | 掌机模式受电视规则限制 |
| `child/school-child-light.png` | 上课禁玩时段生效 |
| `child/redeem-input-light.png` | 输入 8 位离线加时码 |
| `child/redeem-blind-stick-light.png` | 摇杆盲输防窥键盘（掩码 + 静态方向轮盘） |
| `child/redeem-confirm-light.png` | 兑换前预览与普通确认 |
| `child/redeem-confirm-hold-dark.png` | 高风险兑换长按确认提示 |
| `child/redeem-confirm-hold-progress-light.png` | 高风险兑换长按充能进度 |
| `child/redeem-success-light.png` | 兑换成功（完整到账） |
| `child/redeem-success-capped-light.png` | 兑换成功（触及每日上限截断） |
| `child/redeem-pending-light.png` | 兑换结果确认中 |
| `child/redeem-failed-light.png` | 兑换明确失败与待确认说明 |

---

## 四、家长区：今日安排 `today/`（18 组）

| 路径 | 画面与用途 |
| --- | --- |
| `today/parent-dark.png` | 家长区今日安排主界面（深色） |
| `today/today-planning-light.png` | 当天规划与状态时间轴（浅色） |
| `today/today-planning-dark.png` | 当天规划与状态时间轴（深色） |
| `today/parent-details-eye-care-resting-dark.png` | 护眼休息中的今日详情与推演 |
| `today/today-unlimited-tv-dark.png` | 今日不限时但健康规则仍独立生效 |
| `today/today-multiple-limits-light.png` | 总额度、就寝、护眼与非电视限制并发 |
| `today/today-stale-light.png` | 状态过期时的今日详情（待确认） |
| `today/today-policies-off-light.png` | 健康规则关闭且今日不限时 |
| `today/parent-details-rules-light.png` | 四级额度来源与四道独立关卡（常规） |
| `today/parent-details-rules-restricted-light.png` | 四级额度来源与限制阻断（受限） |
| `today/parent-details-rules-bedtime-active-dark.png` | 就寝限制阻断的规则裁决 |
| `today/today-rules-stale-light.png` | 状态过期时的规则裁决（待确认） |
| `today/today-rules-control-off-light.png` | 控制停用时的规则裁决 |
| `today/today-rules-explanation-light.png` | 额度优先级与独立守护规则说明 |
| `today/quota-editor-light.png` | 设置今日总额度编辑器 |
| `today/quota-positive-confirm-light.png` | 调整今日额度确认弹窗 |
| `today/quick-add-confirm-dark.png` | 快速加时确认弹窗 |
| `today/unlimited-confirm-dark.png` | 今日不限时确认弹窗 |

---

## 五、家长区：时间计划 `plan/`（23 组）

| 路径 | 画面与用途 |
| --- | --- |
| `plan/plan-root-light.png` | 时间计划总入口与 7 日预测 |
| `plan/plan-draft-today-light.png` | 每周计划草稿编辑 |
| `plan/plan-minute-editor-light.png` | 每周计划分钟编辑器 |
| `plan/weekly-confirm-change-light.png` | 每周计划保存确认 |
| `plan/holiday-draft-light.png` | 国家节假日安排草稿 |
| `plan/holiday-makeup-duration-editor-light.png` | 调休补班日时长编辑器 |
| `plan/holiday-confirm-light.png` | 节假日计划保存确认 |
| `plan/calendar-schedule-light.png` | 地区节假日日历管理（已保存地区） |
| `plan/calendar-import-light.png` | 自制节假日日历导入文件页 |
| `plan/calendar-format-light.png` | 自制节假日日历格式说明弹窗 |
| `plan/scheduled-draft-light.png` | 指定日期额度计划草稿 |
| `plan/scheduled-duration-editor-light.png` | 指定日期时长编辑器 |
| `plan/bedtime-section-0-dark.png` | 就寝时间：每周页签 |
| `plan/bedtime-section-1-dark.png` | 就寝时间：节假日页签 |
| `plan/bedtime-section-2-dark.png` | 就寝时间：指定日期页签 |
| `plan/bedtime-window-input-dark.png` | 周就寝起止时段输入 |
| `plan/bedtime-time-editor-dark.png` | 就寝时间数值编辑器 |
| `plan/bedtime-special-custom-dark.png` | 指定日期自定义就寝规则 |
| `plan/school-week-light.png` | 上课禁玩时段：每周课表 |
| `plan/school-date-dark.png` | 上课禁玩时段：指定日期调课/暂停 |
| `plan/autonomy-policy-light.png` | 每日自主缓冲策略 |
| `plan/eye-care-switch-on-light.png` | 护眼休息计划（已开启） |
| `plan/dock-policy-light.png` | 电视模式 / 非电视限额规则 |

---

## 六、家长区：离线加时 `grant/`（7 组）

| 路径 | 画面与用途 |
| --- | --- |
| `grant/grant-entry-light.png` | 本机直接签发一次性加时码入口 |
| `grant/grant-duration-editor-light.png` | 加时码面额时长编辑器 |
| `grant/grant-issued-light.png` | 已签发 8 位加时码结果（示例数据） |
| `grant/pairing-qr-demo-light.png` | 手机/电脑扫码配对页（公开演示配置二维码） |
| `grant/grant-file-pairing-light.png` | 离线文件配对与导出网页入口 |
| `grant/passcode-list-light.png` | 周期加时码管理列表（默认掩码） |
| `grant/passcode-editor-light.png` | 周期加时码新建/编辑弹层 |

---

## 七、家长区：安全与偏好 `settings/`（20 组）

| 路径 | 画面与用途 |
| --- | --- |
| `settings/settings-root-dark.png` | 安全与偏好总入口 |
| `settings/settings-pin-dark.png` | 修改任我玩家长密码 |
| `settings/parent-pin-error-light.png` | 家长密码错误提示 |
| `settings/parent-pin-cooldown-dark.png` | 连续输错触发冷却倒计时 |
| `settings/settings-theme-dark.png` | 外观主题（模式与配色风格） |
| `settings/settings-language-dark.png` | 界面语言设置 |
| `settings/settings-shortcut-dark.png` | 家长区入口与快捷键设置 |
| `settings/settings-album-dark.png` | 相册与录屏限制 |
| `settings/settings-notifications-ready-light.png` | 游玩受限提醒（已开启且就绪） |
| `settings/settings-notifications-short-dark.png` | 左上方简要提示样式预览（深色） |
| `settings/settings-notifications-off-light.png` | 游玩受限提醒（关闭状态） |
| `settings/settings-notifications-unknown-light.png` | 通知配置未知状态 |
| `settings/settings-notifications-test-sent-light.png` | 测试简要提示已发送 |
| `settings/settings-notifications-test-failed-dark.png` | 测试简要提示失败 |
| `settings/lan-remote-off-light.png` | 局域网远程管控（默认关闭 + 实验风险横幅） |
| `settings/lan-remote-listening-dark.png` | 局域网远程管控（监听中 + 演示配对二维码） |
| `settings/settings-usage-dark.png` | 使用统计与 24 小时游玩时段分布 |
| `settings/settings-activity-dark.png` | 家庭活动记录 |
| `settings/settings-redemption-dark.png` | 离线加时码使用记录 |
| `settings/grant-manager-dark.png` | 离线加时码生成管理（设备名/密钥/地址） |

---

## 八、家长区：支持、备份与更新 `support/`（18 组）

| 路径 | 画面与用途 |
| --- | --- |
| `support/support-healthy-dark.png` | 支持与恢复（健康状态） |
| `support/support-failed-light.png` | 支持与恢复（异常故障态） |
| `support/support-event-details-light.png` | 支持事件与故障详情 |
| `support/support-guide-1-light.png` | 排障指引第 1 页：家长控制与时间待确认 |
| `support/support-guide-2-light.png` | 排障指引第 2 页：0 分钟仍能游玩 |
| `support/support-guide-3-light.png` | 排障指引第 3 页：加时失败与受限恢复 |
| `support/support-guide-4-light.png` | 排障指引第 4 页：后台与环境排障 |
| `support/error-page-light.png` | 系统环境变化 / 异常保护错误页 |
| `support/config-backup-create-light.png` | 配置备份：创建备份页 |
| `support/config-backup-light.png` | 配置备份：选择分组恢复 |
| `support/config-backup-security-dark.png` | 配置备份：恢复 PIN/配对资料安全提示 |
| `support/config-backup-invalid-dark.png` | 配置备份：无效文件不可恢复提示 |
| `support/settings-software-info-dark.png` | 版本与扫码（构建 ID / 手动热更新） |
| `support/settings-online-update-light.png` | 在线更新常规主界面 |
| `support/settings-online-update-notes-light.png` | 完整更新说明翻页视图 |
| `support/settings-online-update-reboot-light.png` | 需重启生效版本的在线更新提示 |
| `support/settings-upgrade-flow-done-reboot-dark.png` | 热加载完成后重启指引弹窗 |
| `support/settings-update-backups-dark.png` | 更新前独立备份管理 |

---

## 九、游戏内浮窗 `overlay/`（23 组）

| 路径 | 画面与用途 |
| --- | --- |
| `overlay/overlay-eye-playing.png` | 儿童首页（游玩中概览） |
| `overlay/overlay-eye-care.png` | 儿童首页（护眼休息中） |
| `overlay/overlay-auto-detail-eye.png` | 自动弹出受限详情（护眼休息） |
| `overlay/overlay-rest-stale.png` | 休息倒计时（状态过期提醒刷新） |
| `overlay/overlay-rest-expired.png` | 休息倒计时归零等待后台确认 |
| `overlay/overlay-bedtime.png` | 儿童首页（就寝时段生效） |
| `overlay/overlay-school.png` | 儿童首页（上课禁玩时段生效） |
| `overlay/overlay-dock-restricted.png` | 儿童首页（掌机受电视规则限制） |
| `overlay/overlay-dock-waiver.png` | 儿童首页（今日已豁免电视模式限制） |
| `overlay/overlay-console-details.png` | 本机累计与状态详情 |
| `overlay/overlay-console-details-unknown.png` | 本机累计暂不可用（未知不作零） |
| `overlay/overlay-code-entry.png` | 加时码 8 位输入页 |
| `overlay/overlay-code-confirm.png` | 加时码兑换确认预览 |
| `overlay/overlay-code-danger.png` | 危险兑换警告与手柄长按确认 |
| `overlay/overlay-code-success.png` | 加时码兑换成功 |
| `overlay/overlay-code-pending.png` | 加时码兑换结果确认中 |
| `overlay/overlay-code-failed.png` | 加时码兑换失败与错误提示 |
| `overlay/overlay-parent-pin.png` | 家长盲输 PIN 验证页 |
| `overlay/overlay-parent-pin-error.png` | 家长 PIN 错误与重试入口 |
| `overlay/overlay-parent-pin-cooldown.png` | 家长 PIN 连续错误冷却 |
| `overlay/overlay-parent-top.png` | 家长快捷动作（顶部今日额度项） |
| `overlay/overlay-parent-actions.png` | 家长快捷动作（情境驱动动作列表） |
| `overlay/overlay-parent-restore-confirm.png` | 恢复本次就寝/上课跳过确认 |
