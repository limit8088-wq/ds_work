#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "campus_graph.h"

// 辅助函数：判断字符串是否为纯非负整数
bool IsPureDigits(const char *s) {
    if (!s || *s == '\0') return false;
    for (int i = 0; s[i] != '\0'; i++) {
        if (!isdigit((unsigned char)s[i])) return false;
    }
    return true;
}


// ============================================================================
// 四、核心算法（查询 / Dijkstra 最短路径 / 游览路线 / DFS 回溯）
// ============================================================================

// 算法 1：景点信息查询（支持编号精确查询或名称/简介关键词模糊查询 strstr）
// 返回匹配的第一个顶点下标，未找到返回 -1，并将详情与相邻道路写入 outBuf
int QueryVertexInfo(const CampusGraph *G, const char *keyword, char *outBuf, int bufSize) {
    if (!keyword || keyword[0] == '\0') {
        snprintf(outBuf, bufSize, "请输入景点编号或名称关键词进行查询。");
        return -1;
    }

    int target = -1;
    if (IsPureDigits(keyword)) {
        int id = atoi(keyword);
        if (id >= 0 && id < G->vexCount) target = id;
    }

    if (target == -1) {
        // 先在名称中模糊匹配，未果再在简介中模糊匹配
        for (int i = 0; i < G->vexCount; i++) {
            if (strstr(G->vex[i].name, keyword) != NULL) {
                target = i;
                break;
            }
        }
        if (target == -1) {
            for (int i = 0; i < G->vexCount; i++) {
                if (strstr(G->vex[i].desc, keyword) != NULL) {
                    target = i;
                    break;
                }
            }
        }
    }

    if (target == -1) {
        snprintf(outBuf, bufSize, "未找到匹配「%s」的景点，请检查编号或关键词。", keyword);
        return -1;
    }

    const Vertex *v = &G->vex[target];
    int offset = snprintf(outBuf, bufSize,
                          "【景点信息】[%d] %s\n"
                          "简介：%s\n\n"
                          "【直接相连道路】\n",
                          v->id, v->name, v->desc);

    int neighborCount = 0;
    for (int j = 0; j < G->vexCount; j++) {
        if (j != target && G->adj[target][j] < INF) {
            neighborCount++;
            offset += snprintf(outBuf + offset, bufSize - offset,
                               " • [%d] %s （距离 %d 米）\n",
                               j, G->vex[j].name, G->adj[target][j]);
            if (offset >= bufSize - 64) break;
        }
    }
    if (neighborCount == 0) {
        snprintf(outBuf + offset, bufSize - offset, " （暂无直连道路）\n");
    }
    return target;
}

// 格式化输出单条路径详情（路径序列 + 步行时间估算 + 分段距离 + 总距离）
void FormatPathDetails(const CampusGraph *G, const PathResult *path,
                              const char *title, char *outBuf, int bufSize) {
    int walkMins = (path->totalDist + 77) / 78; // 校园步行均速 78 米/分钟，向上取整
    if (walkMins < 1) walkMins = 1;
    int off = snprintf(outBuf, bufSize,
                       "【%s】\n总距离：%d 米  |  预计步行约 %d 分钟（途经 %d 个景点）\n\n路径序列：\n",
                       title, path->totalDist, walkMins, path->length);
    for (int i = 0; i < path->length; i++) {
        int id = path->nodes[i];
        off += snprintf(outBuf + off, bufSize - off, "[%d]%s", id, G->vex[id].name);
        if (i < path->length - 1) {
            off += snprintf(outBuf + off, bufSize - off, " -> ");
        }
        if (off >= bufSize - 128) break;
    }

    off += snprintf(outBuf + off, bufSize - off, "\n\n分段距离：\n");
    for (int i = 0; i < path->length - 1; i++) {
        int u = path->nodes[i];
        int v = path->nodes[i + 1];
        int d = G->adj[u][v];
        off += snprintf(outBuf + off, bufSize - off,
                        " %d. %s -> %s ：%d 米\n",
                        i + 1, G->vex[u].name, G->vex[v].name, d);
        if (off >= bufSize - 64) break;
    }
}

