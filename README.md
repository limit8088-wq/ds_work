# 湛江科技学院新湖校区校园导航系统

纯 C99 + Raylib 5.0 + raygui 4.0 的桌面端校园导航程序（数据结构课程设计）。

## 功能亮点

- **校园无向带权图（邻接矩阵）**：内置新湖校区 **30 个景点**、**407 条合并道路折线**与景点详细介绍
- **核心路径算法**：
  - Dijkstra 最短路径（支持途经点与算法搜索过程可视化）
  - DFS 所有可行路径（按距离排序、分页切换、差值对比）
  - 推荐游览路线（贪心 + Dijkstra 桥接，再次点击可取消并重置视角）
- **高德双图层底图**：内置精准对齐的高德 17 级矢量地图与卫星影像，支持 **高德矢量 / 高德卫星 / 纯网格** 一键切换与透明度调节
- **交互式界面**：
  - 画布点选起终点、右键快捷菜单、关键词/编号搜索（带实时联想候选）
  - 卡片化「全部景点介绍」弹窗（分类色标、点击直达定位）
  - 「查看邻接矩阵」弹窗（默认全景一屏展示，支持切换详细滚动、冻结行列头、拖拽与悬停高亮）
  - 滚轮缩放、右键拖拽平移、`+`/`-` 缩放按钮、鹰眼小地图、日间/夜间主题、截图导出、`ESC` 快捷关闭

## 目录结构

```text
.
├── CMakeLists.txt           # 全平台 CMake 构建配置（自动拉取 raylib 5.0）
├── README.md
├── src/
│   ├── campus_graph.h       # 图结构、路径结构与算法接口声明
│   ├── campus_data.c        # 新湖校区 30 个景点与 407 条合并道路数据
│   ├── campus_algo.c        # Dijkstra / DFS / 游览路线 / 查询核心算法
│   └── main.c               # Raylib + raygui 桌面界面与交互渲染
├── third_party/
│   └── raygui.h             # raygui 4.0 单头文件 GUI 库
├── assets/
│   ├── campus_bg_vec.png    # 高德 17 级矢量底图
│   └── campus_bg_sat.png    # 高德 17 级卫星影像（含路网标注）
└── tools/
    └── campus_mapper.html   # 浏览器端高德/OSM 路网制图工具
```

## 全平台构建

需要 CMake 3.16+ 与 C99 编译器。raylib 5.0 由 CMake 自动从 GitHub 下载编译，无需预装；构建后会自动将 `assets/` 与 `campus_mapper.html` 复制到可执行文件同级目录。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

编译出的可执行文件位于 `build/`（Windows Visual Studio 多配置生成器位于 `build/Release/campus_nav.exe`）。

### Linux（Debian / Ubuntu）

```sh
sudo apt install build-essential cmake libgl1-mesa-dev libx11-dev \
  libxrandr-dev libxi-dev libxcursor-dev libxinerama-dev libasound2-dev \
  fonts-noto-cjk
```

### macOS

```sh
xcode-select --install
brew install cmake
```

中文自动使用系统自带的苹方字体。

### Windows

- **Visual Studio**：直接打开本目录作为 CMake 项目构建，或命令行运行上述 CMake 命令（已为 MSVC 配置 `/utf-8`）。
- **MinGW-w64**：

```sh
gcc src/main.c src/campus_algo.c src/campus_data.c -Isrc -Ithird_party \
  -o campus_nav.exe -std=c99 -O2 -Wall -lraylib -lopengl32 -lgdi32 -lwinmm
```

（MinGW 方式需自行安装 raylib；隐藏控制台窗口可追加 `-mwindows`。）

## 配套制图工具

[tools/campus_mapper.html](tools/campus_mapper.html) 是浏览器端路网制图工具：直接用浏览器打开即可在高德/OSM 底图上描画道路并导出 C 语言图数据（对应 `src/campus_data.c` 中的格式），无需账号与 API Key。
