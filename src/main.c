/*
 * ============================================================================
 * 《湛江科技学院新湖校区校园导航系统》 - 纯 C99 + Raylib 5.0 + raygui 桌面端
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include <time.h>

#include "raylib.h"

#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include "campus_graph.h"

// ============================================================================
// 二、字体加载与辅助工具函数
// ============================================================================

// 向码点数组中去重添加单个 Unicode 码点
static void AddCodepointUnique(int *arr, int *count, int maxCount, int cp) {
    if (cp <= 0 || *count >= maxCount) return;
    for (int i = 0; i < *count; i++) {
        if (arr[i] == cp) return;
    }
    arr[(*count)++] = cp;
}

// 扫描 UTF-8 字符串并提取所有不重复码点
static void CollectCodepointsFromUTF8(const char *text, int *arr, int *count, int maxCount) {
    if (!text) return;
    const char *p = text;
    while (*p != '\0') {
        int byteSize = 0;
        int cp = GetCodepointNext(p, &byteSize);
        if (byteSize <= 0) break;
        AddCodepointUnique(arr, count, maxCount, cp);
        p += byteSize;
    }
}

// ---- TTC 字体集合支持 -------------------------------------------------------
// raylib 5.0 底层用 stb_truetype 加载字体，只能读独立 TTF，读不了 .ttc 集合
// （微软雅黑、苹方、Noto CJK、文泉驿全是 .ttc，不经处理会加载失败）。
// 以下函数把集合中指定序号的字体提取为独立 TTF 字节流再交给 raylib。
// 非 TTC 文件直接返回原内容的拷贝。

// 大端读取 16/32 位无符号整数
static unsigned short ReadU16BE(const unsigned char *p) { return (unsigned short)((p[0] << 8) | p[1]); }
static unsigned int ReadU32BE(const unsigned char *p) { return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) | ((unsigned int)p[2] << 8) | (unsigned int)p[3]; }
static void WriteU16BE(unsigned char *p, unsigned short v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)(v & 0xFF); }
static void WriteU32BE(unsigned char *p, unsigned int v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)((v >> 16) & 0xFF); p[2] = (unsigned char)((v >> 8) & 0xFF); p[3] = (unsigned char)(v & 0xFF); }

// 从字体文件提取一字体，返回 malloc 的字节流（调用方 free），失败返回 NULL。
static unsigned char *ExtractFontFace(const char *path, int faceIndex, int *outSize)
{
    *outSize = 0;
    int dataSize = 0;
    unsigned char *data = LoadFileData(path, &dataSize);
    if (!data || dataSize < 12) { if (data) UnloadFileData(data); return NULL; }

    // 非 TTC：直接返回原内容
    if (memcmp(data, "ttcf", 4) != 0) { *outSize = dataSize; return data; }

    if (dataSize < 16) { UnloadFileData(data); return NULL; }
    unsigned int numFonts = ReadU32BE(data + 8);
    if (faceIndex < 0 || (unsigned int)faceIndex >= numFonts) { UnloadFileData(data); return NULL; }
    if (12u + numFonts * 4u > (unsigned int)dataSize) { UnloadFileData(data); return NULL; }
    unsigned int faceOffset = ReadU32BE(data + 12 + faceIndex * 4);
    if (faceOffset + 12u > (unsigned int)dataSize) { UnloadFileData(data); return NULL; }

    const unsigned char *face = data + faceOffset;
    unsigned short numTables = ReadU16BE(face + 4);
    if (faceOffset + 12u + (unsigned int)numTables * 16u > (unsigned int)dataSize) { UnloadFileData(data); return NULL; }

    // 新文件大小：12 字节偏移表 + 目录 + 各表数据（4 字节对齐）
    unsigned int outLen = 12u + (unsigned int)numTables * 16u;
    for (int i = 0; i < numTables; i++) {
        const unsigned char *rec = face + 12 + i * 16;
        unsigned int len = ReadU32BE(rec + 12);
        outLen += (len + 3u) & ~3u;
    }
    unsigned char *out = (unsigned char *)malloc(outLen);
    if (!out) { UnloadFileData(data); return NULL; }

    // 偏移表
    memcpy(out, face, 4);                        // sfnt version
    WriteU16BE(out + 4, numTables);
    unsigned short maxPow2 = 1, entrySelector = 0;
    while ((unsigned short)(maxPow2 << 1) <= numTables) { maxPow2 = (unsigned short)(maxPow2 << 1); entrySelector++; }
    WriteU16BE(out + 6, (unsigned short)(maxPow2 * 16));                 // searchRange
    WriteU16BE(out + 8, entrySelector);
    WriteU16BE(out + 10, (unsigned short)(numTables * 16 - maxPow2 * 16)); // rangeShift

    // 目录 + 表数据（表内容不变，校验和沿用原值）
    unsigned int cursor = 12u + (unsigned int)numTables * 16u;
    for (int i = 0; i < numTables; i++) {
        const unsigned char *rec = face + 12 + i * 16;
        unsigned int tblOffset = ReadU32BE(rec + 8);
        unsigned int tblLength = ReadU32BE(rec + 12);
        unsigned char *outRec = out + 12 + i * 16;
        memcpy(outRec, rec, 4);                  // tag
        memcpy(outRec + 4, rec + 4, 4);           // checksum
        WriteU32BE(outRec + 8, cursor);           // 新偏移
        WriteU32BE(outRec + 12, tblLength);
        if (tblLength > 0 && tblOffset + tblLength <= (unsigned int)dataSize) {
            memcpy(out + cursor, data + tblOffset, tblLength);
        }
        cursor += (tblLength + 3u) & ~3u;
    }

    UnloadFileData(data);
    *outSize = (int)outLen;
    return out;
}

// 加载系统自带中文字体并收集全程序所需的全部 UTF-8 字符集，彻底防止中文乱码
static Font LoadCampusChineseFont(const CampusGraph *G, int fontSize) {
    int codepoints[MAX_CODEPOINTS];
    int cpCount = 0;

    // 1. 基础 ASCII 可见字符 (32..126)
    for (int c = 32; c <= 126; c++) {
        AddCodepointUnique(codepoints, &cpCount, MAX_CODEPOINTS, c);
    }

    // 2. 界面静态文本库（涵盖所有 UI 按钮、图例、弹窗、提示语、算法输出及常用兜底字库）
    const char *uiTextBank =
        "湛江科技学院新湖校区校园导航系统控制台"
        "重置视角画布点选起终点模式：开启关闭显示全部边权"
        "绿点:起点红点:终点黄点:选中滚轮缩放右键拖拽"
        "欢迎使用湛江科技学院新湖校区校园导航系统！"
        "左键点击画布景点可查看详情与直连道路。"
        "选择起点与终点后，可查询最短路径、所有可行路径或推荐游览路线。"
        "鼠标滚轮缩放地图，右键拖拽平移画布。"
        "关键词或编号搜索查询请输入景点名称或编号"
        "起点终点上一条下一条切换导航起点导航终点"
        "最短路径所有可行路径推荐游览路线清除高亮"
        "全部景点介绍查看邻接矩阵全校景点介绍一览（支持鼠标滚轮滚动）"
        "校园无向带权图邻接矩阵单位：米表示不直接相连"
        "全景视图详细滚动支持拖拽滚动条与滚轮横向放大角同悬停单元格查看对应两点距离"
        "点击卡片可定位景点匹配候选按键关闭"
        "高德矢量卫星网格底图"
        "详情与查询结果提示信息已清除画布路径高亮"
        "相邻景点直连道路米总距离总路程分段距离途经个景点"
        "条可行路径第当前预览已达上限暂无直连道路暂无详细介绍"
        "起点与终点相同，无需移动！请先选择不同的起终点。"
        "未找到从起点到终点的连通路径！未找到匹配的景点，请检查编号或关键词。"
        "画布点选已将起点设为终点设为请继续点击画布上的目标景点作为终点。"
        "当前区间可点击右侧算法按钮查询。"
        "已加载底图使用默认网格背景编号名称详细介绍矩阵"
        "关闭弹窗滚轮上下滚动查看贪心桥接覆盖全校可达景点"
        "路径序列：、，。！？：；（）「」【】《》“”‘’—…·∞↔→•±×°"
        "起终日夜间模式切换算法演示过程正在搜索呼出快捷菜单简"
        "设为从这里开始游览查看详情预计步行约分钟每确定第个节点寻路中已"
        "互换途经点清除底图透明度保存截图比最短路多走鹰眼图折叠展开"
        "教学区餐饮生活运动出入口点选无路线规划定位结果详情悬停联动业公厅商寓栋楼球站苑馆"
        // 兜底安全字库：数字、颜色、方位、交互、校园地标与导航常用汉字
        "零一二三四五六七八九十百千万亿第"
        "红橙黄绿青蓝紫黑白灰粉棕金银"
        "东西南北中左右上下前后内外旁侧顶底"
        "选中取消确认重置关闭开启缩放拖拽平移点击右键左键滚轮搜索查询清空保存导入导出复制粘贴"
        "教学实验行政图书体育宿舍食堂饭堂操场田径游泳大门南门北门东门西门湖桥路道广场停车超市快递医院"
        "映采映霞余晖沐风标枪青藤博学博思敏行致知致远格物音舞知行笃行一期二期室外进行下方";

    CollectCodepointsFromUTF8(uiTextBank, codepoints, &cpCount, MAX_CODEPOINTS);

    // 3. 动态扫描图中所有景点的名称与详细介绍
    for (int i = 0; i < G->vexCount; i++) {
        CollectCodepointsFromUTF8(G->vex[i].name, codepoints, &cpCount, MAX_CODEPOINTS);
        CollectCodepointsFromUTF8(G->vex[i].desc, codepoints, &cpCount, MAX_CODEPOINTS);
    }

    // 4. 按平台依次尝试加载系统自带中文字体（path 为字体文件，face 为 TTC 内序号：
    //    Noto CJK 集合内 0=JP 1=KR 2=SC 3=TC 4=HK，中文界面取 SC）
    typedef struct { const char *path; int face; } FontCandidate;
#if defined(_WIN32)
    static const FontCandidate fontCandidates[] = {
        { "C:/Windows/Fonts/msyh.ttc", 0 },
        { "C:/Windows/Fonts/msyh.ttf", 0 },
        { "C:/Windows/Fonts/simhei.ttf", 0 },
        { "C:/Windows/Fonts/simsun.ttc", 0 },
        { "C:/Windows/Fonts/Deng.ttf", 0 }
    };
#elif defined(__APPLE__)
    static const FontCandidate fontCandidates[] = {
        { "/System/Library/Fonts/PingFang.ttc", 0 },
        { "/System/Library/Fonts/STHeiti Light.ttc", 0 },
        { "/System/Library/Fonts/STHeiti Medium.ttc", 0 },
        { "/Library/Fonts/Arial Unicode.ttf", 0 },
        { "/System/Library/Fonts/Helvetica.ttc", 0 }
    };
#else
    /* Linux / 其他 Unix：Noto CJK、文泉驿、Droid Sans Fallback */
    static const FontCandidate fontCandidates[] = {
        { "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", 2 },
        { "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc", 2 },
        { "/usr/share/fonts/opentype/noto/NotoSerifCJK-Regular.ttc", 2 },
        { "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc", 0 },
        { "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc", 0 },
        { "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf", 0 },
        { "/usr/share/fonts/truetype/arphic/uming.ttc", 0 }
    };
#endif
    const int fontCandidateCount = (int)(sizeof(fontCandidates) / sizeof(fontCandidates[0]));

    Font font = { 0 };
    for (int i = 0; i < fontCandidateCount; i++) {
        if (!FileExists(fontCandidates[i].path)) continue;
        int ttfSize = 0;
        unsigned char *ttfData = ExtractFontFace(fontCandidates[i].path, fontCandidates[i].face, &ttfSize);
        if (!ttfData) continue;
        font = LoadFontFromMemory(".ttf", ttfData, ttfSize, fontSize, codepoints, cpCount);
        free(ttfData);
        if (font.texture.id > 0) {
            SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
            return font;
        }
    }

    // 兜底：若各平台字体均缺失，返回默认字体（中文可能无法显示）
    font = GetFontDefault();
    return font;
}

// 辅助函数：将归一化坐标转换为画布世界坐标
static Vector2 GetVertexWorldPos(const Vertex *v) {
    return (Vector2){ v->x * MAP_WORLD_W, v->y * MAP_WORLD_H };
}

// 辅助函数：支持 UTF-8 自动换行与垂直滚动的文本渲染（内部实现，可选是否开启独立裁剪区）
static void DrawTextWrappedUTF8Ex(Font font, const char *text, Rectangle bounds,
                                  float fontSize, float spacing, Color color,
                                  float scrollY, float *outContentHeight, bool useScissor) {
    if (!text) {
        if (outContentHeight) *outContentHeight = 0.0f;
        return;
    }

    float lineHeight = fontSize * 1.38f;
    float curX = bounds.x;
    float curY = bounds.y - scrollY;
    float maxX = bounds.x + bounds.width;

    if (useScissor) {
        BeginScissorMode((int)bounds.x, (int)bounds.y, (int)bounds.width, (int)bounds.height);
    }

    const char *p = text;
    char utf8Buf[8];
    while (*p != '\0') {
        if (*p == '\n') {
            curX = bounds.x;
            curY += lineHeight;
            p++;
            continue;
        }
        int byteSize = 0;
        GetCodepointNext(p, &byteSize);
        if (byteSize <= 0) break;

        int copyLen = (byteSize < 7) ? byteSize : 7;
        memcpy(utf8Buf, p, copyLen);
        utf8Buf[copyLen] = '\0';

        Vector2 chSize = MeasureTextEx(font, utf8Buf, fontSize, spacing);
        float advance = chSize.x + spacing;

        if (curX + chSize.x > maxX && curX > bounds.x) {
            curX = bounds.x;
            curY += lineHeight;
        }

        // 仅在可视区域附近绘制
        if (curY + lineHeight >= bounds.y && curY <= bounds.y + bounds.height) {
            DrawTextEx(font, utf8Buf, (Vector2){ curX, curY }, fontSize, spacing, color);
        }

        curX += advance;
        p += byteSize;
    }

    if (useScissor) {
        EndScissorMode();
    }

    if (outContentHeight) {
        *outContentHeight = (curY + lineHeight) - (bounds.y - scrollY);
    }
}

static void DrawTextWrappedUTF8(Font font, const char *text, Rectangle bounds,
                                float fontSize, float spacing, Color color,
                                float scrollY, float *outContentHeight) {
    DrawTextWrappedUTF8Ex(font, text, bounds, fontSize, spacing, color, scrollY, outContentHeight, true);
}

// 辅助函数：测量 UTF-8 自动换行文本所需总高度（不绘制）
static float MeasureTextWrappedHeightUTF8(Font font, const char *text, float maxWidth,
                                          float fontSize, float spacing) {
    if (!text || text[0] == '\0') return fontSize * 1.38f;
    float lineHeight = fontSize * 1.38f;
    float curX = 0.0f;
    float curY = 0.0f;
    const char *p = text;
    char utf8Buf[8];
    while (*p != '\0') {
        if (*p == '\n') {
            curX = 0.0f;
            curY += lineHeight;
            p++;
            continue;
        }
        int byteSize = 0;
        GetCodepointNext(p, &byteSize);
        if (byteSize <= 0) break;
        int copyLen = (byteSize < 7) ? byteSize : 7;
        memcpy(utf8Buf, p, copyLen);
        utf8Buf[copyLen] = '\0';
        Vector2 chSize = MeasureTextEx(font, utf8Buf, fontSize, spacing);
        if (curX + chSize.x > maxWidth && curX > 0.0f) {
            curX = 0.0f;
            curY += lineHeight;
        }
        curX += chSize.x + spacing;
        p += byteSize;
    }
    return curY + lineHeight;
}

// ============================================================================
// 五、画布渲染与模态弹窗渲染
// ============================================================================

// 判断边 (u, v) 是否在当前高亮路径中
static bool IsEdgeInPath(const PathResult *path, int u, int v) {
    if (!path || path->length < 2) return false;
    for (int i = 0; i < path->length - 1; i++) {
        int a = path->nodes[i];
        int b = path->nodes[i + 1];
        if ((a == u && b == v) || (a == v && b == u)) return true;
    }
    return false;
}

// 判断顶点 id 是否在当前高亮路径中
static bool IsVertexInPath(const PathResult *path, int id) {
    if (!path) return false;
    for (int i = 0; i < path->length; i++) {
        if (path->nodes[i] == id) return true;
    }
    return false;
}

