# Stage 19: 贴图替换实现中文界面

## 改了什么

将 mod 的 `repentance_zh.a` (12MB, 纯贴图替换) 推送到 MuMu 替换原版 (23MB)。

**文件**: `/sdcard/Android/data/com.isaacrebirth.port/files/guest/resources/packed/repentance_zh.a`

**来源**: `D:\Program Files (x86)\Steam\steamapps\common\The Binding of Isaac Rebirth\mods\cn_rep+_3568677664\repentance_zh.a`

## 为什么

mod 的 `repentance_zh.a` 包含中文贴图替换：
- 主菜单：新游戏/继续游戏/联网模式/挑战/统计数据/选项/模组
- 游戏内教程：移动/攻击/炸弹
- 其他 UI 元素

原版 `repentance_zh.a` (23MB) 包含 CJK 字体数据+中文字符串，但不含贴图替换。

## 如何验证

1. 启动游戏 → 标题画面
2. 按 Enter 进入菜单 → 显示中文菜单项
3. 选择"继续游戏"进入游戏 → 教程墙显示中文（移动/攻击/炸弹）
4. CJK 字体渲染正常，无乱码

## 遗留项

1. **字符串翻译未生效** — `StringTable::GetString` (VA 0xa271a0) 在 lifted 代码中被内联，无法直接 hook
   - `sub_00a272d0` 调用 `sub_00a0c160` 传 (category, language, key)，但 `sub_00a272d0` 未被调用
   - 需要 hook `sub_00a0c160` 或找到真正的 StringTable 查找函数
2. **动态文本仍为英文** — 存档名 "BASEMENT I"、道具描述等走 StringTable，未翻译
3. **贴图覆盖范围有限** — 仅覆盖 mod 替换的贴图，非全量中文化

## 技术细节

- mod 的 `inject.bin` 通过 `VirtualProtect` patch 游戏代码实现字符串翻译
- `IIDTrans` 类 hook `StringTable::GetString` 返回中文
- 翻译表在 `config.ini` `[Trans]` 节
- 贴图替换通过替换 `repentance_zh.a` 归档实现，无需代码修改
