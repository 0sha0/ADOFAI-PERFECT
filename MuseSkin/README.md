# 阿米娅动画皮肤

由本机安装的 Muse Dash Unity Addressables 导出。`source/` 保留 Spine 3.8.99 原始骨骼和图集；`manifest.json` 记录来源 bundle、动画名称、资源大小和 SHA-256。

- `amiya.png` / `amiya.mesh`：阿米娅跑步、地面 / 空中 PERFECT 四段与 GOOD 三段打击、双押、长按及受伤动画。
- `enemies.png` / `ground.mesh` / `air.mesh`：单键敌人的平移、上升、下落、击飞动画。
- `double.png` / `double.mesh`：专用双押敌人图集和动画。
- `.mesh` 为 MSH1 格式，以每秒 60 帧烘焙 Spine 网格；运行时插值并在切换动作时短暂混合。敌人水平位置使用歌曲时钟，升降和形变使用原始骨骼动画。

将完整目录放在 **Injector 启动时的工作目录**。Injector 将该目录写入 DLL 旁的 `muse_skin.ini`，DLL 无须修改游戏工作目录；路径失效时会查找 DLL 同目录及上级目录的 MuseSkin。支持中文路径。页面会显示加载状态。

从原游戏重新提取：安装 Python `UnityPy`、`Pillow` 和 Node.js，然后在仓库根目录运行：

```powershell
npm install --prefix .reverse/muse-skin-patterns/spine-bake @pixi-spine/runtime-3.8@4.0.6 @pixi-spine/base@4.0.6 @pixi/core@7.4.3
python tools/extract_muse_skin.py "D:/Program Files (x86)/Steam/steamapps/common/Muse Dash" --skin --output MuseSkin
```

转谱不会新增冰与火的击打次数或改变判定。双押资源用于多押块的外观，次数仍以冰与火原关为准。

角色动作由喵斯快跑页面的地面 / 空中绑定键触发：默认 F/G 在地面攻击，D/S 跳跃攻击，同时按两层播放双押；无音符也能空挥。音符层和本体判定不会自动替角色选择动作。