// 平滑折线绘制函数：跳过重合点，仅在明显拐角用 8 边形 DrawPoly 补圆，大幅减少顶点数
static void DrawSmoothPolyline(const Vector2 *pts, int count, float thick, Color color) {
    if (!pts || count < 2 || thick <= 0.0f) return;

    Vector2 fPts[MAX_EDGE_PTS + 2];
    int fCnt = 0;
    fPts[fCnt++] = pts[0];
    for (int i = 1; i < count; i++) {
        float dx = pts[i].x - fPts[fCnt - 1].x;
        float dy = pts[i].y - fPts[fCnt - 1].y;
        if (dx * dx + dy * dy >= 1.0f || i == count - 1) {
            if (i == count - 1 && fCnt > 1 && (dx * dx + dy * dy < 0.0001f)) continue;
            fPts[fCnt++] = pts[i];
        }
    }
    if (fCnt < 2) return;

    float radius = thick * 0.5f;
    for (int i = 0; i < fCnt - 1; i++) {
        DrawLineEx(fPts[i], fPts[i + 1], thick, color);
    }

    // 使用 8 边形 DrawPoly 替代高精度 36 边 DrawCircleV，顶点数减少约 75%
    bool isThick = (thick >= 4.0f);
    if (isThick) {
        DrawPoly(fPts[0], 8, radius, 0.0f, color);
        DrawPoly(fPts[fCnt - 1], 8, radius, 0.0f, color);
    }
    for (int i = 1; i < fCnt - 1; i++) {
        if (isThick) {
            DrawPoly(fPts[i], 8, radius, 0.0f, color);
        } else {
            // 普通细线仅在相邻两段夹角明显时补圆（dot < 0.96）
            float ax = fPts[i].x - fPts[i - 1].x;
            float ay = fPts[i].y - fPts[i - 1].y;
            float bx = fPts[i + 1].x - fPts[i].x;
            float by = fPts[i + 1].y - fPts[i].y;
            float la = hypotf(ax, ay);
            float lb = hypotf(bx, by);
            if (la > 0.001f && lb > 0.001f) {
                float dot = (ax * bx + ay * by) / (la * lb);
                if (dot < 0.96f) {
                    DrawPoly(fPts[i], 8, radius, 0.0f, color);
                }
            }
        }
    }
}

// 获取边 (u, v) 在画布世界坐标系下的完整折线点列（起点 + 中间拐点 + 终点）
static int GetEdgeWorldPolyline(const CampusGraph *G, int u, int v, Vector2 outPts[], int maxPts) {
    if (maxPts < 2) return 0;
    int cnt = 0;
    outPts[cnt++] = GetVertexWorldPos(&G->vex[u]);
    const EdgePolyline *ep = &G->edgePts[u][v];
    for (int i = 0; i < ep->count && cnt < maxPts - 1; i++) {
        outPts[cnt++] = (Vector2){ ep->pts[i].x * MAP_WORLD_W, ep->pts[i].y * MAP_WORLD_H };
    }
    outPts[cnt++] = GetVertexWorldPos(&G->vex[v]);
    return cnt;
}

// 计算折线点列的几何中点（用于放置距离标注）
static Vector2 GetPolylineMidpoint(const Vector2 pts[], int count) {
    if (count <= 0) return (Vector2){ 0, 0 };
    if (count == 1) return pts[0];
    float totalLen = 0.0f;
    float segLens[MAX_EDGE_PTS + 2];
    for (int i = 0; i < count - 1; i++) {
        float d = hypotf(pts[i + 1].x - pts[i].x, pts[i + 1].y - pts[i].y);
        segLens[i] = d;
        totalLen += d;
    }
    if (totalLen < 0.001f) return pts[0];
    float half = totalLen * 0.5f;
    for (int i = 0; i < count - 1; i++) {
        if (half <= segLens[i] || i == count - 2) {
            float t = (segLens[i] > 0.001f) ? (half / segLens[i]) : 0.0f;
            if (t > 1.0f) t = 1.0f;
            return (Vector2){
                pts[i].x + (pts[i + 1].x - pts[i].x) * t,
                pts[i].y + (pts[i + 1].y - pts[i].y) * t
            };
        }
        half -= segLens[i];
    }
    return pts[0];
}

#define MAX_ANIM_PTS (MAX_VEX * 2 * (MAX_EDGE_PTS + 2))

// 高亮路径运动球弧长缓存结构体（避免每帧重新展开并保证按真实像素弧长匀速推进）
typedef struct {
    Vector2 animPts[MAX_ANIM_PTS];
    float cumDist[MAX_ANIM_PTS]; // 从起点到 animPts[i] 的累计像素弧长
    int ptCount;
    float totalLen;              // 整条路径总像素长度
    float animDist;              // 当前已走过的世界像素距离
} PathAnimCache;

// 路径确定时，展开全部顶点与折线拐点并预计算累计弧长（跳过距离 < 0.01f 的重合点）
static void BuildPathAnimCache(const CampusGraph *G, const PathResult *path, PathAnimCache *cache) {
    cache->ptCount = 0;
    cache->totalLen = 0.0f;
    cache->animDist = 0.0f;
    if (!path || path->length < 2) return;

    cache->animPts[0] = GetVertexWorldPos(&G->vex[path->nodes[0]]);
    cache->cumDist[0] = 0.0f;
    cache->ptCount = 1;

    for (int i = 0; i < path->length - 1; i++) {
        int u = path->nodes[i];
        int v = path->nodes[i + 1];
        const EdgePolyline *ep = &G->edgePts[u][v];

        for (int k = 0; k < ep->count; k++) {
            if (cache->ptCount >= MAX_ANIM_PTS) break;
            Vector2 pt = { ep->pts[k].x * MAP_WORLD_W, ep->pts[k].y * MAP_WORLD_H };
            Vector2 prev = cache->animPts[cache->ptCount - 1];
            float d = hypotf(pt.x - prev.x, pt.y - prev.y);
            if (d >= 0.01f) {
                cache->totalLen += d;
                cache->animPts[cache->ptCount] = pt;
                cache->cumDist[cache->ptCount] = cache->totalLen;
                cache->ptCount++;
            }
        }

        if (cache->ptCount < MAX_ANIM_PTS) {
            Vector2 vPos = GetVertexWorldPos(&G->vex[v]);
            Vector2 prev = cache->animPts[cache->ptCount - 1];
            float d = hypotf(vPos.x - prev.x, vPos.y - prev.y);
            if (d >= 0.01f) {
                cache->totalLen += d;
                cache->animPts[cache->ptCount] = vPos;
                cache->cumDist[cache->ptCount] = cache->totalLen;
                cache->ptCount++;
            }
        }
    }
}

// 绘制沿高亮折线路径按真实弧长匀速循环移动的动态光点
static void DrawPathMovingDot(const PathAnimCache *cache) {
    if (!cache || cache->ptCount < 2 || cache->totalLen < 1.0f) return;

    float target = cache->animDist;
    if (target < 0.0f) target = 0.0f;
    if (target > cache->totalLen) target = cache->totalLen;

    // 二分查找当前弧长所在的子段
    int lo = 0;
    int hi = cache->ptCount - 2;
    while (lo < hi) {
        int mid = lo + (hi - lo + 1) / 2;
        if (cache->cumDist[mid] <= target) lo = mid;
        else hi = mid - 1;
    }

    float segStart = cache->cumDist[lo];
    float segEnd = cache->cumDist[lo + 1];
    float segLen = segEnd - segStart;
    float t = (segLen > 0.0001f) ? ((target - segStart) / segLen) : 0.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;

    Vector2 p1 = cache->animPts[lo];
    Vector2 p2 = cache->animPts[lo + 1];
    Vector2 pos = {
        p1.x + (p2.x - p1.x) * t,
        p1.y + (p2.y - p1.y) * t
    };

    DrawCircleV(pos, 11.0f, Fade((Color){ 250, 204, 21, 255 }, 0.35f));
    DrawCircleV(pos, 6.5f, (Color){ 253, 224, 71, 255 });
    DrawCircleLines((int)pos.x, (int)pos.y, 7.0f, WHITE);
}

// 应用日间 / 夜间主题配色，并同步更新 raygui 全局控件样式
static void ApplyTheme(bool isDark, ThemeColors *T) {
    if (isDark) {
        T->winBg        = (Color){ 15, 23, 42, 255 };
        T->canvasBg     = (Color){ 17, 25, 40, 255 };
        T->gridLine     = (Color){ 30, 41, 59, 255 };
        T->canvasBorder = (Color){ 51, 65, 85, 255 };
        T->roadNormal   = (Color){ 62, 76, 96, 255 };
        T->panelBg      = (Color){ 24, 33, 47, 255 };
        T->panelBoxBg   = (Color){ 15, 23, 42, 255 };
        T->panelBorder  = (Color){ 51, 65, 85, 255 };
        T->textPrimary  = (Color){ 241, 245, 249, 255 };
        T->textMuted    = (Color){ 148, 163, 184, 255 };
        T->labelBg      = (Color){ 15, 23, 42, 220 };
        T->labelText    = (Color){ 241, 245, 249, 255 };
        T->accent       = (Color){ 56, 189, 248, 255 };
        T->scaleColor   = (Color){ 203, 213, 225, 235 };

        GuiSetStyle(DEFAULT, BACKGROUND_COLOR, 0x1e293bff);
        GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL, 0x334155ff);
        GuiSetStyle(DEFAULT, BASE_COLOR_FOCUSED, 0x0284c7ff);
        GuiSetStyle(DEFAULT, BASE_COLOR_PRESSED, 0x38bdf8ff);
        GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, 0xf1f5f9ff);
        GuiSetStyle(DEFAULT, TEXT_COLOR_FOCUSED, 0xffffffff);
        GuiSetStyle(DEFAULT, TEXT_COLOR_PRESSED, 0x0f172aff);
        GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, 0x475569ff);
        GuiSetStyle(DEFAULT, LINE_COLOR, 0x475569ff);
    } else {
        T->winBg        = (Color){ 241, 245, 249, 255 };
        T->canvasBg     = (Color){ 244, 247, 250, 255 };
        T->gridLine     = (Color){ 226, 232, 240, 255 };
        T->canvasBorder = (Color){ 203, 213, 225, 255 };
        T->roadNormal   = (Color){ 148, 163, 184, 255 };
        T->panelBg      = (Color){ 248, 250, 252, 255 };
        T->panelBoxBg   = (Color){ 255, 255, 255, 255 };
        T->panelBorder  = (Color){ 203, 213, 225, 255 };
        T->textPrimary  = (Color){ 15, 23, 42, 255 };
        T->textMuted    = (Color){ 71, 85, 105, 255 };
        T->labelBg      = (Color){ 255, 255, 255, 235 };
        T->labelText    = (Color){ 15, 23, 42, 255 };
        T->accent       = (Color){ 2, 132, 199, 255 };
        T->scaleColor   = (Color){ 30, 41, 59, 240 };

        GuiSetStyle(DEFAULT, BACKGROUND_COLOR, 0xf8fafcff);
        GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL, 0xe2e8f0ff);
        GuiSetStyle(DEFAULT, BASE_COLOR_FOCUSED, 0xbae6fdff);
        GuiSetStyle(DEFAULT, BASE_COLOR_PRESSED, 0x0284c7ff);
        GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, 0x0f172aff);
        GuiSetStyle(DEFAULT, TEXT_COLOR_FOCUSED, 0x0369a1ff);
        GuiSetStyle(DEFAULT, TEXT_COLOR_PRESSED, 0xffffffff);
        GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, 0x94a3b8ff);
        GuiSetStyle(DEFAULT, LINE_COLOR, 0x94a3b8ff);
    }
}

// 按景点名称关键词自动分类配色
static Color GetSpotCategoryColor(const char *name, bool isDarkTheme) {
    if (!name) return isDarkTheme ? (Color){ 148, 163, 184, 255 } : (Color){ 100, 116, 139, 255 };
    // 1. 餐饮/商业（优先匹配快递，避免“快递站”被“站”误判为出入口）
    if (strstr(name, "快递")) {
        return isDarkTheme ? (Color){ 251, 146, 60, 255 } : (Color){ 234, 88, 12, 255 };
    }
    // 2. 校门/出入口
    if (strstr(name, "门") || strstr(name, "入口") || strstr(name, "站")) {
        return isDarkTheme ? (Color){ 248, 113, 113, 255 } : (Color){ 220, 38, 38, 255 };
    }
    // 3. 餐饮/商业
    if (strstr(name, "饭堂") || strstr(name, "食堂") || strstr(name, "餐厅") || strstr(name, "饭") ||
        strstr(name, "超市") || strstr(name, "商业")) {
        return isDarkTheme ? (Color){ 251, 146, 60, 255 } : (Color){ 234, 88, 12, 255 };
    }
    // 4. 住宿生活（兼容 E1E2_ / F1F2_ / G1G2_ 等楼栋命名）
    if (strstr(name, "宿舍") || strstr(name, "公寓") || strstr(name, "栋") || strstr(name, "苑") ||
        strstr(name, "E1E2") || strstr(name, "F1F2") || strstr(name, "G1G2")) {
        return isDarkTheme ? (Color){ 192, 132, 252, 255 } : (Color){ 147, 51, 234, 255 };
    }
    // 4. 运动休闲
    if (strstr(name, "操场") || strstr(name, "体育") || strstr(name, "球场") || strstr(name, "田径") ||
        strstr(name, "运动") || strstr(name, "游泳") || strstr(name, "标枪") || strstr(name, "湖") || strstr(name, "广场")) {
        return isDarkTheme ? (Color){ 74, 222, 128, 255 } : (Color){ 22, 163, 74, 255 };
    }
    // 5. 教学/办公
    if (strstr(name, "楼") || strstr(name, "院") || strstr(name, "馆") || strstr(name, "中心") || strstr(name, "实验室")) {
        return isDarkTheme ? (Color){ 56, 189, 248, 255 } : (Color){ 2, 132, 199, 255 };
    }
    return isDarkTheme ? (Color){ 148, 163, 184, 255 } : (Color){ 100, 116, 139, 255 };
}

// 自动根据图边权与折线像素长度估算比例尺（米 / 世界像素，取中位数）
static float EstimateMetersPerWorldPx(const CampusGraph *G) {
    static float ratios[MAX_VEX * MAX_VEX / 2];
    int count = 0;
    for (int i = 0; i < G->vexCount; i++) {
        for (int j = i + 1; j < G->vexCount; j++) {
            if (G->adj[i][j] < INF) {
                Vector2 pts[MAX_EDGE_PTS + 2];
                int cnt = GetEdgeWorldPolyline(G, i, j, pts, MAX_EDGE_PTS + 2);
                float pxLen = 0.0f;
                for (int s = 0; s < cnt - 1; s++) {
                    pxLen += hypotf(pts[s + 1].x - pts[s].x, pts[s + 1].y - pts[s].y);
                }
                if (pxLen > 1.0f && count < (MAX_VEX * MAX_VEX / 2)) {
                    ratios[count++] = (float)G->adj[i][j] / pxLen;
                }
            }
        }
    }
    if (count == 0) return 1.0f;
    // 简单冒泡排序取中位数
    for (int i = 0; i < count - 1; i++) {
        for (int j = 0; j < count - 1 - i; j++) {
            if (ratios[j] > ratios[j + 1]) {
                float tmp = ratios[j];
                ratios[j] = ratios[j + 1];
                ratios[j + 1] = tmp;
            }
        }
    }
    return ratios[count / 2];
}

// 沿高亮路径每间隔约 65px 屏幕视觉间距绘制静态行进方向 V 形箭头
static void DrawPathDirectionArrows(const PathAnimCache *cache, float zoom) {
    if (!cache || cache->ptCount < 2 || cache->totalLen < 20.0f) return;
    float worldStep = 65.0f / fmaxf(zoom, 0.25f);
    float wingLen = 5.5f / fmaxf(zoom, 0.25f);
    float thick = 2.0f / fmaxf(zoom, 0.25f);
    Color arrowCol = Fade(WHITE, 0.88f);

    int segIdx = 0;
    for (float d = worldStep * 0.5f; d < cache->totalLen - wingLen; d += worldStep) {
        while (segIdx < cache->ptCount - 2 && cache->cumDist[segIdx + 1] < d) {
            segIdx++;
        }
        float segStart = cache->cumDist[segIdx];
        float segEnd = cache->cumDist[segIdx + 1];
        float segLen = segEnd - segStart;
        if (segLen < 0.001f) continue;

        float t = (d - segStart) / segLen;
        Vector2 p1 = cache->animPts[segIdx];
        Vector2 p2 = cache->animPts[segIdx + 1];
        Vector2 tip = { p1.x + (p2.x - p1.x) * t, p1.y + (p2.y - p1.y) * t };

        float ux = (p2.x - p1.x) / segLen;
        float uy = (p2.y - p1.y) / segLen;
        // 反向切线与法线，构成指向前进方向的 V 形箭头
        Vector2 leftWing  = { tip.x - ux * wingLen - uy * wingLen * 0.65f, tip.y - uy * wingLen + ux * wingLen * 0.65f };
        Vector2 rightWing = { tip.x - ux * wingLen + uy * wingLen * 0.65f, tip.y - uy * wingLen - ux * wingLen * 0.65f };
        DrawLineEx(leftWing, tip, thick, arrowCol);
        DrawLineEx(rightWing, tip, thick, arrowCol);
    }
}

// 绘制屏幕空间起/终点定位气泡徽标（「起」/「终」）
static void DrawPinBadge(Font font, Vector2 screenPos, float screenR, const char *ch, Color bgColor) {
    float bw = 24.0f, bh = 22.0f;
    float bx = screenPos.x - bw * 0.5f;
    float by = screenPos.y - screenR - bh - 8.0f;
    Rectangle badge = { bx, by, bw, bh };

    DrawRectangleRounded(badge, 0.35f, 6, bgColor);
    DrawRectangleRoundedLines(badge, 0.35f, 6, 1.5f, WHITE);
    Vector2 t1 = { screenPos.x - 5.0f, by + bh - 1.0f };
    Vector2 t2 = { screenPos.x + 5.0f, by + bh - 1.0f };
    Vector2 t3 = { screenPos.x, by + bh + 6.0f };
    DrawTriangle(t1, t3, t2, bgColor);

    Vector2 ts = MeasureTextEx(font, ch, 14.0f, 1.0f);
    DrawTextEx(font, ch, (Vector2){ screenPos.x - ts.x * 0.5f, by + (bh - ts.y) * 0.5f },
               14.0f, 1.0f, WHITE);
}

