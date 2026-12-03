# 阶段 00：工作区与方案（2026-12-03）

## 本阶段做了什么

- 从上游 `erofey88/isaac-repentance-plus-native-aarch64` 的 `main`（2e23935）建出工作分支 `android`，工作副本落在 `E:\GitHub\tboiPC`。
- 核对本地游戏：Steam buildid 26934614 = v1.9.7.20，与上游要求版本一致。
- 产出移植方案：`docs/compose/spec/android-port.md`（路线 A 原生 APK / 路线 B 备选，G0 镜像门槛，任务 T1–T8）。
- 明确 `tboi.apk` 为无关 APP，不纳入项目范围。

## 如何验证

- `git log --oneline -3` 显示上游历史完整；`git branch` 只有 `android` 工作分支。
- 方案文档任务 T1–T8 均带 acceptance，依赖关系无环。

## 遗留项

- G0 未满足：`isaac-ng.exe.unpacked.exe`（DRM-free 镜像）待用户合法取得，未到位前不动工构建。
- 方案待用户审批（含路线 A/B 选择）。
