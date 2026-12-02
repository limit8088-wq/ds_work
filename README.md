# 湛江科技学院新湖校区校园导航系统

纯 C99 + Raylib 5.0 + raygui 的桌面端校园导航程序（数据结构课程设计）。

## 功能

- 校园无向带权图（邻接矩阵存储），50 个景点、道路折线数据内置于程序
- Dijkstra 最短路径（带过程可视化）、DFS 所有可行路径、推荐游览路线
- 画布点选起终点、关键词/编号搜索、景点详情、邻接矩阵查看
- 鼠标滚轮缩放、右键拖拽平移、鹰眼小地图、日间/夜间主题、保存截图
- 同级目录放 `campus_bg.png` 时自动用作地图底图，否则渲染网格底图

## 全平台构建

需要 CMake 3.16+ 与 C 编译器。raylib 5.0 由 CMake 自动从 GitHub 下载编译，无需预装。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

编译出的可执行文件在 `build/` 目录（Windows 下为 `campus_nav.exe`）。

### Linux（Debian/Ubuntu）

先装编译器与图形依赖：

```sh
sudo apt install build-essential cmake libgl1-mesa-dev libx11-dev \
  libxrandr-dev libxi-dev libxcursor-dev libxinerama-dev libasound2-dev
```

中文显示需要系统中文字体，如 Noto Sans CJK 或文泉驿微米黑：

```sh
sudo apt install fonts-noto-cjk fonts-wqy-microhei
```

### macOS

```sh
xcode-select --install
brew install cmake
```

中文使用系统自带的苹方字体，无需额外安装。

### Windows

- Visual Studio：直接打开本目录作为 CMake 项目构建；或
- MinGW-w64（w64devkit）：

```sh
gcc campus_nav.c -o campus_nav.exe -std=c99 -O2 -Wall -lraylib -lopengl32 -lgdi32 -lwinmm
```

（MinGW 方式需自行安装 raylib；隐藏后台控制台窗口可追加 `-mwindows`。）

中文使用系统自带的微软雅黑/黑体/宋体。

## 配套工具

`campus_mapper.html` 是路网制图工具：用浏览器打开即可，在高德/OSM 底图上
描画道路、导出 C 语言图数据（与 `campus_nav.c` 内置数据格式对应），数据保存在
浏览器 localStorage 中，无需联网账号、免 Key。

## 目录结构

| 文件 | 说明 |
| --- | --- |
| `campus_nav.c` | 主程序源码（图结构、Dijkstra/DFS、界面，全部功能） |
| `raygui.h` | raygui 4.0 单头文件 GUI 库 |
| `campus_mapper.html` | 浏览器端路网制图工具 |
| `CMakeLists.txt` | 全平台构建配置 |

## 说明

- 本仓库只含源码，不含编译产物；各平台请按上文自行编译。
- `campus_bg.png`（可选底图）不随仓库提供，需要时自行放入可执行文件同级目录。