// 绘制左下角动态比例尺
static void DrawScaleBar(Font font, float x, float y, float zoom, float metersPerWorldPx, const ThemeColors *T) {
    static const int steps[] = { 10, 20, 50, 100, 200, 500, 1000 };
    float screenPxPerMeter = zoom / fmaxf(metersPerWorldPx, 0.0001f);
    int chosenM = 100;
    float bestDiff = 1e9f;
    for (int i = 0; i < 7; i++) {
        float w = steps[i] * screenPxPerMeter;
        float diff = fabsf(w - 110.0f);
        if (diff < bestDiff) {
            bestDiff = diff;
            chosenM = steps[i];
        }
    }
    float barW = chosenM * screenPxPerMeter;
    if (barW < 36.0f) barW = 36.0f;
    if (barW > 180.0f) barW = 180.0f;

    DrawRectangleRounded((Rectangle){ x - 8, y - 22, barW + 16, 32 }, 0.25f, 4, Fade(T->labelBg, 0.85f));
    DrawLineEx((Vector2){ x, y }, (Vector2){ x + barW, y }, 2.0f, T->scaleColor);
    DrawLineEx((Vector2){ x, y - 6 }, (Vector2){ x, y + 1 }, 2.0f, T->scaleColor);
    DrawLineEx((Vector2){ x + barW, y - 6 }, (Vector2){ x + barW, y + 1 }, 2.0f, T->scaleColor);

    char lbl[16];
    snprintf(lbl, sizeof(lbl), "%dm", chosenM);
    Vector2 ts = MeasureTextEx(font, lbl, 13.0f, 1.0f);
    DrawTextEx(font, lbl, (Vector2){ x + (barW - ts.x) * 0.5f, y - ts.y - 3.0f }, 13.0f, 1.0f, T->scaleColor);
}

// 绘制右上角极简现代指北针
static void DrawCompass(Font font, float cx, float cy, const ThemeColors *T) {
    DrawCircleV((Vector2){ cx, cy }, 22.0f, Fade(T->labelBg, 0.88f));
    DrawCircleLines((int)cx, (int)cy, 22.0f, T->panelBorder);
    // 北向红指针与南向灰指针
    DrawTriangle((Vector2){ cx, cy - 16.0f }, (Vector2){ cx - 4.5f, cy - 1.0f }, (Vector2){ cx + 4.5f, cy - 1.0f }, (Color){ 239, 68, 68, 255 });
    DrawTriangle((Vector2){ cx, cy + 16.0f }, (Vector2){ cx + 4.5f, cy + 1.0f }, (Vector2){ cx - 4.5f, cy + 1.0f }, T->textMuted);
    Vector2 ns = MeasureTextEx(font, "N", 12.0f, 1.0f);
    DrawTextEx(font, "N", (Vector2){ cx - ns.x * 0.5f, cy - 22.0f - ns.y + 1.0f }, 12.0f, 1.0f, (Color){ 239, 68, 68, 255 });
}

// 计算使地图完整填满画布（无黑边）的最小缩放比例
static float GetMinCoverZoom(float canvasW, float winH) {
    return fmaxf(canvasW / BG_WORLD_W, winH / BG_WORLD_H);
}

// 约束镜头缩放与平移范围：缩到最小时刚好填满画布且完全居中锁定（拖动不移动），放大后平滑解锁四向平移
static void ClampCameraToWorld(Camera2D *cam, float canvasW, float winH) {
    float minZoom = GetMinCoverZoom(canvasW, winH);
    if (cam->zoom < minZoom) cam->zoom = minZoom;
    if (cam->zoom > 4.5f) cam->zoom = 4.5f;

    float baseW = canvasW / minZoom;
    float baseH = winH / minZoom;
    float boundLeft   = MAP_WORLD_W * 0.5f - baseW * 0.5f;
    float boundRight  = MAP_WORLD_W * 0.5f + baseW * 0.5f;
    float boundTop    = MAP_WORLD_H * 0.5f - baseH * 0.5f;
    float boundBottom = MAP_WORLD_H * 0.5f + baseH * 0.5f;

    float minTx = boundLeft + cam->offset.x / cam->zoom;
    float maxTx = boundRight - (canvasW - cam->offset.x) / cam->zoom;
    float minTy = boundTop + cam->offset.y / cam->zoom;
    float maxTy = boundBottom - (winH - cam->offset.y) / cam->zoom;

    if (minTx >= maxTx - 0.01f) cam->target.x = (minTx + maxTx) * 0.5f;
    else {
        if (cam->target.x < minTx) cam->target.x = minTx;
        if (cam->target.x > maxTx) cam->target.x = maxTx;
    }
    if (minTy >= maxTy - 0.01f) cam->target.y = (minTy + maxTy) * 0.5f;
    else {
        if (cam->target.y < minTy) cam->target.y = minTy;
        if (cam->target.y > maxTy) cam->target.y = maxTy;
    }
}

// 平滑镜头聚焦单个景点
static void FocusCameraOnVertex(const CampusGraph *G, int idx, Camera2D *cam, float canvasW, float winH,
                                Vector2 *targetPos, float *targetZoom, bool *animating) {
    if (idx < 0 || idx >= G->vexCount) return;
    cam->offset = (Vector2){ canvasW * 0.5f, winH * 0.5f };
    *targetPos = GetVertexWorldPos(&G->vex[idx]);
    *targetZoom = fmaxf(1.4f, GetMinCoverZoom(canvasW, winH));
    *animating = true;
}

// 平滑镜头聚焦整条路径包围盒（留出 18% 边距）
static void FocusCameraOnPath(const CampusGraph *G, const PathResult *path, Camera2D *cam, float canvasW, float winH,
                              Vector2 *targetPos, float *targetZoom, bool *animating) {
    if (!path || path->length <= 0) return;
    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    for (int i = 0; i < path->length; i++) {
        Vector2 p = GetVertexWorldPos(&G->vex[path->nodes[i]]);
        if (p.x < minX) minX = p.x;
        if (p.x > maxX) maxX = p.x;
        if (p.y < minY) minY = p.y;
        if (p.y > maxY) maxY = p.y;
        if (i < path->length - 1) {
            const EdgePolyline *ep = &G->edgePts[path->nodes[i]][path->nodes[i + 1]];
            for (int k = 0; k < ep->count; k++) {
                float wx = ep->pts[k].x * MAP_WORLD_W;
                float wy = ep->pts[k].y * MAP_WORLD_H;
                if (wx < minX) minX = wx;
                if (wx > maxX) maxX = wx;
                if (wy < minY) minY = wy;
                if (wy > maxY) maxY = wy;
            }
        }
    }
    float bw = fmaxf(maxX - minX, 80.0f);
    float bh = fmaxf(maxY - minY, 80.0f);
    float zx = (canvasW * 0.82f) / bw;
    float zy = (winH * 0.82f) / bh;
    float z = fminf(zx, zy);
    float minZ = GetMinCoverZoom(canvasW, winH);
    if (z < minZ) z = minZ;
    if (z > 2.60f) z = 2.60f;

    cam->offset = (Vector2){ canvasW * 0.5f, winH * 0.5f };
    *targetPos = (Vector2){ (minX + maxX) * 0.5f, (minY + maxY) * 0.5f };
    *targetZoom = z;
    *animating = true;
}

// 绘制「全部景点介绍」模态弹窗（卡片列表 + 分类色标 + 滚动条 + 点击直达定位，跟随日夜主题）
static int DrawAllVerticesModal(const CampusGraph *G, Font font, int winW, int winH,
                                const ThemeColors *T, bool isDarkTheme,
                                bool *showModal, float *scrollY) {
    static bool draggingVBar = false;
    int clickedVertex = -1;

    DrawRectangle(0, 0, winW, winH, Fade(BLACK, isDarkTheme ? 0.65f : 0.45f));
    float mw = fminf(920.0f, (float)winW - 60.0f);
    float mh = fminf(680.0f, (float)winH - 60.0f);
    Rectangle box = { (winW - mw) * 0.5f, (winH - mh) * 0.5f, mw, mh };

    DrawRectangleRounded(box, 0.02f, 8, T->panelBg);
    DrawRectangleRoundedLines(box, 0.02f, 8, 2.0f, T->accent);

    DrawTextEx(font, "全校景点介绍一览（点击卡片可定位景点）",
               (Vector2){ box.x + 20, box.y + 15 }, 20, 1.0f, T->accent);

    if (GuiButton((Rectangle){ box.x + box.width - 96, box.y + 12, 76, 30 }, "关闭")) {
        *showModal = false;
        draggingVBar = false;
    }

    float sbW = 12.0f;
    Rectangle contentArea = { box.x + 18, box.y + 54, box.width - 36 - sbW - 4.0f, box.height - 70 };
    DrawRectangleRounded(contentArea, 0.015f, 6, T->panelBoxBg);
    DrawRectangleRoundedLines(contentArea, 0.015f, 6, 1.0f, T->panelBorder);

    int cols = (contentArea.width >= 660.0f) ? 2 : 1;
    float pad = 10.0f;
    float gap = 10.0f;
    float cardW = (contentArea.width - pad * 2.0f - gap * (cols - 1)) / (float)cols;
    float cardH = 86.0f;
    int rows = (G->vexCount + cols - 1) / cols;
    float totalH = pad * 2.0f + rows * cardH + (rows > 0 ? (rows - 1) * gap : 0.0f);
    float maxScroll = fmaxf(0.0f, totalH - contentArea.height);

    Vector2 mouse = GetMousePosition();
    Rectangle vTrack = { contentArea.x + contentArea.width + 4.0f, contentArea.y, sbW, contentArea.height };

    float wheel = GetMouseWheelMove();
    if (wheel != 0.0f && CheckCollisionPointRec(mouse, contentArea)) {
        *scrollY -= wheel * 48.0f;
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) draggingVBar = false;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && maxScroll > 0.0f && CheckCollisionPointRec(mouse, vTrack)) {
        draggingVBar = true;
    }
    if (draggingVBar && IsMouseButtonDown(MOUSE_BUTTON_LEFT) && maxScroll > 0.0f) {
        float t = (mouse.y - vTrack.y) / fmaxf(1.0f, vTrack.height);
        *scrollY = t * maxScroll;
    }
    if (*scrollY < 0.0f) *scrollY = 0.0f;
    if (*scrollY > maxScroll) *scrollY = maxScroll;

    BeginScissorMode((int)contentArea.x + 1, (int)contentArea.y + 1,
                     (int)contentArea.width - 2, (int)contentArea.height - 2);
    for (int i = 0; i < G->vexCount; i++) {
        int r = i / cols;
        int c = i % cols;
        float cx = contentArea.x + pad + c * (cardW + gap);
        float cy = contentArea.y + pad + r * (cardH + gap) - *scrollY;
        if (cy + cardH < contentArea.y || cy > contentArea.y + contentArea.height) continue;

        Rectangle card = { cx, cy, cardW, cardH };
        bool hover = CheckCollisionPointRec(mouse, contentArea) && CheckCollisionPointRec(mouse, card);
        Color catCol = GetSpotCategoryColor(G->vex[i].name, isDarkTheme);

        Color cardBg = hover
            ? Fade(T->accent, isDarkTheme ? 0.16f : 0.10f)
            : (isDarkTheme ? (Color){ 24, 34, 52, 255 } : (Color){ 248, 250, 252, 255 });
        DrawRectangleRounded(card, 0.10f, 6, cardBg);
        DrawRectangleRoundedLines(card, 0.10f, 6, hover ? 1.5f : 1.0f, hover ? T->accent : T->panelBorder);

        // 左侧分类色竖条
        DrawRectangleRounded((Rectangle){ cx + 4.0f, cy + 8.0f, 4.0f, cardH - 16.0f }, 0.5f, 4, catCol);

        // 编号徽章 + 景点名
        char idStr[12];
        snprintf(idStr, sizeof(idStr), "%d", G->vex[i].id);
        Rectangle badge = { cx + 14.0f, cy + 8.0f, 26.0f, 20.0f };
        DrawRectangleRounded(badge, 0.35f, 4, catCol);
        Vector2 idSz = MeasureTextEx(font, idStr, 13.0f, 1.0f);
        DrawTextEx(font, idStr,
                   (Vector2){ badge.x + (badge.width - idSz.x) * 0.5f, badge.y + (badge.height - idSz.y) * 0.5f },
                   13.0f, 1.0f, (Color){ 15, 23, 42, 255 });

        DrawTextEx(font, G->vex[i].name, (Vector2){ cx + 46.0f, cy + 9.0f }, 16.0f, 1.0f,
                   hover ? T->accent : T->textPrimary);

        if (hover) {
            const char *goLbl = "点击定位";
            Vector2 gs = MeasureTextEx(font, goLbl, 12.0f, 1.0f);
            DrawTextEx(font, goLbl, (Vector2){ cx + cardW - gs.x - 10.0f, cy + 11.0f }, 12.0f, 1.0f, T->accent);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                clickedVertex = i;
                *showModal = false;
                draggingVBar = false;
            }
        }

        // 景点简介（自动换行，复用外层 contentArea 裁剪区避免卡片溢出）
        Rectangle descRec = { cx + 14.0f, cy + 33.0f, cardW - 22.0f, cardH - 38.0f };
        DrawTextWrappedUTF8Ex(font, G->vex[i].desc, descRec, 14.0f, 1.0f,
                              hover ? T->textPrimary : T->textMuted, 0.0f, NULL, false);
    }
    EndScissorMode();

    // 右侧滚动条
    if (maxScroll > 0.0f) {
        DrawRectangleRounded(vTrack, 0.4f, 4, isDarkTheme ? (Color){ 30, 41, 59, 255 } : (Color){ 226, 232, 240, 255 });
        float thumbH = fmaxf(36.0f, vTrack.height * (contentArea.height / totalH));
        float thumbY = vTrack.y + (*scrollY / maxScroll) * (vTrack.height - thumbH);
        DrawRectangleRounded((Rectangle){ vTrack.x + 1, thumbY, vTrack.width - 2, thumbH },
                             0.4f, 4, draggingVBar ? T->accent : T->textMuted);
    }

    return clickedVertex;
}

