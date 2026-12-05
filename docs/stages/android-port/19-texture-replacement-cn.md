# Stage 19: 中文贴图替换

## 改了什么

将 mod 的 `repentance_zh.a` (12MB, 纯贴图替换) 推送到 MuMu 替换原版 (23MB)。

**文件**: `/sdcard/Android/data/com.isaacrebirth.port/files/guest/resources/packed/repentance_zh.a`

**来源**: `D:\Program Files (x86)\Steam\steamapps\common\The Binding of Isaac Rebirth\mods\cn_rep+_3568677664\repentance_zh.a`

## 为什么

mod 的 `repentance_zh.a` 包含中文贴图替换：
- 主菜单：新游戏/继续游戏/联网模式/挑战/统计数据/选项/模组
- 存档选择：选择存档/存档1/存档2/存档3/删除存档
- 游戏内教程：移动/攻击/炸弹
- 标题画面：以撒的结合/忏悔+/按开始键

原版 `repentance_zh.a` (23MB) 包含 CJK 字体数据+中文字符串，但不含贴图替换。

## 如何验证

1. 启动游戏 → 标题画面显示中文（以撒的结合/忏悔+/按开始键）
2. 按 Enter → 存档选择显示中文（选择存档/存档1/存档2/存档3）
3. 进入游戏 → 教程墙显示中文（移动/攻击/炸弹）
4. CJK 字体渲染正常，无乱码

## 遗留项

1. **动态文本翻译未实现** — 道具描述（"Rainbow Worm", "+0.30 Speed"）等走 StringTable，仍显示英文
   - `StringTable::GetString` (VA 0xa271a0) 在 lifted 代码中被内联，无法直接 hook
   - `sub_00a0c160` 调用参数为空，不是 StringTable 查找
   - `sub_00a272d0`/`sub_00a27b80`/`sub_00a27f40` 均未被调用
   - 修改 `ArchivedFile::read` 解压数据会导致崩溃
2. **贴图覆盖范围有限** — 仅覆盖 mod 替换的贴图，非全量中文化

## 技术细节

- mod 的 `inject.bin` 通过 `VirtualProtect` 动态 patch 游戏代码实现字符串翻译
- `IIDTrans` 类 hook `StringTable::GetString` 返回中文
- 翻译表在 `config.ini` `[Trans]` 节 + `inject.bin` 内置表 (0x15428-0x15eec)
- 贴图替换通过替换 `repentance_zh.a` 归档实现，无需代码修改
- CJK 字体通过 `fopen` 层 LanaPixel 重定向实现 (patch 0019)