// 算法 2：Dijkstra 单源最短路径算法
// 计算 start 到 end 的最短路径，存入 outPath；连通返回 true，不连通返回 false
bool DijkstraShortestPath(const CampusGraph *G, int start, int end, PathResult *outPath) {
    int n = G->vexCount;
    if (start < 0 || start >= n || end < 0 || end >= n) return false;

    int dist[MAX_VEX];
    int prev[MAX_VEX];
    bool visited[MAX_VEX];

    for (int i = 0; i < n; i++) {
        dist[i] = INF;
        prev[i] = -1;
        visited[i] = false;
    }
    dist[start] = 0;

    // 主循环：每次从未访问集合中选取距离最小的顶点 u 进行松弛
    for (int step = 0; step < n; step++) {
        int u = -1;
        int minD = INF;
        for (int i = 0; i < n; i++) {
            if (!visited[i] && dist[i] < minD) {
                minD = dist[i];
                u = i;
            }
        }
        if (u == -1 || u == end) break;
        visited[u] = true;

        for (int v = 0; v < n; v++) {
            if (!visited[v] && G->adj[u][v] < INF) {
                int newDist = dist[u] + G->adj[u][v];
                if (newDist < dist[v]) {
                    dist[v] = newDist;
                    prev[v] = u;
                }
            }
        }
    }

    if (dist[end] >= INF) return false;

    // 逆向回溯前驱数组还原路径
    int rev[MAX_VEX];
    int cnt = 0;
    for (int cur = end; cur != -1; cur = prev[cur]) {
        rev[cnt++] = cur;
    }

    outPath->length = cnt;
    outPath->totalDist = dist[end];
    for (int i = 0; i < cnt; i++) {
        outPath->nodes[i] = rev[cnt - 1 - i];
    }
    return true;
}

// 带步骤记录的 Dijkstra 算法（用于「演示算法过程」可视化动画）
bool DijkstraWithTrace(const CampusGraph *G, int start, int end, DijkstraTrace *trace) {
    int n = G->vexCount;
    trace->visitCount = 0;
    trace->relaxCount = 0;
    trace->found = false;
    trace->finalPath.length = 0;
    trace->finalPath.totalDist = 0;
    if (start < 0 || start >= n || end < 0 || end >= n) return false;

    int dist[MAX_VEX];
    int prev[MAX_VEX];
    bool visited[MAX_VEX];
    for (int i = 0; i < n; i++) {
        dist[i] = INF;
        prev[i] = -1;
        visited[i] = false;
    }
    dist[start] = 0;

    for (int step = 0; step < n; step++) {
        int u = -1;
        int minD = INF;
        for (int i = 0; i < n; i++) {
            if (!visited[i] && dist[i] < minD) {
                minD = dist[i];
                u = i;
            }
        }
        if (u == -1) break;
        visited[u] = true;
        int curStepIdx = trace->visitCount;
        trace->visitOrder[trace->visitCount++] = u;

        if (u == end) break;

        for (int v = 0; v < n; v++) {
            if (!visited[v] && G->adj[u][v] < INF) {
                int newDist = dist[u] + G->adj[u][v];
                if (newDist < dist[v]) {
                    dist[v] = newDist;
                    prev[v] = u;
                    if (trace->relaxCount < MAX_VEX * MAX_VEX) {
                        trace->relaxFrom[trace->relaxCount] = u;
                        trace->relaxTo[trace->relaxCount] = v;
                        trace->relaxStep[trace->relaxCount] = curStepIdx;
                        trace->relaxCount++;
                    }
                }
            }
        }
    }

    if (dist[end] >= INF) return false;

    int rev[MAX_VEX];
    int cnt = 0;
    for (int cur = end; cur != -1; cur = prev[cur]) {
        rev[cnt++] = cur;
    }
    trace->finalPath.length = cnt;
    trace->finalPath.totalDist = dist[end];
    for (int i = 0; i < cnt; i++) {
        trace->finalPath.nodes[i] = rev[cnt - 1 - i];
    }
    trace->found = true;
    return true;
}