// 绘制「查看邻接矩阵」模态弹窗（支持一屏全景缩放 / 详细滚动、冻结行列头、拖拽平移与滚动条、悬停高亮，跟随日夜主题）
static void DrawAdjMatrixModal(const CampusGraph *G, Font font, int winW, int winH,
                               const ThemeColors *T, bool isDarkTheme,
                               bool *showModal, Vector2 *scrollOffset) {
    static bool fitAllMode = true;       // 默认全景视图，一屏看全全部矩阵
    static bool draggingTable = false;
    static bool draggingHBar = false;
    static bool draggingVBar = false;
    static Vector2 dragStartMouse = { 0 };
    static Vector2 dragStartScroll = { 0 };

    Color hdrBgNormal  = isDarkTheme ? (Color){ 30, 41, 59, 255 }   : (Color){ 226, 232, 240, 255 };
    Color hdrBgHover   = isDarkTheme ? (Color){ 37, 99, 235, 190 }  : (Color){ 2, 132, 199, 210 };
    Color cellBgNorm   = isDarkTheme ? (Color){ 15, 23, 42, 255 }   : (Color){ 255, 255, 255, 255 };
    Color cellBgDiag   = isDarkTheme ? (Color){ 23, 37, 54, 255 }   : (Color){ 241, 245, 249, 255 };
    Color cellBgCross  = isDarkTheme ? (Color){ 30, 58, 95, 255 }   : (Color){ 224, 242, 254, 255 };
    Color cellBgFocus  = isDarkTheme ? (Color){ 56, 189, 248, 85 }  : (Color){ 125, 211, 252, 180 };
    Color gridBorder   = isDarkTheme ? (Color){ 38, 49, 68, 255 }   : (Color){ 226, 232, 240, 255 };
    Color hdrBorder    = isDarkTheme ? (Color){ 51, 65, 85, 255 }   : (Color){ 203, 213, 225, 255 };
    Color weightColor  = isDarkTheme ? (Color){ 250, 204, 21, 255 } : (Color){ 217, 119, 6, 255 };
    Color infColor     = isDarkTheme ? (Color){ 100, 116, 139, 255 }: (Color){ 148, 163, 184, 255 };

    DrawRectangle(0, 0, winW, winH, Fade(BLACK, isDarkTheme ? 0.65f : 0.45f));
    float mw = fmaxf(720.0f, (float)winW - 48.0f);
    float mh = fmaxf(520.0f, (float)winH - 48.0f);
    Rectangle box = { (winW - mw) * 0.5f, (winH - mh) * 0.5f, mw, mh };

    DrawRectangleRounded(box, 0.015f, 8, T->panelBg);
    DrawRectangleRoundedLines(box, 0.015f, 8, 2.0f, T->accent);

    DrawTextEx(font, "校园无向带权图 - 邻接矩阵（单位：米，∞ 表示不直接相连）",
               (Vector2){ box.x + 20, box.y + 15 }, 20, 1.0f, T->accent);

    if (GuiButton((Rectangle){ box.x + box.width - 216, box.y + 12, 112, 30 },
                  fitAllMode ? "详细滚动" : "全景视图")) {
        fitAllMode = !fitAllMode;
        scrollOffset->x = 0.0f;
        scrollOffset->y = 0.0f;
        draggingTable = draggingHBar = draggingVBar = false;
    }

    if (GuiButton((Rectangle){ box.x + box.width - 96, box.y + 12, 76, 30 }, "关闭")) {
        *showModal = false;
        draggingTable = draggingHBar = draggingVBar = false;
    }

    int n = G->vexCount;
    if (n <= 0) return;

    float sbSize = fitAllMode ? 0.0f : 14.0f;
    float statusH = 30.0f;
    Rectangle tableArea = {
        box.x + 16,
        box.y + 52,
        box.width - 32 - sbSize,
        box.height - 64 - statusH - sbSize
    };
    DrawRectangleRec(tableArea, cellBgNorm);

    float headerW, cellW, cellH, colFontSize, rowFontSize, valFontSize;
    if (fitAllMode) {
        headerW = fminf(124.0f, fmaxf(86.0f, tableArea.width * 0.10f));
        cellW = (tableArea.width - headerW) / (float)n;
        cellH = tableArea.height / (float)(n + 1);
        if (cellW < 24.0f) cellW = 24.0f;
        if (cellH < 18.0f) cellH = 18.0f;
        colFontSize = fminf(14.0f, fmaxf(10.0f, cellW * 0.34f));
        rowFontSize = fminf(13.0f, fmaxf(10.0f, cellH * 0.62f));
        valFontSize = fminf(14.0f, fmaxf(10.0f, fminf(cellW * 0.36f, cellH * 0.62f)));
    } else {
        headerW = 152.0f;
        cellW = 64.0f;
        cellH = 30.0f;
        colFontSize = 15.0f;
        rowFontSize = 14.0f;
        valFontSize = 15.0f;
    }

    float dataW = (float)n * cellW;
    float dataH = (float)n * cellH;
    float viewDataW = fmaxf(1.0f, tableArea.width - headerW);
    float viewDataH = fmaxf(1.0f, tableArea.height - cellH);
    float maxSX = fmaxf(0.0f, dataW - viewDataW);
    float maxSY = fmaxf(0.0f, dataH - viewDataH);

    Vector2 mouse = GetMousePosition();
    bool overTable = CheckCollisionPointRec(mouse, tableArea);

    // 滚轮、键盘方向键与鼠标左键拖拽滚动
    float wheel = GetMouseWheelMove();
    if (wheel != 0.0f && overTable) {
        if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) {
            scrollOffset->x -= wheel * 60.0f;
        } else {
            scrollOffset->y -= wheel * 60.0f;
        }
    }
    if (IsKeyDown(KEY_RIGHT)) scrollOffset->x += 14.0f;
    if (IsKeyDown(KEY_LEFT))  scrollOffset->x -= 14.0f;
    if (IsKeyDown(KEY_DOWN))  scrollOffset->y += 14.0f;
    if (IsKeyDown(KEY_UP))    scrollOffset->y -= 14.0f;

    Rectangle hTrack = { tableArea.x, tableArea.y + tableArea.height + 2.0f, tableArea.width, 12.0f };
    Rectangle vTrack = { tableArea.x + tableArea.width + 2.0f, tableArea.y, 12.0f, tableArea.height };

    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        draggingTable = draggingHBar = draggingVBar = false;
    }
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        if (!fitAllMode && maxSX > 0.0f && CheckCollisionPointRec(mouse, hTrack)) {
            draggingHBar = true;
        } else if (!fitAllMode && maxSY > 0.0f && CheckCollisionPointRec(mouse, vTrack)) {
            draggingVBar = true;
        } else if (overTable && (maxSX > 0.0f || maxSY > 0.0f)) {
            draggingTable = true;
            dragStartMouse = mouse;
            dragStartScroll = *scrollOffset;
        }
    }
    if (draggingTable && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        scrollOffset->x = dragStartScroll.x - (mouse.x - dragStartMouse.x);
        scrollOffset->y = dragStartScroll.y - (mouse.y - dragStartMouse.y);
    }
    if (draggingHBar && IsMouseButtonDown(MOUSE_BUTTON_LEFT) && maxSX > 0.0f) {
        float t = (mouse.x - hTrack.x) / fmaxf(1.0f, hTrack.width);
        scrollOffset->x = t * maxSX;
    }
    if (draggingVBar && IsMouseButtonDown(MOUSE_BUTTON_LEFT) && maxSY > 0.0f) {
        float t = (mouse.y - vTrack.y) / fmaxf(1.0f, vTrack.height);
        scrollOffset->y = t * maxSY;
    }

    if (scrollOffset->x < 0.0f) scrollOffset->x = 0.0f;
    if (scrollOffset->x > maxSX) scrollOffset->x = maxSX;
    if (scrollOffset->y < 0.0f) scrollOffset->y = 0.0f;
    if (scrollOffset->y > maxSY) scrollOffset->y = maxSY;

    // 计算当前悬停单元格 (hoverI, hoverJ)
    int hoverI = -1, hoverJ = -1;
    Rectangle dataRect = { tableArea.x + headerW, tableArea.y + cellH, viewDataW, viewDataH };
    if (CheckCollisionPointRec(mouse, dataRect)) {
        int cj = (int)((mouse.x - dataRect.x + scrollOffset->x) / cellW);
        int ci = (int)((mouse.y - dataRect.y + scrollOffset->y) / cellH);
        if (ci >= 0 && ci < n && cj >= 0 && cj < n) {
            hoverI = ci;
            hoverJ = cj;
        }
    }

    // 1. 绘制数据单元格区域（可滚动）
    BeginScissorMode((int)dataRect.x, (int)dataRect.y, (int)dataRect.width, (int)dataRect.height);
    for (int i = 0; i < n; i++) {
        float ry = dataRect.y + i * cellH - scrollOffset->y;
        if (ry + cellH < dataRect.y || ry > dataRect.y + dataRect.height) continue;
        for (int j = 0; j < n; j++) {
            float cx = dataRect.x + j * cellW - scrollOffset->x;
            if (cx + cellW < dataRect.x || cx > dataRect.x + dataRect.width) continue;

            Color cellBg = (i == j) ? cellBgDiag : cellBgNorm;
            if (i == hoverI && j == hoverJ) cellBg = cellBgFocus;
            else if (i == hoverI || j == hoverJ) cellBg = cellBgCross;
            DrawRectangle((int)cx, (int)ry, (int)ceilf(cellW), (int)ceilf(cellH), cellBg);
            DrawRectangleLines((int)cx, (int)ry, (int)ceilf(cellW), (int)ceilf(cellH), gridBorder);

            char valStr[16];
            Color valColor = infColor;
            if (i == j) {
                snprintf(valStr, sizeof(valStr), "0");
                valColor = T->textMuted;
            } else if (G->adj[i][j] < INF) {
                snprintf(valStr, sizeof(valStr), "%d", G->adj[i][j]);
                valColor = weightColor;
            } else {
                snprintf(valStr, sizeof(valStr), "∞");
            }
            Vector2 ts = MeasureTextEx(font, valStr, valFontSize, 1.0f);
            DrawTextEx(font, valStr,
                       (Vector2){ cx + (cellW - ts.x) * 0.5f, ry + (cellH - ts.y) * 0.5f },
                       valFontSize, 1.0f, valColor);
        }
    }
    EndScissorMode();

    // 2. 绘制冻结顶部列头（仅随水平滚动）
    BeginScissorMode((int)dataRect.x, (int)tableArea.y, (int)dataRect.width, (int)ceilf(cellH));
    for (int j = 0; j < n; j++) {
        float cx = dataRect.x + j * cellW - scrollOffset->x;
        if (cx + cellW < dataRect.x || cx > dataRect.x + dataRect.width) continue;
        Color hdrBg = (j == hoverJ) ? hdrBgHover : hdrBgNormal;
        DrawRectangle((int)cx, (int)tableArea.y, (int)ceilf(cellW), (int)ceilf(cellH), hdrBg);
        DrawRectangleLines((int)cx, (int)tableArea.y, (int)ceilf(cellW), (int)ceilf(cellH), hdrBorder);
        char colLbl[16];
        snprintf(colLbl, sizeof(colLbl), fitAllMode ? "%d" : "[%d]", j);
        Vector2 ts = MeasureTextEx(font, colLbl, colFontSize, 1.0f);
        DrawTextEx(font, colLbl,
                   (Vector2){ cx + (cellW - ts.x) * 0.5f, tableArea.y + (cellH - ts.y) * 0.5f },
                   colFontSize, 1.0f, (j == hoverJ) ? WHITE : T->accent);
    }
    EndScissorMode();

    // 3. 绘制冻结左侧行头（仅随垂直滚动）
    BeginScissorMode((int)tableArea.x, (int)dataRect.y, (int)ceilf(headerW), (int)dataRect.height);
    for (int i = 0; i < n; i++) {
        float ry = dataRect.y + i * cellH - scrollOffset->y;
        if (ry + cellH < dataRect.y || ry > dataRect.y + dataRect.height) continue;
        Color hdrBg = (i == hoverI) ? hdrBgHover : hdrBgNormal;
        DrawRectangle((int)tableArea.x, (int)ry, (int)ceilf(headerW), (int)ceilf(cellH), hdrBg);
        DrawRectangleLines((int)tableArea.x, (int)ry, (int)ceilf(headerW), (int)ceilf(cellH), hdrBorder);
        char rowLbl[48];
        snprintf(rowLbl, sizeof(rowLbl), "[%d] %s", i, G->vex[i].name);
        DrawTextEx(font, rowLbl, (Vector2){ tableArea.x + 5, ry + (cellH - rowFontSize) * 0.5f },
                   rowFontSize, 1.0f, (i == hoverI) ? WHITE : T->textPrimary);
    }
    EndScissorMode();

    // 4. 左上角固定表头
    DrawRectangle((int)tableArea.x, (int)tableArea.y, (int)ceilf(headerW), (int)ceilf(cellH), hdrBgNormal);
    DrawRectangleLines((int)tableArea.x, (int)tableArea.y, (int)ceilf(headerW), (int)ceilf(cellH), hdrBorder);
    DrawTextEx(font, "起点 \\ 终点", (Vector2){ tableArea.x + 6, tableArea.y + (cellH - rowFontSize) * 0.5f },
               rowFontSize, 1.0f, T->textPrimary);

    // 5. 详细模式下绘制水平与垂直滚动条
    if (!fitAllMode) {
        if (maxSX > 0.0f) {
            DrawRectangleRounded(hTrack, 0.4f, 4, hdrBgNormal);
            float thumbW = fmaxf(36.0f, hTrack.width * (viewDataW / dataW));
            float thumbX = hTrack.x + (scrollOffset->x / maxSX) * (hTrack.width - thumbW);
            DrawRectangleRounded((Rectangle){ thumbX, hTrack.y + 1, thumbW, hTrack.height - 2 },
                                 0.4f, 4, draggingHBar ? T->accent : T->textMuted);
        }
        if (maxSY > 0.0f) {
            DrawRectangleRounded(vTrack, 0.4f, 4, hdrBgNormal);
            float thumbH = fmaxf(36.0f, vTrack.height * (viewDataH / dataH));
            float thumbY = vTrack.y + (scrollOffset->y / maxSY) * (vTrack.height - thumbH);
            DrawRectangleRounded((Rectangle){ vTrack.x + 1, thumbY, vTrack.width - 2, thumbH },
                                 0.4f, 4, draggingVBar ? T->accent : T->textMuted);
        }
    }

    // 6. 底部状态栏（显示悬停格子的精确信息与操作提示）
    float statusY = box.y + box.height - statusH - 4.0f;
    char statusBuf[192];
    if (hoverI >= 0 && hoverJ >= 0) {
        if (hoverI == hoverJ) {
            snprintf(statusBuf, sizeof(statusBuf), "[%d] %s ↔ [%d] %s ：0 米（同一景点）",
                     hoverI, G->vex[hoverI].name, hoverJ, G->vex[hoverJ].name);
        } else if (G->adj[hoverI][hoverJ] < INF) {
            snprintf(statusBuf, sizeof(statusBuf), "[%d] %s ↔ [%d] %s ：%d 米",
                     hoverI, G->vex[hoverI].name, hoverJ, G->vex[hoverJ].name, G->adj[hoverI][hoverJ]);
        } else {
            snprintf(statusBuf, sizeof(statusBuf), "[%d] %s ↔ [%d] %s ：∞（不直接相连）",
                     hoverI, G->vex[hoverI].name, hoverJ, G->vex[hoverJ].name);
        }
        DrawTextEx(font, statusBuf, (Vector2){ box.x + 20, statusY + 6 }, 16, 1.0f, weightColor);
    } else {
        const char *hint = fitAllMode
            ? "悬停单元格查看对应两点距离；点击右上角「详细滚动」可放大查看"
            : "支持拖拽、滚动条与滚轮（Shift+滚轮横向）查看全部矩阵；悬停单元格查看对应两点距离";
        DrawTextEx(font, hint, (Vector2){ box.x + 20, statusY + 6 }, 15, 1.0f, T->textMuted);
    }
}

// ============================================================================
// 六、main 主循环
// ============================================================================

