#ifndef CAMPUS_GRAPH_H
#define CAMPUS_GRAPH_H

#include <stdbool.h>
#include "raylib.h"

// ============================================================================
// 一、宏定义与数据结构
// ============================================================================

#define MAX_VEX       50      // 最大景点顶点数
#define MAX_EDGE_PTS  160     // 每条道路最大中间拐点数
#define INF           999999  // 无穷大（表示两景点间不直接连通）
#define MAX_PATHS     500     // DFS 可行路径最大保存条数上限，防止大图卡顿
#define MAX_CODEPOINTS 8192   // 字体字形码点缓存上限（避免截断）
#define ENABLE_MSAA_4X 0      // 0: 优先高帧率(推荐核显); 1: 开启 4x MSAA 抗锯齿

// 逻辑画布参考尺寸（归一化坐标 [0.08, 0.92] 将映射到此矩形空间）
#define MAP_WORLD_W   1200.0f
#define MAP_WORLD_H   900.0f
// 高德扩展底图覆盖范围（四周各外扩 25%，整体 1.5x 视野，顶点坐标与比例尺不变）
#define BG_WORLD_X    (-300.0f)
#define BG_WORLD_Y    (-225.0f)
#define BG_WORLD_W    (MAP_WORLD_W + 600.0f)
#define BG_WORLD_H    (MAP_WORLD_H + 450.0f)

// 景点顶点结构体
typedef struct {
    int id;               // 景点编号（0 开始连续递增）
    char name[64];        // 景点名称
    char desc[512];       // 景点详细介绍
    float x, y;           // 归一化平面坐标 [0.08, 0.92]
} Vertex;

// 边折线中间拐点集合（归一化坐标）
typedef struct {
    Vector2 pts[MAX_EDGE_PTS];
    int count;
} EdgePolyline;

// 校园无向带权图（邻接矩阵存储）
typedef struct {
    Vertex vex[MAX_VEX];
    int adj[MAX_VEX][MAX_VEX];
    EdgePolyline edgePts[MAX_VEX][MAX_VEX]; // 每条有向视图对应的折线拐点序列
    int vexCount;
    int edgeCount;
} CampusGraph;

// 路径结果结构体（用于最短路径、游览路线、DFS 可行路径）
typedef struct {
    int nodes[MAX_VEX * 2]; // 游览路线可能包含桥接节点，预留 2*MAX_VEX 空间
    int length;             // 路径包含的顶点数
    int totalDist;          // 路径总长度（米）
} PathResult;

// 高亮模式枚举
typedef enum {
    MODE_NONE = 0,
    MODE_SHORTEST,          // Dijkstra 最短路径
    MODE_TOUR,              // 推荐游览路线
    MODE_FEASIBLE           // DFS 所有可行路径之一
} HighlightMode;

// 日间/夜间主题配色结构体
typedef struct {
    Color winBg;
    Color canvasBg;
    Color gridLine;
    Color canvasBorder;
    Color roadNormal;
    Color panelBg;
    Color panelBoxBg;
    Color panelBorder;
    Color textPrimary;
    Color textMuted;
    Color labelBg;
    Color labelText;
    Color accent;
    Color scaleColor;
} ThemeColors;

// Dijkstra 算法过程可视化步骤记录结构体
typedef struct {
    int visitOrder[MAX_VEX];
    int visitCount;
    int relaxFrom[MAX_VEX * MAX_VEX];
    int relaxTo[MAX_VEX * MAX_VEX];
    int relaxStep[MAX_VEX * MAX_VEX];
    int relaxCount;
    bool found;
    PathResult finalPath;
} DijkstraTrace;


// ---- 图数据初始化（定义于 src/campus_data.c） ----
void InitCampusGraph(CampusGraph *G);

// ---- 核心图算法与查询（定义于 src/campus_algo.c） ----
bool IsPureDigits(const char *s);
int QueryVertexInfo(const CampusGraph *G, const char *keyword, char *outBuf, int bufSize);
void FormatPathDetails(const CampusGraph *G, const PathResult *path,
                       const char *title, char *outBuf, int bufSize);
bool DijkstraShortestPath(const CampusGraph *G, int start, int end, PathResult *outPath);
bool DijkstraWithTrace(const CampusGraph *G, int start, int end, DijkstraTrace *trace);
void PlanTourRoute(const CampusGraph *G, int start, PathResult *outTour);
int FindAllFeasiblePaths(const CampusGraph *G, int start, int end, PathResult outPaths[]);
bool ComputeViaShortestPath(const CampusGraph *G, int start, int via, int end, PathResult *outPath);

#endif // CAMPUS_GRAPH_H