// 算法 3：推荐游览路线规划（最近邻贪心 + 局部死胡同 Dijkstra 桥接）
// 从 start 出发，尽可能串联全校所有可达景点
void PlanTourRoute(const CampusGraph *G, int start, PathResult *outTour) {
    int n = G->vexCount;
    bool visited[MAX_VEX] = { false };
    outTour->length = 0;
    outTour->totalDist = 0;
    if (start < 0 || start >= n) return;

    int cur = start;
    visited[cur] = true;
    outTour->nodes[outTour->length++] = cur;

    while (1) {
        // 1. 优先在当前顶点的直接邻居中寻找未访问且距离最近的景点
        int nextV = -1;
        int minEdge = INF;
        for (int v = 0; v < n; v++) {
            if (!visited[v] && G->adj[cur][v] < minEdge) {
                minEdge = G->adj[cur][v];
                nextV = v;
            }
        }

        if (nextV != -1) {
            outTour->nodes[outTour->length++] = nextV;
            outTour->totalDist += minEdge;
            visited[nextV] = true;
            cur = nextV;
            continue;
        }

        // 2. 若当前处于局部死胡同，使用 Dijkstra 寻找距离最近的未访问景点并桥接过去
        int bestTarget = -1;
        PathResult bestBridge;
        bestBridge.totalDist = INF;

        for (int v = 0; v < n; v++) {
            if (!visited[v]) {
                PathResult bridge;
                if (DijkstraShortestPath(G, cur, v, &bridge)) {
                    if (bridge.totalDist < bestBridge.totalDist) {
                        bestBridge = bridge;
                        bestTarget = v;
                    }
                }
            }
        }

        if (bestTarget == -1) {
            // 所有可达景点均已游览完毕
            break;
        }

        // 将桥接路径追加到游览路线中（跳过下标 0，因为它是 cur 本身）
        for (int i = 1; i < bestBridge.length; i++) {
            int node = bestBridge.nodes[i];
            if (outTour->length < MAX_VEX * 2) {
                outTour->nodes[outTour->length++] = node;
            }
            visited[node] = true;
        }
        outTour->totalDist += bestBridge.totalDist;
        cur = bestTarget;
    }
}

// 算法 4：DFS + 回溯法查询两点间所有不重复顶点的简单可行路径
static void DFSBacktrack(const CampusGraph *G, int cur, int end,
                         bool visited[], int stack[], int depth, int curDist,
                         PathResult outPaths[], int *outCount) {
    if (*outCount >= MAX_PATHS) return;

    if (cur == end) {
        PathResult *p = &outPaths[*outCount];
        p->length = depth;
        p->totalDist = curDist;
        for (int i = 0; i < depth; i++) {
            p->nodes[i] = stack[i];
        }
        (*outCount)++;
        return;
    }

    for (int v = 0; v < G->vexCount; v++) {
        if (!visited[v] && G->adj[cur][v] < INF) {
            visited[v] = true;
            stack[depth] = v;
            DFSBacktrack(G, v, end, visited, stack, depth + 1, curDist + G->adj[cur][v], outPaths, outCount);
            visited[v] = false; // 回溯恢复状态
            if (*outCount >= MAX_PATHS) return;
        }
    }
}

static int ComparePathByDist(const void *a, const void *b) {
    const PathResult *pa = (const PathResult *)a;
    const PathResult *pb = (const PathResult *)b;
    return (pa->totalDist - pb->totalDist);
}

int FindAllFeasiblePaths(const CampusGraph *G, int start, int end, PathResult outPaths[]) {
    int count = 0;
    if (start < 0 || start >= G->vexCount || end < 0 || end >= G->vexCount) return 0;
    if (start == end) return 0;

    bool visited[MAX_VEX] = { false };
    int stack[MAX_VEX];
    visited[start] = true;
    stack[0] = start;

    DFSBacktrack(G, start, end, visited, stack, 1, 0, outPaths, &count);
    if (count > 1) {
        qsort(outPaths, count, sizeof(PathResult), ComparePathByDist);
    }
    return count;
}


// 计算带途经点的两段组合最短路径 (start -> via -> end)
bool ComputeViaShortestPath(const CampusGraph *G, int start, int via, int end, PathResult *outPath) {
    if (via < 0 || via >= G->vexCount || via == start || via == end) {
        return DijkstraShortestPath(G, start, end, outPath);
    }
    PathResult p1, p2;
    if (!DijkstraShortestPath(G, start, via, &p1)) return false;
    if (!DijkstraShortestPath(G, via, end, &p2)) return false;

    outPath->length = 0;
    outPath->totalDist = p1.totalDist + p2.totalDist;
    for (int i = 0; i < p1.length && outPath->length < MAX_VEX * 2; i++) {
        outPath->nodes[outPath->length++] = p1.nodes[i];
    }
    for (int i = 1; i < p2.length && outPath->length < MAX_VEX * 2; i++) {
        outPath->nodes[outPath->length++] = p2.nodes[i];
    }
    return true;
}