int main(void) {
    const int initW = 1380;
    const int initH = 840;
#if ENABLE_MSAA_4X
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
#else
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
#endif
    InitWindow(initW, initH, "湛江科技学院新湖校区校园导航系统 (C99 + Raylib 5.0)");
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);

    // 1. 初始化校园图数据（使用 static 避免大结构体占用栈空间导致栈溢出）
    static CampusGraph G;
    InitCampusGraph(&G);

    // 2. 加载中文字体并配置日间/夜间主题（基准字号 30，避免缩放模糊或缺失）
    Font font = LoadCampusChineseFont(&G, 30);
    GuiSetFont(font);
    GuiSetStyle(DEFAULT, TEXT_SIZE, 18);
    bool isDarkTheme = true;
    ThemeColors theme;
    ApplyTheme(isDarkTheme, &theme);

    // 3. 预计算道路包围盒与景点名称文本尺寸（彻底移出主循环）
    static Rectangle edgeBounds[MAX_VEX][MAX_VEX];
    for (int i = 0; i < G.vexCount; i++) {
        for (int j = i + 1; j < G.vexCount; j++) {
            if (G.adj[i][j] < INF) {
                Vector2 pts[MAX_EDGE_PTS + 2];
                int cnt = GetEdgeWorldPolyline(&G, i, j, pts, MAX_EDGE_PTS + 2);
                float minX = pts[0].x, maxX = pts[0].x;
                float minY = pts[0].y, maxY = pts[0].y;
                for (int k = 1; k < cnt; k++) {
                    if (pts[k].x < minX) minX = pts[k].x;
                    if (pts[k].x > maxX) maxX = pts[k].x;
                    if (pts[k].y < minY) minY = pts[k].y;
                    if (pts[k].y > maxY) maxY = pts[k].y;
                }
                edgeBounds[i][j] = (Rectangle){ minX - 10.0f, minY - 10.0f, (maxX - minX) + 20.0f, (maxY - minY) + 20.0f };
                edgeBounds[j][i] = edgeBounds[i][j];
            }
        }
    }
    Vector2 vexNameSizes[MAX_VEX];
    for (int i = 0; i < G.vexCount; i++) {
        vexNameSizes[i] = MeasureTextEx(font, G.vex[i].name, 14.0f, 1.0f);
    }

    // 3. 检测并加载高德矢量/卫星底图（支持 assets/ 与同级目录，兼容 .jpg/.png），自动估算比例尺
    const char *vecCandidates[] = { "assets/campus_bg_vec.png", "campus_bg_vec.png", "assets/campus_bg.png", "campus_bg.png" };
    const char *satCandidates[] = { "assets/campus_bg_sat.jpg", "campus_bg_sat.jpg", "assets/campus_bg_sat.png", "campus_bg_sat.png" };
    bool hasBgVec = false, hasBgSat = false;
    Texture2D bgVecTex = { 0 };
    Texture2D bgSatTex = { 0 };
    for (int i = 0; i < (int)(sizeof(vecCandidates) / sizeof(vecCandidates[0])); i++) {
        if (FileExists(vecCandidates[i])) {
            bgVecTex = LoadTexture(vecCandidates[i]);
            SetTextureFilter(bgVecTex, TEXTURE_FILTER_BILINEAR);
            hasBgVec = true;
            break;
        }
    }
    for (int i = 0; i < (int)(sizeof(satCandidates) / sizeof(satCandidates[0])); i++) {
        if (FileExists(satCandidates[i])) {
            bgSatTex = LoadTexture(satCandidates[i]);
            SetTextureFilter(bgSatTex, TEXTURE_FILTER_BILINEAR);
            hasBgSat = true;
            break;
        }
    }
    bool hasAnyBg = hasBgVec || hasBgSat;
    int bgLayerMode = hasBgVec ? 1 : (hasBgSat ? 2 : 0); // 0=网格, 1=高德矢量, 2=高德卫星
    float metersPerWorldPx = EstimateMetersPerWorldPx(&G);

    // 4. Camera2D 初始化（默认刚好填满整个地图画布）
    Camera2D camera = { 0 };
    float initCanvasW = initW - 430.0f;
    camera.target = (Vector2){ MAP_WORLD_W * 0.5f, MAP_WORLD_H * 0.5f };
    camera.offset = (Vector2){ initCanvasW * 0.5f, initH * 0.5f };
    camera.zoom = GetMinCoverZoom(initCanvasW, (float)initH);
    Vector2 camTargetPos = camera.target;
    float camTargetZoom = camera.zoom;
    bool camAnimating = false;

    // 5. 交互状态变量
    int startIdx = 0;
    int viaIdx = -1; // -1 表示无途经点
    int endIdx = (G.vexCount > 2) ? 2 : 0;
    int selectedVertex = -1;
    bool pickOnCanvasMode = false;
    int pickStep = 0; // 0=待选起点, 1=待选终点

    // 右键快捷菜单状态（5 项：起点/终点/途经点/游览/详情）
    bool ctxMenuOpen = false;
    int ctxMenuVertex = -1;
    Vector2 ctxMenuPos = { 0 };
    Vector2 rDownPos = { 0 };
    int rDownVertex = -1;
    bool rDownValid = false;

    char searchInput[128] = "";
    bool searchBoxEdit = false;

    HighlightMode hlMode = MODE_NONE;
    PathResult activePath = { 0 };
    static PathResult feasiblePaths[MAX_PATHS];
    int feasibleCount = 0;
    int feasibleIdx = 0;

    // 联动交互与视觉扩展状态
    int hoveredStepIdx = -1;
    float stepListScrollY = 0.0f;
    float bgAlpha = 0.80f;
    bool minimapOpen = true;
    bool minimapDragging = false;
    bool pendingScreenshot = false;
    char shotFilename[64] = "";
    char toastMsg[96] = "";
    float toastTimer = 0.0f;

    // Dijkstra 算法演示状态
    bool demoAlgoMode = true;
    bool demoAlgoActive = false;
    int demoStep = 0;
    float demoTimer = 0.0f;
    static DijkstraTrace dTrace = { 0 };

    static char resultText[4096] =
        "欢迎使用湛江科技学院新湖校区校园导航系统！\n"
        "• 左键点击画布景点可查看详情与直连道路。\n"
        "• 右键点击景点可呼出快捷菜单；右键拖拽可平移画布。\n"
        "• 选择起点与终点后，可查询最短路径、所有可行路径或推荐游览路线。";
    float resultScrollY = 0.0f;

    float hoverScale[MAX_VEX];
    for (int i = 0; i < MAX_VEX; i++) hoverScale[i] = 1.0f;

    bool showAllVexModal = false;
    float allVexScrollY = 0.0f;
    bool showMatrixModal = false;
    Vector2 matrixScroll = { 0.0f, 0.0f };
    bool showAllEdgeWeights = false; // 默认彻底隐藏普通道路距离标注

    static PathAnimCache animCache = { 0 };

    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        float animDt = (dt > 0.05f) ? 0.05f : dt; // 防止拖动窗口或切换焦点时 dt 突增导致瞬移
        if (hlMode != MODE_NONE && animCache.totalLen >= 1.0f) {
            animCache.animDist = fmodf(animCache.animDist + 220.0f * animDt, animCache.totalLen);
        }
        if (toastTimer > 0.0f) {
            toastTimer -= dt;
            if (toastTimer < 0.0f) toastTimer = 0.0f;
        }

        int winW = GetScreenWidth();
        int winH = GetScreenHeight();
        float canvasW = winW * 0.70f;
        float panelX = canvasW;
        float panelW = winW - canvasW;

        // 推进 Dijkstra 算法过程演示动画（约 0.12 秒/步）
        if (demoAlgoActive) {
            demoTimer += animDt;
            while (demoTimer >= 0.12f && demoAlgoActive) {
                demoTimer -= 0.12f;
                demoStep++;
                if (demoStep >= dTrace.visitCount) {
                    demoAlgoActive = false;
                    if (dTrace.found) {
                        hlMode = MODE_SHORTEST;
                        activePath = dTrace.finalPath;
                        BuildPathAnimCache(&G, &activePath, &animCache);
                        FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                        FormatPathDetails(&G, &activePath, "Dijkstra 最短路径", resultText, sizeof(resultText));
                    } else {
                        hlMode = MODE_NONE;
                        animCache.ptCount = 0;
                        animCache.totalLen = 0.0f;
                        snprintf(resultText, sizeof(resultText), "未找到从 [%d]%s 到 [%d]%s 的连通路径！",
                                 startIdx, G.vex[startIdx].name, endIdx, G.vex[endIdx].name);
                    }
                    resultScrollY = 0.0f;
                    stepListScrollY = 0.0f;
                }
            }
        }

        // 平滑镜头飞跃插值（指数逼近）
        if (camAnimating) {
            float lerpF = 1.0f - expf(-8.0f * animDt);
            camera.target.x += (camTargetPos.x - camera.target.x) * lerpF;
            camera.target.y += (camTargetPos.y - camera.target.y) * lerpF;
            camera.zoom += (camTargetZoom - camera.zoom) * lerpF;
            if (hypotf(camTargetPos.x - camera.target.x, camTargetPos.y - camera.target.y) < 0.5f &&
                fabsf(camTargetZoom - camera.zoom) < 0.002f) {
                camera.target = camTargetPos;
                camera.zoom = camTargetZoom;
                camAnimating = false;
            }
        }

        Rectangle canvasRect = { 0, 0, canvasW, (float)winH };
        Vector2 mousePos = GetMousePosition();
        bool anyModalOpen = showAllVexModal || showMatrixModal;

        if (IsKeyPressed(KEY_ESCAPE)) {
            if (showAllVexModal) {
                showAllVexModal = false;
            } else if (showMatrixModal) {
                showMatrixModal = false;
            } else if (ctxMenuOpen) {
                ctxMenuOpen = false;
            } else if (searchBoxEdit) {
                searchBoxEdit = false;
            } else if (pickOnCanvasMode) {
                pickOnCanvasMode = false;
                pickStep = 0;
            }
        }

        // 鹰眼图区域定义（画布右下角）与缩放按钮区域（鹰眼图上方）
        Rectangle miniRect = minimapOpen
            ? (Rectangle){ canvasW - 184.0f, (float)winH - 144.0f, 170.0f, 130.0f }
            : (Rectangle){ canvasW - 92.0f, (float)winH - 38.0f, 78.0f, 26.0f };
        Rectangle zoomPlusRect  = { canvasW - 44.0f, miniRect.y - 72.0f, 30.0f, 30.0f };
        Rectangle zoomMinusRect = { canvasW - 44.0f, miniRect.y - 38.0f, 30.0f, 30.0f };
        bool bgLayerActive = (bgLayerMode == 1 && hasBgVec) || (bgLayerMode == 2 && hasBgSat);
        Rectangle topUiBlock = bgLayerActive
            ? (Rectangle){ 14.0f, 14.0f, 690.0f, 74.0f }
            : (Rectangle){ 14.0f, 14.0f, 690.0f, 42.0f };
        bool overZoomBtns = CheckCollisionPointRec(mousePos, zoomPlusRect) ||
                            CheckCollisionPointRec(mousePos, zoomMinusRect);
        bool overTopUi = CheckCollisionPointRec(mousePos, topUiBlock) || overZoomBtns;
        bool overMinimap = CheckCollisionPointRec(mousePos, miniRect);

        // --------------------------------------------------------------------
        // 画布交互处理（仅在无弹窗且鼠标位于左侧画布时生效）
        // --------------------------------------------------------------------
        int hoveredVertex = -1;
        Rectangle ctxMenuRect = { ctxMenuPos.x, ctxMenuPos.y, 162.0f, 178.0f };
        bool overCtxMenu = ctxMenuOpen && CheckCollisionPointRec(mousePos, ctxMenuRect);

        if (!anyModalOpen && CheckCollisionPointRec(mousePos, canvasRect)) {
            // 鹰眼图点击/拖拽跳转视野
            if (minimapOpen && overMinimap) {
                Rectangle miniToggleBtn = { miniRect.x + miniRect.width - 42.0f, miniRect.y + 4.0f, 38.0f, 18.0f };
                if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !CheckCollisionPointRec(mousePos, miniToggleBtn)) {
                    minimapDragging = true;
                }
            }
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) minimapDragging = false;
            if (minimapDragging && minimapOpen && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
                camAnimating = false;
                float nx = (mousePos.x - miniRect.x) / miniRect.width;
                float ny = (mousePos.y - miniRect.y) / miniRect.height;
                if (nx < 0.0f) nx = 0.0f;
                if (nx > 1.0f) nx = 1.0f;
                if (ny < 0.0f) ny = 0.0f;
                if (ny > 1.0f) ny = 1.0f;
                camera.offset = (Vector2){ canvasW * 0.5f, winH * 0.5f };
                camera.target = (Vector2){ nx * MAP_WORLD_W, ny * MAP_WORLD_H };
            }

            Vector2 worldMouse = GetScreenToWorld2D(mousePos, camera);

            // 鼠标滚轮以指针为中心缩放（立即交还镜头控制权）
            float wheel = GetMouseWheelMove();
            if (wheel != 0.0f) {
                camAnimating = false;
                ctxMenuOpen = false;
                camera.offset = mousePos;
                camera.target = worldMouse;
                float scaleFactor = 1.0f + (0.15f * fabsf(wheel));
                if (wheel < 0) scaleFactor = 1.0f / scaleFactor;
                float nextZoom = camera.zoom * scaleFactor;
                float minZoom = GetMinCoverZoom(canvasW, (float)winH);
                if (nextZoom < minZoom) nextZoom = minZoom;
                if (nextZoom > 4.50f) nextZoom = 4.50f;
                camera.zoom = nextZoom;
                ClampCameraToWorld(&camera, canvasW, (float)winH);
            }

            // 检测悬停景点
            float hitRadius = 18.0f / camera.zoom;
            if (hitRadius < 12.0f) hitRadius = 12.0f;
            if (!overCtxMenu && !overTopUi && !overMinimap) {
                for (int i = 0; i < G.vexCount; i++) {
                    Vector2 vp = GetVertexWorldPos(&G.vex[i]);
                    if (CheckCollisionPointCircle(worldMouse, vp, hitRadius)) {
                        hoveredVertex = i;
                        break;
                    }
                }
            }

            // 右键按下记录起点，区分「右键点击弹窗」与「右键拖拽平移」
            if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && !overMinimap) {
                rDownPos = mousePos;
                rDownVertex = hoveredVertex;
                rDownValid = true;
            }
            if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) {
                if (rDownValid && hypotf(mousePos.x - rDownPos.x, mousePos.y - rDownPos.y) < 6.0f &&
                    rDownVertex != -1 && !overTopUi && !overMinimap) {
                    ctxMenuOpen = true;
                    ctxMenuVertex = rDownVertex;
                    float mx = fminf(mousePos.x, canvasW - 170.0f);
                    float my = fminf(mousePos.y, (float)winH - 186.0f);
                    if (mx < 8.0f) mx = 8.0f;
                    if (my < 54.0f) my = 54.0f;
                    ctxMenuPos = (Vector2){ mx, my };
                }
                rDownValid = false;
            }

            // 右键拖拽，或左键在空白处拖拽平移（按下即刻终止镜头自动插值，绝不拉扯）
            static bool isDragging = false;
            if (!overCtxMenu && !overMinimap && !minimapDragging &&
                (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) ||
                 (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && hoveredVertex == -1 && !overTopUi))) {
                isDragging = true;
                camAnimating = false;
                if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) ctxMenuOpen = false;
            }
            if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT) || IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                isDragging = false;
            }
            if (isDragging && (IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || IsMouseButtonDown(MOUSE_BUTTON_LEFT))) {
                Vector2 delta = GetMouseDelta();
                if (fabsf(delta.x) > 0.1f || fabsf(delta.y) > 0.1f) {
                    camAnimating = false;
                }
                camera.target.x -= delta.x / camera.zoom;
                camera.target.y -= delta.y / camera.zoom;
            }

            // 左键点击景点
            if (!overCtxMenu && !overTopUi && !overMinimap &&
                IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && hoveredVertex != -1) {
                ctxMenuOpen = false;
                selectedVertex = hoveredVertex;
                if (pickOnCanvasMode) {
                    if (pickStep == 0) {
                        startIdx = hoveredVertex;
                        pickStep = 1;
                        snprintf(resultText, sizeof(resultText),
                                 "【画布点选】已将起点设为：[%d] %s\n请继续点击画布上的目标景点作为终点。",
                                 startIdx, G.vex[startIdx].name);
                    } else {
                        endIdx = hoveredVertex;
                        pickStep = 0;
                        snprintf(resultText, sizeof(resultText),
                                 "【画布点选】已将终点设为：[%d] %s\n当前区间：[%d]%s -> [%d]%s，可点击右侧算法按钮查询。",
                                 endIdx, G.vex[endIdx].name,
                                 startIdx, G.vex[startIdx].name,
                                 endIdx, G.vex[endIdx].name);
                    }
                    hlMode = MODE_NONE;
                    resultScrollY = 0.0f;
                } else {
                    char idStr[16];
                    snprintf(idStr, sizeof(idStr), "%d", hoveredVertex);
                    hlMode = MODE_NONE;
                    QueryVertexInfo(&G, idStr, resultText, sizeof(resultText));
                    resultScrollY = 0.0f;
                }
            }
        }

        // 平滑更新节点悬停缩放动画
        for (int i = 0; i < G.vexCount; i++) {
            float targetS = (i == hoveredVertex) ? 1.45f : 1.0f;
            hoverScale[i] += (targetS - hoverScale[i]) * fminf(1.0f, dt * 14.0f);
        }

        // 约束镜头始终不露出地图外黑边（支持窗口缩放/拖拽/动画）
        ClampCameraToWorld(&camera, canvasW, (float)winH);

        // --------------------------------------------------------------------
        // 开始绘制
        // --------------------------------------------------------------------
        BeginDrawing();
        ClearBackground(theme.winBg);

        // ==================== 左侧画布区 ====================
        Vector2 viewTL = GetScreenToWorld2D((Vector2){ 0.0f, 0.0f }, camera);
        Vector2 viewBR = GetScreenToWorld2D((Vector2){ canvasW, (float)winH }, camera);
        Rectangle viewWorldRect = {
            fminf(viewTL.x, viewBR.x) - 20.0f,
            fminf(viewTL.y, viewBR.y) - 20.0f,
            fabsf(viewBR.x - viewTL.x) + 40.0f,
            fabsf(viewBR.y - viewTL.y) + 40.0f
        };

        BeginScissorMode(0, 0, (int)canvasW, winH);
        BeginMode2D(camera);

        // 先铺底色，再叠加带透明度的高德矢量/卫星底图或可见网格
        DrawRectangle((int)viewWorldRect.x, (int)viewWorldRect.y,
                      (int)viewWorldRect.width, (int)viewWorldRect.height, theme.canvasBg);
        if (bgLayerMode == 1 && hasBgVec) {
            DrawTexturePro(bgVecTex,
                           (Rectangle){ 0, 0, (float)bgVecTex.width, (float)bgVecTex.height },
                           (Rectangle){ BG_WORLD_X, BG_WORLD_Y, BG_WORLD_W, BG_WORLD_H },
                           (Vector2){ 0, 0 }, 0.0f, Fade(WHITE, bgAlpha));
        } else if (bgLayerMode == 2 && hasBgSat) {
            // 卫星图始终垫深色底，避免日间模式下浅白画布底色导致卫星影像泛白发灰
            DrawRectangle((int)BG_WORLD_X, (int)BG_WORLD_Y,
                          (int)BG_WORLD_W, (int)BG_WORLD_H, (Color){ 15, 23, 42, 255 });
            DrawTexturePro(bgSatTex,
                           (Rectangle){ 0, 0, (float)bgSatTex.width, (float)bgSatTex.height },
                           (Rectangle){ BG_WORLD_X, BG_WORLD_Y, BG_WORLD_W, BG_WORLD_H },
                           (Vector2){ 0, 0 }, 0.0f, Fade(WHITE, bgAlpha));
        } else {
            float visW = viewWorldRect.width;
            float visH = viewWorldRect.height;
            float gridStep = 60.0f;
            while ((visW / gridStep + visH / gridStep) > 56.0f) {
                gridStep *= 2.0f;
            }
            float startGX = floorf(viewWorldRect.x / gridStep) * gridStep;
            float endGX   = viewWorldRect.x + visW;
            float startGY = floorf(viewWorldRect.y / gridStep) * gridStep;
            float endGY   = viewWorldRect.y + visH;
            for (float gx = startGX; gx <= endGX; gx += gridStep) {
                DrawLineV((Vector2){ gx, viewWorldRect.y }, (Vector2){ gx, endGY }, theme.gridLine);
            }
            for (float gy = startGY; gy <= endGY; gy += gridStep) {
                DrawLineV((Vector2){ viewWorldRect.x, gy }, (Vector2){ endGX, gy }, theme.gridLine);
            }
            DrawRectangleLines(0, 0, (int)MAP_WORLD_W, (int)MAP_WORLD_H, theme.canvasBorder);
        }

        // 绘制所有道路边（严格 j > i 去重，结合包围盒视口裁剪）
        for (int i = 0; i < G.vexCount; i++) {
            for (int j = i + 1; j < G.vexCount; j++) {
                if (G.adj[i][j] < INF) {
                    if (!CheckCollisionRecs(edgeBounds[i][j], viewWorldRect)) continue;
                    bool isHL = (!demoAlgoActive && hlMode != MODE_NONE) && IsEdgeInPath(&activePath, i, j);
                    if (!isHL) {
                        Vector2 pts[MAX_EDGE_PTS + 2];
                        int cnt = GetEdgeWorldPolyline(&G, i, j, pts, MAX_EDGE_PTS + 2);
                        DrawSmoothPolyline(pts, cnt, 3.2f, theme.roadNormal);
                    }
                }
            }
        }

        // DFS 备选可行路径参照线：当查看第 2 条及以上时，用半透明细绿线同时保留最短路参照
        if (!demoAlgoActive && hlMode == MODE_FEASIBLE && feasibleCount > 1 && feasibleIdx > 0) {
            const PathResult *shortestRef = &feasiblePaths[0];
            Color refCol = Fade((Color){ 34, 197, 94, 255 }, 0.45f);
            for (int i = 0; i < shortestRef->length - 1; i++) {
                Vector2 pts[MAX_EDGE_PTS + 2];
                int cnt = GetEdgeWorldPolyline(&G, shortestRef->nodes[i], shortestRef->nodes[i + 1], pts, MAX_EDGE_PTS + 2);
                DrawSmoothPolyline(pts, cnt, 3.0f, refCol);
            }
        }

        // 绘制 Dijkstra 算法演示过程中的松弛边（亮蓝色）
        bool demoVisited[MAX_VEX] = { false };
        if (demoAlgoActive) {
            for (int i = 0; i <= demoStep && i < dTrace.visitCount; i++) {
                demoVisited[dTrace.visitOrder[i]] = true;
            }
            Color stepCol = (Color){ 14, 165, 233, 255 };
            for (int r = 0; r < dTrace.relaxCount; r++) {
                if (dTrace.relaxStep[r] <= demoStep) {
                    Vector2 pts[MAX_EDGE_PTS + 2];
                    int cnt = GetEdgeWorldPolyline(&G, dTrace.relaxFrom[r], dTrace.relaxTo[r], pts, MAX_EDGE_PTS + 2);
                    DrawSmoothPolyline(pts, cnt, 4.5f, stepCol);
                }
            }
        }

        // 绘制高亮路径边（外圈柔光 + 内圈亮线 + 悬停分段闪烁高亮 + 静态方向箭头 + 匀速光球）
        if (!demoAlgoActive && hlMode != MODE_NONE && activePath.length >= 2) {
            Color hlColor = (hlMode == MODE_SHORTEST) ? (Color){ 34, 197, 94, 255 } :
                            (hlMode == MODE_TOUR)     ? (Color){ 245, 158, 11, 255 } :
                                                        (Color){ 56, 189, 248, 255 };
            Color glowColor = {
                (unsigned char)((hlColor.r * 35 + theme.canvasBg.r * 65) / 100),
                (unsigned char)((hlColor.g * 35 + theme.canvasBg.g * 65) / 100),
                (unsigned char)((hlColor.b * 35 + theme.canvasBg.b * 65) / 100),
                255
            };
            for (int i = 0; i < activePath.length - 1; i++) {
                Vector2 pts[MAX_EDGE_PTS + 2];
                int cnt = GetEdgeWorldPolyline(&G, activePath.nodes[i], activePath.nodes[i + 1], pts, MAX_EDGE_PTS + 2);
                DrawSmoothPolyline(pts, cnt, 8.5f, glowColor);
            }
            for (int i = 0; i < activePath.length - 1; i++) {
                Vector2 pts[MAX_EDGE_PTS + 2];
                int cnt = GetEdgeWorldPolyline(&G, activePath.nodes[i], activePath.nodes[i + 1], pts, MAX_EDGE_PTS + 2);
                DrawSmoothPolyline(pts, cnt, 4.5f, hlColor);
            }
            // 右侧步骤列表悬停联动：亮黄色闪烁加粗突出对应路段
            if (hoveredStepIdx >= 0 && hoveredStepIdx < activePath.length - 1) {
                float pulse = 0.65f + 0.35f * sinf((float)GetTime() * 10.0f);
                Vector2 pts[MAX_EDGE_PTS + 2];
                int cnt = GetEdgeWorldPolyline(&G, activePath.nodes[hoveredStepIdx], activePath.nodes[hoveredStepIdx + 1], pts, MAX_EDGE_PTS + 2);
                DrawSmoothPolyline(pts, cnt, 9.5f, Fade((Color){ 250, 204, 21, 255 }, pulse));
            }
            DrawPathDirectionArrows(&animCache, camera.zoom);
            DrawPathMovingDot(&animCache);
        }

        // 绘制所有景点顶点圆点与编号（按功能分类配色，导航起/终/途经点优先高亮）
        for (int i = 0; i < G.vexCount; i++) {
            Vector2 vp = GetVertexWorldPos(&G.vex[i]);
            float r = 13.0f * hoverScale[i];

            Color fillCol = GetSpotCategoryColor(G.vex[i].name, isDarkTheme);
            if (i == startIdx) fillCol = (Color){ 34, 197, 94, 255 };
            else if (i == endIdx) fillCol = (Color){ 239, 68, 68, 255 };
            else if (i == viaIdx) fillCol = (Color){ 245, 158, 11, 255 };
            else if (demoAlgoActive && demoVisited[i]) fillCol = (Color){ 14, 165, 233, 255 };
            else if (i == selectedVertex) fillCol = (Color){ 250, 204, 21, 255 };

            if (i == selectedVertex || i == startIdx || i == endIdx || i == viaIdx || (demoAlgoActive && demoVisited[i])) {
                DrawCircleV(vp, r + 5.0f, Fade(fillCol, 0.32f));
            }
            DrawCircleV(vp, r, fillCol);
            DrawCircleLines((int)vp.x, (int)vp.y, r, WHITE);

            char idLbl[8];
            snprintf(idLbl, sizeof(idLbl), "%d", i);
            Vector2 idSize = MeasureTextEx(font, idLbl, 15.0f, 1.0f);
            DrawTextEx(font, idLbl, (Vector2){ vp.x - idSize.x * 0.5f, vp.y - idSize.y * 0.5f },
                       15.0f, 1.0f, (Color){ 15, 23, 42, 255 });
        }

        EndMode2D();

        // ==================== 屏幕空间固定字号标签绘制 ====================
        // 1A. 若用户勾选「显示全部边权」，才绘制非高亮普通道路的距离标签（默认关闭）
        if (showAllEdgeWeights && camera.zoom >= 0.7f) {
            for (int i = 0; i < G.vexCount; i++) {
                for (int j = i + 1; j < G.vexCount; j++) {
                    if (G.adj[i][j] >= INF) continue;
                    if (hlMode != MODE_NONE && IsEdgeInPath(&activePath, i, j)) continue;

                    Vector2 pts[MAX_EDGE_PTS + 2];
                    int cnt = GetEdgeWorldPolyline(&G, i, j, pts, MAX_EDGE_PTS + 2);
                    Vector2 midWorld = GetPolylineMidpoint(pts, cnt);
                    Vector2 midScreen = GetWorldToScreen2D(midWorld, camera);
                    if (midScreen.x < -60.0f || midScreen.x > canvasW + 60.0f ||
                        midScreen.y < -40.0f || midScreen.y > winH + 40.0f) continue;

                    char dBuf[16];
                    snprintf(dBuf, sizeof(dBuf), "%dm", G.adj[i][j]);
                    float dFontSize = 11.0f;
                    float padX = 2.5f, padY = 1.0f;
                    Vector2 ts = MeasureTextEx(font, dBuf, dFontSize, 1.0f);
                    Rectangle pill = {
                        midScreen.x - ts.x * 0.5f - padX,
                        midScreen.y - ts.y * 0.5f - padY,
                        ts.x + padX * 2.0f,
                        ts.y + padY * 2.0f
                    };
                    DrawRectangleRounded(pill, 0.35f, 4, (Color){ 15, 23, 42, 180 });
                    DrawTextEx(font, dBuf, (Vector2){ pill.x + padX, pill.y + padY },
                               dFontSize, 1.0f, (Color){ 186, 200, 218, 215 });
                }
            }
        }

        // 1B. 仅在当前高亮路径（最短路径/游览路线/可行路径）上绘制清晰的分段距离（12.0f 固定字号，精准位于折线 50% 中点）
        if (hlMode != MODE_NONE && activePath.length >= 2) {
            for (int i = 0; i < activePath.length - 1; i++) {
                int u = activePath.nodes[i];
                int v = activePath.nodes[i + 1];
                if (G.adj[u][v] >= INF) continue;

                Vector2 pts[MAX_EDGE_PTS + 2];
                int cnt = GetEdgeWorldPolyline(&G, u, v, pts, MAX_EDGE_PTS + 2);
                Vector2 midWorld = GetPolylineMidpoint(pts, cnt);
                Vector2 midScreen = GetWorldToScreen2D(midWorld, camera);
                if (midScreen.x < -60.0f || midScreen.x > canvasW + 60.0f ||
                    midScreen.y < -40.0f || midScreen.y > winH + 40.0f) continue;

                char dBuf[16];
                snprintf(dBuf, sizeof(dBuf), "%dm", G.adj[u][v]);
                float dFontSize = 12.0f;
                float padX = 4.0f, padY = 2.0f;
                Vector2 ts = MeasureTextEx(font, dBuf, dFontSize, 1.0f);
                Rectangle pill = {
                    midScreen.x - ts.x * 0.5f - padX,
                    midScreen.y - ts.y * 0.5f - padY,
                    ts.x + padX * 2.0f,
                    ts.y + padY * 2.0f
                };
                DrawRectangleRounded(pill, 0.45f, 6, (Color){ 253, 224, 71, 240 });
                DrawTextEx(font, dBuf, (Vector2){ pill.x + padX, pill.y + padY },
                           dFontSize, 1.0f, (Color){ 15, 23, 42, 255 });
            }
        }

        // 2. 景点名称标签（屏幕空间固定 14.0f 字号 + LOD 碰撞检测防重叠）
        Rectangle placedRects[MAX_VEX];
        int placedCount = 0;
        for (int pass = 0; pass < 2; pass++) {
            bool priorityPass = (pass == 0);
            for (int i = 0; i < G.vexCount; i++) {
                bool isPriority = (i == startIdx || i == endIdx || i == selectedVertex || i == hoveredVertex ||
                                   (!demoAlgoActive && hlMode != MODE_NONE && IsVertexInPath(&activePath, i)));
                if (isPriority != priorityPass) continue;

                Vector2 vp = GetVertexWorldPos(&G.vex[i]);
                Vector2 sp = GetWorldToScreen2D(vp, camera);
                if (sp.x < -120.0f || sp.x > canvasW + 120.0f ||
                    sp.y < -60.0f || sp.y > winH + 60.0f) continue;

                float screenR = 13.0f * hoverScale[i] * camera.zoom;
                Vector2 nameSize = vexNameSizes[i];
                Rectangle lblBg = {
                    sp.x - nameSize.x * 0.5f - 5.0f,
                    sp.y + screenR + 4.0f,
                    nameSize.x + 10.0f,
                    nameSize.y + 3.0f
                };

                if (!priorityPass) {
                    bool overlaps = false;
                    for (int k = 0; k < placedCount; k++) {
                        if (CheckCollisionRecs(lblBg, placedRects[k])) {
                            overlaps = true;
                            break;
                        }
                    }
                    if (overlaps) continue;
                }

                DrawRectangleRounded(lblBg, 0.25f, 4, theme.labelBg);
                DrawTextEx(font, G.vex[i].name, (Vector2){ lblBg.x + 5.0f, lblBg.y + 1.5f },
                           14.0f, 1.0f, theme.labelText);
                if (placedCount < MAX_VEX) {
                    placedRects[placedCount++] = lblBg;
                }
            }
        }

        // 3. 起/途经/终点专属定位气泡徽标（「起」/「经」/「终」）
        if (startIdx >= 0 && startIdx < G.vexCount) {
            Vector2 sp = GetWorldToScreen2D(GetVertexWorldPos(&G.vex[startIdx]), camera);
            DrawPinBadge(font, sp, 13.0f * hoverScale[startIdx] * camera.zoom, "起", (Color){ 34, 197, 94, 255 });
        }
        if (viaIdx >= 0 && viaIdx < G.vexCount && viaIdx != startIdx && viaIdx != endIdx) {
            Vector2 vp = GetWorldToScreen2D(GetVertexWorldPos(&G.vex[viaIdx]), camera);
            DrawPinBadge(font, vp, 13.0f * hoverScale[viaIdx] * camera.zoom, "经", (Color){ 245, 158, 11, 255 });
        }
        if (endIdx >= 0 && endIdx < G.vexCount && endIdx != startIdx) {
            Vector2 ep = GetWorldToScreen2D(GetVertexWorldPos(&G.vex[endIdx]), camera);
            DrawPinBadge(font, ep, 13.0f * hoverScale[endIdx] * camera.zoom, "终", (Color){ 239, 68, 68, 255 });
        }

        // 画布左上角工具栏（防重叠紧凑排布）
        if (anyModalOpen) GuiLock();
        if (GuiButton((Rectangle){ 14, 14, 88, 32 }, "重置视角")) {
            camTargetPos = (Vector2){ MAP_WORLD_W * 0.5f, MAP_WORLD_H * 0.5f };
            camTargetZoom = GetMinCoverZoom(canvasW, (float)winH);
            camera.offset = (Vector2){ canvasW * 0.5f, winH * 0.5f };
            camAnimating = true;
        }
        const char *pickBtnText = pickOnCanvasMode ? "点选起终:开" : "点选起终:关";
        if (GuiButton((Rectangle){ 108, 14, 116, 32 }, pickBtnText)) {
            pickOnCanvasMode = !pickOnCanvasMode;
            pickStep = 0;
        }
        DrawRectangleRounded((Rectangle){ 230, 14, 128, 32 }, 0.2f, 4, Fade(theme.labelBg, 0.92f));
        GuiCheckBox((Rectangle){ 237, 19, 20, 20 }, "显示边权", &showAllEdgeWeights);

        if (GuiButton((Rectangle){ 364, 14, 88, 32 }, isDarkTheme ? "日间模式" : "夜间模式")) {
            isDarkTheme = !isDarkTheme;
            ApplyTheme(isDarkTheme, &theme);
        }
        if (GuiButton((Rectangle){ 458, 14, 88, 32 }, "保存截图")) {
            snprintf(shotFilename, sizeof(shotFilename), "campus_shot_%ld.png", (long)time(NULL));
            pendingScreenshot = true;
        }
        if (hasAnyBg) {
            const char *layerBtnText = (bgLayerMode == 1) ? "底图:高德矢量" :
                                       (bgLayerMode == 2) ? "底图:高德卫星" : "底图:网格";
            if (GuiButton((Rectangle){ 552, 14, 124, 32 }, layerBtnText)) {
                for (int tries = 0; tries < 3; tries++) {
                    bgLayerMode = (bgLayerMode + 1) % 3;
                    if (bgLayerMode == 0 || (bgLayerMode == 1 && hasBgVec) || (bgLayerMode == 2 && hasBgSat)) break;
                }
            }
        }

        // 当前启用高德底图时，显示底图透明度滑块
        if (bgLayerActive) {
            DrawRectangleRounded((Rectangle){ 14, 52, 240, 28 }, 0.2f, 4, Fade(theme.labelBg, 0.90f));
            DrawTextEx(font, "底图透明度", (Vector2){ 22, 58 }, 14, 1.0f, theme.textMuted);
            GuiSliderBar((Rectangle){ 104, 57, 140, 18 }, NULL, NULL, &bgAlpha, 0.0f, 1.0f);
        }

        // 右上角极简指北针
        DrawCompass(font, canvasW - 38.0f, 44.0f, &theme);

        // 截图保存成功轻提示（绘制在触发截图后的下一帧，避免截进图里）
        if (toastTimer > 0.0f && !pendingScreenshot) {
            Vector2 tSize = MeasureTextEx(font, toastMsg, 15.0f, 1.0f);
            Rectangle toastRect = { (canvasW - tSize.x - 28.0f) * 0.5f, 54.0f, tSize.x + 28.0f, 30.0f };
            DrawRectangleRounded(toastRect, 0.3f, 6, (Color){ 21, 128, 61, 240 });
            DrawTextEx(font, toastMsg, (Vector2){ toastRect.x + 14.0f, toastRect.y + 7.0f }, 15.0f, 1.0f, WHITE);
        }

        // Dijkstra 算法过程播报状态条
        if (demoAlgoActive && dTrace.visitCount > 0) {
            int curIdx = (demoStep < dTrace.visitCount) ? demoStep : (dTrace.visitCount - 1);
            int curV = dTrace.visitOrder[curIdx];
            char stepMsg[160];
            snprintf(stepMsg, sizeof(stepMsg),
                     "Dijkstra 寻路中：已确定第 %d/%d 个节点 [%s]...",
                     curIdx + 1, dTrace.visitCount, G.vex[curV].name);
            Vector2 smSize = MeasureTextEx(font, stepMsg, 16.0f, 1.0f);
            float bannerY = bgLayerActive ? 88.0f : 56.0f;
            Rectangle stepBanner = { 14, bannerY, smSize.x + 24.0f, 30.0f };
            DrawRectangleRounded(stepBanner, 0.25f, 6, (Color){ 14, 165, 233, 235 });
            DrawTextEx(font, stepMsg, (Vector2){ 26, bannerY + 6.0f }, 16.0f, 1.0f, WHITE);
        }

        // 画布左下角：动态比例尺 + 分类颜色图例 + FPS 显示
        DrawScaleBar(font, 22.0f, (float)winH - 58.0f, camera.zoom, metersPerWorldPx, &theme);
        char fpsBuf[24];
        snprintf(fpsBuf, sizeof(fpsBuf), "FPS: %d", GetFPS());
        float barW = fminf(canvasW - 210.0f, 470.0f);
        DrawRectangleRounded((Rectangle){ 14, winH - 36, barW, 26 }, 0.2f, 4, Fade(theme.labelBg, 0.92f));
        float lx = 22.0f;
        const char *catLabels[] = { "教学", "餐饮", "生活", "运动", "出入口" };
        Color catCols[] = {
            GetSpotCategoryColor("楼", isDarkTheme),
            GetSpotCategoryColor("饭堂", isDarkTheme),
            GetSpotCategoryColor("宿舍", isDarkTheme),
            GetSpotCategoryColor("操场", isDarkTheme),
            GetSpotCategoryColor("门", isDarkTheme)
        };
        for (int c = 0; c < 5; c++) {
            DrawCircleV((Vector2){ lx + 5.0f, winH - 23.0f }, 5.0f, catCols[c]);
            DrawTextEx(font, catLabels[c], (Vector2){ lx + 13.0f, winH - 30.0f }, 13, 1.0f, theme.textMuted);
            lx += (c == 4) ? 62.0f : 48.0f;
        }
        DrawTextEx(font, fpsBuf, (Vector2){ 14.0f + barW - 64.0f, winH - 30.0f }, 13, 1.0f, theme.accent);

        // 画布右下角：迷你鹰眼图（Minimap，仅显示景点圆点、当前高亮路线与视野框，保持简洁清晰）
        if (minimapOpen) {
            DrawRectangleRounded(miniRect, 0.05f, 6, Fade(theme.panelBoxBg, 0.88f));
            DrawRectangleRoundedLines(miniRect, 0.05f, 6, 1.2f, theme.panelBorder);
            float sx = miniRect.width / MAP_WORLD_W;
            float sy = miniRect.height / MAP_WORLD_H;
            if (!demoAlgoActive && hlMode != MODE_NONE && activePath.length >= 2) {
                Color mHl = (hlMode == MODE_SHORTEST) ? (Color){ 34, 197, 94, 255 } :
                            (hlMode == MODE_TOUR)     ? (Color){ 245, 158, 11, 255 } :
                                                        (Color){ 56, 189, 248, 255 };
                for (int i = 0; i < activePath.length - 1; i++) {
                    int u = activePath.nodes[i], v = activePath.nodes[i + 1];
                    Vector2 p1 = { miniRect.x + G.vex[u].x * MAP_WORLD_W * sx, miniRect.y + G.vex[u].y * MAP_WORLD_H * sy };
                    Vector2 p2 = { miniRect.x + G.vex[v].x * MAP_WORLD_W * sx, miniRect.y + G.vex[v].y * MAP_WORLD_H * sy };
                    DrawLineEx(p1, p2, 2.0f, mHl);
                }
            }
            for (int i = 0; i < G.vexCount; i++) {
                Vector2 mp = { miniRect.x + G.vex[i].x * MAP_WORLD_W * sx, miniRect.y + G.vex[i].y * MAP_WORLD_H * sy };
                Color dotCol = GetSpotCategoryColor(G.vex[i].name, isDarkTheme);
                DrawCircleV(mp, 2.2f, dotCol);
            }
            // 主画布视野框
            Rectangle vpBox = {
                miniRect.x + viewWorldRect.x * sx,
                miniRect.y + viewWorldRect.y * sy,
                viewWorldRect.width * sx,
                viewWorldRect.height * sy
            };
            BeginScissorMode((int)miniRect.x, (int)miniRect.y, (int)miniRect.width, (int)miniRect.height);
            DrawRectangleLinesEx(vpBox, 1.5f, (Color){ 250, 204, 21, 230 });
            EndScissorMode();

            DrawTextEx(font, "鹰眼图", (Vector2){ miniRect.x + 6.0f, miniRect.y + 4.0f }, 12, 1.0f, theme.textMuted);
            if (GuiButton((Rectangle){ miniRect.x + miniRect.width - 42.0f, miniRect.y + 4.0f, 38.0f, 18.0f }, "折叠")) {
                minimapOpen = false;
            }
        } else {
            if (GuiButton(miniRect, "鹰眼图")) {
                minimapOpen = true;
            }
        }

        // 画布右下角：+ / - 缩放按钮（以当前视口中心原地平滑缩放，不偏移镜头）
        if (GuiButton(zoomPlusRect, "+")) {
            Vector2 centerWorld = GetScreenToWorld2D((Vector2){ canvasW * 0.5f, (float)winH * 0.5f }, camera);
            camera.offset = (Vector2){ canvasW * 0.5f, (float)winH * 0.5f };
            camera.target = centerWorld;
            camTargetPos = centerWorld;
            camTargetZoom = fminf(4.5f, camera.zoom * 1.25f);
            camAnimating = true;
        }
        if (GuiButton(zoomMinusRect, "-")) {
            Vector2 centerWorld = GetScreenToWorld2D((Vector2){ canvasW * 0.5f, (float)winH * 0.5f }, camera);
            camera.offset = (Vector2){ canvasW * 0.5f, (float)winH * 0.5f };
            camera.target = centerWorld;
            camTargetPos = centerWorld;
            camTargetZoom = fmaxf(GetMinCoverZoom(canvasW, (float)winH), camera.zoom / 1.25f);
            camAnimating = true;
        }

        // 鼠标悬停景点半透明浮窗（自适应高度 + 分类色竖条，始终清晰可读）
        if (!anyModalOpen && !ctxMenuOpen && hoveredVertex != -1) {
            const Vertex *hv = &G.vex[hoveredVertex];
            Color catCol = GetSpotCategoryColor(hv->name, isDarkTheme);
            float tipW = 300.0f;
            float descH = MeasureTextWrappedHeightUTF8(font, hv->desc, tipW - 26.0f, 15.0f, 1.0f);
            float tipH = fmaxf(68.0f, 38.0f + descH + 8.0f);
            float tipX = fminf(mousePos.x + 18.0f, canvasW - tipW - 10.0f);
            float tipY = fminf(mousePos.y + 18.0f, winH - tipH - 10.0f);
            if (tipX < 10.0f) tipX = 10.0f;
            if (tipY < 10.0f) tipY = 10.0f;
            Rectangle tipRect = { tipX, tipY, tipW, tipH };

            DrawRectangleRounded(tipRect, 0.08f, 6, Fade(theme.labelBg, 0.96f));
            DrawRectangleRoundedLines(tipRect, 0.08f, 6, 1.5f, theme.accent);
            DrawRectangleRounded((Rectangle){ tipX + 5.0f, tipY + 8.0f, 4.0f, tipH - 16.0f }, 0.5f, 4, catCol);

            char titleBuf[80];
            snprintf(titleBuf, sizeof(titleBuf), "[%d] %s", hv->id, hv->name);
            DrawTextEx(font, titleBuf, (Vector2){ tipX + 15.0f, tipY + 8.0f }, 17, 1.0f, theme.accent);
            DrawTextWrappedUTF8(font, hv->desc, (Rectangle){ tipX + 15.0f, tipY + 32.0f, tipW - 24.0f, descH + 4.0f },
                                15.0f, 1.0f, theme.textPrimary, 0.0f, NULL);
        }

        // 景点右键快捷菜单浮层（5 项：起点/终点/途经点/游览/详情）
        if (!anyModalOpen && ctxMenuOpen && ctxMenuVertex >= 0 && ctxMenuVertex < G.vexCount) {
            DrawRectangleRounded(ctxMenuRect, 0.06f, 6, theme.panelBg);
            DrawRectangleRoundedLines(ctxMenuRect, 0.06f, 6, 1.5f, theme.accent);
            float mx = ctxMenuRect.x + 6.0f;
            float mw = ctxMenuRect.width - 12.0f;
            float my = ctxMenuRect.y + 6.0f;
            if (GuiButton((Rectangle){ mx, my, mw, 30 }, "设为起点")) {
                startIdx = ctxMenuVertex;
                ctxMenuOpen = false;
            }
            if (GuiButton((Rectangle){ mx, my + 34, mw, 30 }, "设为终点")) {
                endIdx = ctxMenuVertex;
                ctxMenuOpen = false;
            }
            if (GuiButton((Rectangle){ mx, my + 68, mw, 30 }, "设为途经点")) {
                viaIdx = ctxMenuVertex;
                ctxMenuOpen = false;
            }
            if (GuiButton((Rectangle){ mx, my + 102, mw, 30 }, "从这里开始游览")) {
                startIdx = ctxMenuVertex;
                demoAlgoActive = false;
                feasibleCount = 0;
                PlanTourRoute(&G, startIdx, &activePath);
                hlMode = MODE_TOUR;
                BuildPathAnimCache(&G, &activePath, &animCache);
                FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                FormatPathDetails(&G, &activePath, "推荐游览路线 (贪心+桥接)", resultText, sizeof(resultText));
                stepListScrollY = 0.0f;
                resultScrollY = 0.0f;
                ctxMenuOpen = false;
            }
            if (GuiButton((Rectangle){ mx, my + 136, mw, 30 }, "查看详情")) {
                selectedVertex = ctxMenuVertex;
                hlMode = MODE_NONE;
                char idStr[16];
                snprintf(idStr, sizeof(idStr), "%d", ctxMenuVertex);
                QueryVertexInfo(&G, idStr, resultText, sizeof(resultText));
                FocusCameraOnVertex(&G, ctxMenuVertex, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                resultScrollY = 0.0f;
                ctxMenuOpen = false;
            }
        }

        EndScissorMode();

        // ==================== 右侧卡片化控制与结果面板 ====================
        DrawRectangle((int)panelX, 0, (int)panelW, winH, theme.panelBg);
        DrawLine((int)panelX, 0, (int)panelX, winH, theme.panelBorder);

        float px = panelX + 12.0f;
        float pw = panelW - 24.0f;
        float y = 10.0f;

        DrawTextEx(font, "新湖校区校园导航控制台", (Vector2){ px + 4.0f, y }, 20, 1.0f, theme.accent);
        y += 28.0f;

        // ---------- 卡片 1：搜索与定位 ----------
        Rectangle card1 = { px, y, pw, 68.0f };
        DrawRectangleRounded(card1, 0.06f, 6, theme.panelBoxBg);
        DrawRectangleRoundedLines(card1, 0.06f, 6, 1.0f, theme.panelBorder);
        DrawTextEx(font, "搜索与定位（编号或名称关键词）", (Vector2){ px + 10.0f, y + 6.0f }, 14, 1.0f, theme.textMuted);
        Rectangle searchRect = { px + 10.0f, y + 28.0f, pw - 146.0f, 30.0f };
        if (GuiTextBox(searchRect, searchInput, sizeof(searchInput), searchBoxEdit)) {
            searchBoxEdit = !searchBoxEdit;
        }
        if (GuiButton((Rectangle){ px + pw - 130.0f, y + 28.0f, 58.0f, 30.0f }, "查询") ||
            (searchBoxEdit && IsKeyPressed(KEY_ENTER))) {
            demoAlgoActive = false;
            hlMode = MODE_NONE;
            int found = QueryVertexInfo(&G, searchInput, resultText, sizeof(resultText));
            if (found != -1) {
                selectedVertex = found;
                FocusCameraOnVertex(&G, found, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
            }
            resultScrollY = 0.0f;
        }
        if (GuiButton((Rectangle){ px + pw - 66.0f, y + 28.0f, 56.0f, 30.0f }, "清除")) {
            searchInput[0] = '\0';
            selectedVertex = -1;
            searchBoxEdit = false;
        }

        // 计算搜索实时候选列表（供稍后浮层绘制，同时防穿透下层按钮）
        int searchMatches[6];
        int searchMatchCount = 0;
        if (!anyModalOpen && searchInput[0] != '\0') {
            bool pureNum = IsPureDigits(searchInput);
            int numId = pureNum ? atoi(searchInput) : -1;
            for (int i = 0; i < G.vexCount && searchMatchCount < 6; i++) {
                bool matched = false;
                if (pureNum && i == numId) matched = true;
                else if (strstr(G.vex[i].name, searchInput) != NULL) matched = true;
                else if (strstr(G.vex[i].desc, searchInput) != NULL) matched = true;
                if (matched) searchMatches[searchMatchCount++] = i;
            }
        }
        bool showSearchDropdown = (!anyModalOpen && searchBoxEdit && searchMatchCount > 0);
        Rectangle dropRect = {
            searchRect.x,
            searchRect.y + searchRect.height + 2.0f,
            pw - 20.0f,
            searchMatchCount * 30.0f + 8.0f
        };
        bool overSearchDropdown = showSearchDropdown && CheckCollisionPointRec(mousePos, dropRect);
        if (overSearchDropdown) GuiLock();
        y += 76.0f;

        // ---------- 卡片 2：路线规划 ----------
        bool showDfsBar = (hlMode == MODE_FEASIBLE && feasibleCount > 0);
        float card2H = showDfsBar ? 274.0f : 238.0f;
        Rectangle card2 = { px, y, pw, card2H };
        DrawRectangleRounded(card2, 0.06f, 6, theme.panelBoxBg);
        DrawRectangleRoundedLines(card2, 0.06f, 6, 1.0f, theme.panelBorder);

        float c2x = px + 10.0f;
        float c2w = pw - 20.0f;
        float cy = y + 8.0f;

        // 起点 + 互换按钮（文本区域裁剪防长名溢出，点击可定位）
        DrawTextEx(font, "起点:", (Vector2){ c2x, cy + 5 }, 15, 1.0f, (Color){ 34, 197, 94, 255 });
        if (GuiButton((Rectangle){ c2x + 48, cy, 26, 28 }, "<")) startIdx = (startIdx - 1 + G.vexCount) % G.vexCount;
        char startLbl[80];
        snprintf(startLbl, sizeof(startLbl), "[%d] %s", startIdx, G.vex[startIdx].name);
        Rectangle startBox = { c2x + 76, cy, c2w - 160, 28 };
        DrawRectangleRounded(startBox, 0.15f, 4, theme.panelBg);
        BeginScissorMode((int)startBox.x + 2, (int)startBox.y, (int)startBox.width - 4, (int)startBox.height);
        DrawTextEx(font, startLbl, (Vector2){ c2x + 82, cy + 5 }, 15, 1.0f, theme.textPrimary);
        EndScissorMode();
        if (!anyModalOpen && !overSearchDropdown && CheckCollisionPointRec(mousePos, startBox) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            FocusCameraOnVertex(&G, startIdx, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
        }
        if (GuiButton((Rectangle){ c2x + c2w - 82, cy, 26, 28 }, ">")) startIdx = (startIdx + 1) % G.vexCount;

        if (GuiButton((Rectangle){ c2x + c2w - 50, cy, 50, 62 }, "互换")) {
            int tmp = startIdx; startIdx = endIdx; endIdx = tmp;
            if (hlMode == MODE_SHORTEST) {
                if (ComputeViaShortestPath(&G, startIdx, viaIdx, endIdx, &activePath)) {
                    BuildPathAnimCache(&G, &activePath, &animCache);
                    FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                }
            } else if (hlMode == MODE_FEASIBLE) {
                feasibleCount = FindAllFeasiblePaths(&G, startIdx, endIdx, feasiblePaths);
                if (feasibleCount > 0) {
                    feasibleIdx = 0;
                    activePath = feasiblePaths[0];
                    BuildPathAnimCache(&G, &activePath, &animCache);
                    FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                } else {
                    hlMode = MODE_NONE;
                }
            } else if (hlMode == MODE_TOUR) {
                PlanTourRoute(&G, startIdx, &activePath);
                BuildPathAnimCache(&G, &activePath, &animCache);
                FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
            }
            stepListScrollY = 0.0f;
        }
        cy += 34.0f;

        // 终点（文本区域裁剪防长名溢出，点击可定位）
        DrawTextEx(font, "终点:", (Vector2){ c2x, cy + 5 }, 15, 1.0f, (Color){ 239, 68, 68, 255 });
        if (GuiButton((Rectangle){ c2x + 48, cy, 26, 28 }, "<")) endIdx = (endIdx - 1 + G.vexCount) % G.vexCount;
        char endLbl[80];
        snprintf(endLbl, sizeof(endLbl), "[%d] %s", endIdx, G.vex[endIdx].name);
        Rectangle endBox = { c2x + 76, cy, c2w - 160, 28 };
        DrawRectangleRounded(endBox, 0.15f, 4, theme.panelBg);
        BeginScissorMode((int)endBox.x + 2, (int)endBox.y, (int)endBox.width - 4, (int)endBox.height);
        DrawTextEx(font, endLbl, (Vector2){ c2x + 82, cy + 5 }, 15, 1.0f, theme.textPrimary);
        EndScissorMode();
        if (!anyModalOpen && !overSearchDropdown && CheckCollisionPointRec(mousePos, endBox) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            FocusCameraOnVertex(&G, endIdx, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
        }
        if (GuiButton((Rectangle){ c2x + c2w - 82, cy, 26, 28 }, ">")) endIdx = (endIdx + 1) % G.vexCount;
        cy += 34.0f;

        // 途经点（可选）
        DrawTextEx(font, "途经:", (Vector2){ c2x, cy + 5 }, 15, 1.0f, (Color){ 245, 158, 11, 255 });
        char viaLbl[80];
        if (viaIdx >= 0 && viaIdx < G.vexCount) snprintf(viaLbl, sizeof(viaLbl), "[%d] %s", viaIdx, G.vex[viaIdx].name);
        else snprintf(viaLbl, sizeof(viaLbl), "无 (右键景点可设途经点)");
        Rectangle viaBox = { c2x + 48, cy, c2w - 104, 26 };
        DrawRectangleRounded(viaBox, 0.15f, 4, theme.panelBg);
        BeginScissorMode((int)viaBox.x + 2, (int)viaBox.y, (int)viaBox.width - 4, (int)viaBox.height);
        DrawTextEx(font, viaLbl, (Vector2){ c2x + 54, cy + 5 }, 14, 1.0f, (viaIdx >= 0) ? theme.textPrimary : theme.textMuted);
        EndScissorMode();
        if (GuiButton((Rectangle){ c2x + c2w - 50, cy, 50, 26 }, "清除")) {
            viaIdx = -1;
        }
        cy += 32.0f;

        // 算法演示勾选框
        GuiCheckBox((Rectangle){ c2x, cy + 2, 18, 18 }, "演示算法过程 (Dijkstra)", &demoAlgoMode);
        cy += 24.0f;

        // 功能按钮组
        float halfW = (c2w - 8.0f) * 0.5f;
        if (GuiButton((Rectangle){ c2x, cy, halfW, 30 }, "最短路径 (Dijkstra)")) {
            feasibleCount = 0;
            demoAlgoActive = false;
            stepListScrollY = 0.0f;
            if (startIdx == endIdx) {
                hlMode = MODE_NONE;
                animCache.ptCount = 0; animCache.totalLen = 0.0f;
                snprintf(resultText, sizeof(resultText), "起点与终点相同（[%d] %s），无需移动！", startIdx, G.vex[startIdx].name);
            } else if (demoAlgoMode && (viaIdx < 0 || viaIdx == startIdx || viaIdx == endIdx)) {
                DijkstraWithTrace(&G, startIdx, endIdx, &dTrace);
                if (dTrace.visitCount > 0) {
                    hlMode = MODE_NONE;
                    demoAlgoActive = true; demoStep = 0; demoTimer = 0.0f;
                    snprintf(resultText, sizeof(resultText), "正在演示 Dijkstra 算法搜索过程...");
                }
            } else if (ComputeViaShortestPath(&G, startIdx, viaIdx, endIdx, &activePath)) {
                hlMode = MODE_SHORTEST;
                BuildPathAnimCache(&G, &activePath, &animCache);
                FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                FormatPathDetails(&G, &activePath, (viaIdx >= 0) ? "途经点最短路径" : "Dijkstra 最短路径", resultText, sizeof(resultText));
            } else {
                hlMode = MODE_NONE;
                animCache.ptCount = 0; animCache.totalLen = 0.0f;
                snprintf(resultText, sizeof(resultText), "未找到连通路径！");
            }
            resultScrollY = 0.0f;
        }

        if (GuiButton((Rectangle){ c2x + halfW + 8.0f, cy, halfW, 30 }, "所有可行路径 (DFS)")) {
            demoAlgoActive = false;
            stepListScrollY = 0.0f;
            if (startIdx == endIdx) {
                hlMode = MODE_NONE; feasibleCount = 0;
                animCache.ptCount = 0; animCache.totalLen = 0.0f;
                snprintf(resultText, sizeof(resultText), "起点与终点相同，请先选择不同的起终点。");
            } else {
                feasibleCount = FindAllFeasiblePaths(&G, startIdx, endIdx, feasiblePaths);
                if (feasibleCount > 0) {
                    feasibleIdx = 0;
                    hlMode = MODE_FEASIBLE;
                    activePath = feasiblePaths[0];
                    BuildPathAnimCache(&G, &activePath, &animCache);
                    FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                } else {
                    hlMode = MODE_NONE;
                    animCache.ptCount = 0; animCache.totalLen = 0.0f;
                    snprintf(resultText, sizeof(resultText), "未找到可行路径！");
                }
            }
            resultScrollY = 0.0f;
        }
        cy += 34.0f;

        if (GuiButton((Rectangle){ c2x, cy, halfW, 30 }, "推荐游览路线")) {
            demoAlgoActive = false;
            feasibleCount = 0;
            stepListScrollY = 0.0f;
            if (hlMode == MODE_TOUR) {
                hlMode = MODE_NONE;
                hoveredStepIdx = -1;
                animCache.ptCount = 0;
                animCache.totalLen = 0.0f;
                camTargetPos = (Vector2){ MAP_WORLD_W * 0.5f, MAP_WORLD_H * 0.5f };
                camTargetZoom = GetMinCoverZoom(canvasW, (float)winH);
                camera.offset = (Vector2){ canvasW * 0.5f, (float)winH * 0.5f };
                camAnimating = true;
                snprintf(resultText, sizeof(resultText), "已取消推荐游览路线显示。");
            } else {
                PlanTourRoute(&G, startIdx, &activePath);
                hlMode = MODE_TOUR;
                BuildPathAnimCache(&G, &activePath, &animCache);
                FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
            }
            resultScrollY = 0.0f;
        }

        if (GuiButton((Rectangle){ c2x + halfW + 8.0f, cy, halfW, 30 }, "清除高亮")) {
            demoAlgoActive = false;
            hlMode = MODE_NONE;
            feasibleCount = 0;
            selectedVertex = -1;
            hoveredStepIdx = -1;
            animCache.ptCount = 0; animCache.totalLen = 0.0f;
            snprintf(resultText, sizeof(resultText), "已清除画布路径高亮。");
            resultScrollY = 0.0f;
        }
        cy += 34.0f;

        if (GuiButton((Rectangle){ c2x, cy, halfW, 30 }, "全部景点介绍")) {
            allVexScrollY = 0.0f;
            showAllVexModal = true;
        }

        if (GuiButton((Rectangle){ c2x + halfW + 8.0f, cy, halfW, 30 }, "查看邻接矩阵")) {
            matrixScroll = (Vector2){ 0.0f, 0.0f };
            showMatrixModal = true;
        }
        cy += 36.0f;

        if (showDfsBar) {
            float btnW = 70.0f;
            if (GuiButton((Rectangle){ c2x, cy, btnW, 28 }, "上一条")) {
                feasibleIdx = (feasibleIdx - 1 + feasibleCount) % feasibleCount;
                activePath = feasiblePaths[feasibleIdx];
                BuildPathAnimCache(&G, &activePath, &animCache);
                FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                stepListScrollY = 0.0f;
            }
            char pageStr[48];
            snprintf(pageStr, sizeof(pageStr), "第 %d / %d 条", feasibleIdx + 1, feasibleCount);
            Vector2 ps = MeasureTextEx(font, pageStr, 15.0f, 1.0f);
            DrawTextEx(font, pageStr, (Vector2){ c2x + btnW + (c2w - 2 * btnW - ps.x) * 0.5f, cy + 6 },
                       15.0f, 1.0f, (Color){ 245, 158, 11, 255 });
            if (GuiButton((Rectangle){ c2x + c2w - btnW, cy, btnW, 28 }, "下一条")) {
                feasibleIdx = (feasibleIdx + 1) % feasibleCount;
                activePath = feasiblePaths[feasibleIdx];
                BuildPathAnimCache(&G, &activePath, &animCache);
                FocusCameraOnPath(&G, &activePath, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                stepListScrollY = 0.0f;
            }
        }
        y += card2H + 8.0f;

        // ---------- 卡片 3：导航结果详情（摘要 + 可交互分段列表） ----------
        Rectangle card3 = { px, y, pw, (float)winH - y - 10.0f };
        DrawRectangleRounded(card3, 0.04f, 6, theme.panelBoxBg);
        DrawRectangleRoundedLines(card3, 0.04f, 6, 1.0f, theme.panelBorder);

        hoveredStepIdx = -1;
        if (!demoAlgoActive && hlMode != MODE_NONE && activePath.length >= 2) {
            int walkMins = (activePath.totalDist + 77) / 78;
            if (walkMins < 1) walkMins = 1;
            char sumLine1[96], sumLine2[96];
            snprintf(sumLine1, sizeof(sumLine1), "总距离: %d 米  |  预计步行约 %d 分钟", activePath.totalDist, walkMins);
            if (hlMode == MODE_FEASIBLE && feasibleCount > 0 && feasibleIdx > 0) {
                int diff = activePath.totalDist - feasiblePaths[0].totalDist;
                snprintf(sumLine2, sizeof(sumLine2), "第 %d/%d 条可行路径 (比最短路多走 +%dm)", feasibleIdx + 1, feasibleCount, diff);
            } else {
                snprintf(sumLine2, sizeof(sumLine2), "途经 %d 个景点 (悬停或点击下方路段可联动定位)", activePath.length);
            }
            DrawTextEx(font, sumLine1, (Vector2){ px + 10.0f, y + 8.0f }, 15, 1.0f, theme.accent);
            DrawTextEx(font, sumLine2, (Vector2){ px + 10.0f, y + 28.0f }, 13, 1.0f, theme.textMuted);

            Rectangle listBox = { px + 8.0f, y + 50.0f, pw - 24.0f, card3.height - 58.0f };
            float rowH = 26.0f;
            int stepCnt = activePath.length - 1;
            float totalListH = stepCnt * rowH;

            if (!anyModalOpen && !overSearchDropdown && CheckCollisionPointRec(mousePos, listBox)) {
                float wheel = GetMouseWheelMove();
                if (wheel != 0.0f) stepListScrollY -= wheel * 28.0f;
            }
            float maxStepScroll = fmaxf(0.0f, totalListH - listBox.height);
            if (stepListScrollY < 0.0f) stepListScrollY = 0.0f;
            if (stepListScrollY > maxStepScroll) stepListScrollY = maxStepScroll;

            BeginScissorMode((int)listBox.x, (int)listBox.y, (int)listBox.width, (int)listBox.height);
            for (int s = 0; s < stepCnt; s++) {
                float ry = listBox.y + s * rowH - stepListScrollY;
                if (ry + rowH < listBox.y || ry > listBox.y + listBox.height) continue;
                Rectangle rowRec = { listBox.x, ry, listBox.width, rowH - 2.0f };
                bool isHoverRow = !anyModalOpen && !overSearchDropdown &&
                                  CheckCollisionPointRec(mousePos, listBox) && CheckCollisionPointRec(mousePos, rowRec);
                if (isHoverRow) {
                    hoveredStepIdx = s;
                    DrawRectangleRounded(rowRec, 0.2f, 4, Fade(theme.accent, 0.22f));
                    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                        Vector2 pts[MAX_EDGE_PTS + 2];
                        int cnt = GetEdgeWorldPolyline(&G, activePath.nodes[s], activePath.nodes[s + 1], pts, MAX_EDGE_PTS + 2);
                        camTargetPos = GetPolylineMidpoint(pts, cnt);
                        camTargetZoom = fmaxf(camera.zoom, 1.35f);
                        camera.offset = (Vector2){ canvasW * 0.5f, winH * 0.5f };
                        camAnimating = true;
                    }
                } else if (s % 2 == 1) {
                    DrawRectangleRounded(rowRec, 0.2f, 4, Fade(theme.panelBg, 0.45f));
                }

                int u = activePath.nodes[s], v = activePath.nodes[s + 1];
                char stepStr[160];
                snprintf(stepStr, sizeof(stepStr), "%d. %s -> %s (%dm)",
                         s + 1, G.vex[u].name, G.vex[v].name, G.adj[u][v]);
                DrawTextEx(font, stepStr, (Vector2){ rowRec.x + 6.0f, rowRec.y + 4.0f },
                           14, 1.0f, isHoverRow ? theme.accent : theme.textPrimary);
            }
            EndScissorMode();
            // 细滚动条指示器
            if (maxStepScroll > 0.0f) {
                float sbX = listBox.x + listBox.width + 3.0f;
                float thumbH = fmaxf(24.0f, listBox.height * (listBox.height / totalListH));
                float thumbY = listBox.y + (stepListScrollY / maxStepScroll) * (listBox.height - thumbH);
                DrawRectangleRounded((Rectangle){ sbX, listBox.y, 4.0f, listBox.height }, 0.5f, 4, Fade(theme.panelBorder, 0.45f));
                DrawRectangleRounded((Rectangle){ sbX, thumbY, 4.0f, thumbH }, 0.5f, 4, theme.textMuted);
            }
        } else {
            DrawTextEx(font, "导航结果与景点详情：", (Vector2){ px + 10.0f, y + 8.0f }, 15, 1.0f, theme.textMuted);
            Rectangle resInner = { px + 10.0f, y + 30.0f, pw - 26.0f, card3.height - 38.0f };
            float resContentH = 0.0f;
            DrawTextWrappedUTF8(font, resultText, resInner, 15.0f, 1.0f, theme.textPrimary, resultScrollY, &resContentH);
            if (!anyModalOpen && !overSearchDropdown && CheckCollisionPointRec(mousePos, card3)) {
                float wheel = GetMouseWheelMove();
                if (wheel != 0.0f) resultScrollY -= wheel * 30.0f;
            }
            float maxResScroll = fmaxf(0.0f, resContentH - resInner.height);
            if (resultScrollY < 0.0f) resultScrollY = 0.0f;
            if (resultScrollY > maxResScroll) resultScrollY = maxResScroll;
            if (maxResScroll > 0.0f) {
                float sbX = resInner.x + resInner.width + 4.0f;
                float thumbH = fmaxf(24.0f, resInner.height * (resInner.height / resContentH));
                float thumbY = resInner.y + (resultScrollY / maxResScroll) * (resInner.height - thumbH);
                DrawRectangleRounded((Rectangle){ sbX, resInner.y, 4.0f, resInner.height }, 0.5f, 4, Fade(theme.panelBorder, 0.45f));
                DrawRectangleRounded((Rectangle){ sbX, thumbY, 4.0f, thumbH }, 0.5f, 4, theme.textMuted);
            }
        }

        if (overSearchDropdown || anyModalOpen) GuiUnlock();

        // 搜索实时联想下拉列表浮层（渲染在右侧面板最顶层）
        if (showSearchDropdown) {
            DrawRectangleRounded(dropRect, 0.06f, 6, theme.panelBg);
            DrawRectangleRoundedLines(dropRect, 0.06f, 6, 1.5f, theme.accent);
            for (int m = 0; m < searchMatchCount; m++) {
                int vid = searchMatches[m];
                Rectangle itemRec = { dropRect.x + 4.0f, dropRect.y + 4.0f + m * 30.0f, dropRect.width - 8.0f, 28.0f };
                bool hoverItem = CheckCollisionPointRec(mousePos, itemRec);
                if (hoverItem) {
                    DrawRectangleRounded(itemRec, 0.2f, 4, Fade(theme.accent, 0.22f));
                    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                        demoAlgoActive = false;
                        hlMode = MODE_NONE;
                        selectedVertex = vid;
                        snprintf(searchInput, sizeof(searchInput), "%s", G.vex[vid].name);
                        char idStr[16];
                        snprintf(idStr, sizeof(idStr), "%d", vid);
                        QueryVertexInfo(&G, idStr, resultText, sizeof(resultText));
                        FocusCameraOnVertex(&G, vid, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                        resultScrollY = 0.0f;
                        searchBoxEdit = false;
                    }
                }
                Color catCol = GetSpotCategoryColor(G.vex[vid].name, isDarkTheme);
                DrawCircleV((Vector2){ itemRec.x + 10.0f, itemRec.y + 14.0f }, 4.5f, catCol);
                char itemLbl[96];
                snprintf(itemLbl, sizeof(itemLbl), "[%d] %s", vid, G.vex[vid].name);
                BeginScissorMode((int)itemRec.x + 18, (int)itemRec.y, (int)itemRec.width - 22, (int)itemRec.height);
                DrawTextEx(font, itemLbl, (Vector2){ itemRec.x + 20.0f, itemRec.y + 6.0f },
                           14.5f, 1.0f, hoverItem ? theme.accent : theme.textPrimary);
                EndScissorMode();
            }
        }

        // ==================== 模态弹窗渲染 ====================
        if (showAllVexModal) {
            int picked = DrawAllVerticesModal(&G, font, winW, winH, &theme, isDarkTheme, &showAllVexModal, &allVexScrollY);
            if (picked >= 0 && picked < G.vexCount) {
                demoAlgoActive = false;
                hlMode = MODE_NONE;
                selectedVertex = picked;
                char idStr[16];
                snprintf(idStr, sizeof(idStr), "%d", picked);
                QueryVertexInfo(&G, idStr, resultText, sizeof(resultText));
                FocusCameraOnVertex(&G, picked, &camera, canvasW, (float)winH, &camTargetPos, &camTargetZoom, &camAnimating);
                resultScrollY = 0.0f;
            }
        }
        if (showMatrixModal) {
            DrawAdjMatrixModal(&G, font, winW, winH, &theme, isDarkTheme, &showMatrixModal, &matrixScroll);
        }

        if (pendingScreenshot) {
            TakeScreenshot(shotFilename);
            pendingScreenshot = false;
            snprintf(toastMsg, sizeof(toastMsg), "已保存截图: %s", shotFilename);
            toastTimer = 2.5f;
        }

        EndDrawing();
    }

    // 资源释放
    if (hasBgVec) UnloadTexture(bgVecTex);
    if (hasBgSat) UnloadTexture(bgSatTex);
    if (font.texture.id != GetFontDefault().texture.id) UnloadFont(font);
    CloseWindow();
    return 0;
}
