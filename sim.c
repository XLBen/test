#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>

/*
 * Group-based simulation
 * 同一tick生成的幻象状态完全一致，合并为一组(count个)
 *
 * 关键：每个组有自己的 cd，但所有组共享同一个 crit 减 cd 量
 * 幻象技能初始 cd = BASE_CD（满冷却）
 */

#define TICK        0.13
#define BASE_CD     20.0
#define DURATION    7.5
#define EXTRA_HITS  15
#define CRIT_RATE   0.55
#define CRIT_MULT   1.90
#define CLONE_MULT  1.50
#define BASE_ATK    1000.0

typedef struct {
    double cd;
    double duration;
    int extra_hits;
    long long count;
    int can_cast;    // 是否能放技能（模式切换用）
} Group;

static Group *groups = NULL;
static int g_cap = 0, g_cnt = 0;

static void ensure(int n) {
    if (n <= g_cap) return;
    int nc = g_cap ? g_cap : 64;
    while (nc < n) nc *= 2;
    groups = realloc(groups, nc * sizeof(Group));
    if (!groups) { exit(1); }
    g_cap = nc;
}

static void add_group(long long cnt, int can_cast) {
    ensure(g_cnt + 1);
    groups[g_cnt].cd = BASE_CD;  // 初始满CD
    groups[g_cnt].duration = DURATION;
    groups[g_cnt].extra_hits = EXTRA_HITS;
    groups[g_cnt].count = cnt;
    groups[g_cnt].can_cast = can_cast;
    g_cnt++;
}

// 正态近似二项分布
static long long binom(long long n, double p) {
    if (n <= 0) return 0;
    if (n == 1) return ((double)rand() / RAND_MAX < p) ? 1 : 0;
    if (n > 100) {
        double mu = (double)n * p;
        double sig = sqrt(mu * (1.0 - p));
        double u1 = ((double)rand() + 1.0) / ((double)RAND_MAX + 2.0);
        double u2 = ((double)rand() + 1.0) / ((double)RAND_MAX + 2.0);
        double z = sqrt(-2.0 * log(u1)) * cos(2.0 * M_PI * u2);
        long long r = (long long)round(mu + sig * z);
        return r < 0 ? 0 : (r > n ? n : r);
    }
    long long h = 0;
    for (long long i = 0; i < n; i++)
        if ((double)rand() / RAND_MAX < p) h++;
    return h;
}

static void simulate(double max_time, int clones_can_cast, const char *label) {
    // 重置
    g_cnt = 0;
    add_group(1, 1);  // 本体，group 0
    groups[0].cd = 0.0; // 本体技能一开始就就绪（第一次立刻可放）
    // 如果你想本体也从满CD开始，改为 BASE_CD

    double total_damage = 0.0;
    double total_time = 0.0;

    while (total_time < max_time) {
        // 统计总实体数
        long long total_ent = 0;
        for (int i = 0; i < g_cnt; i++)
            total_ent += groups[i].count;

        // ---- 攻击 & 暴击 ----
        // 本体 (group 0, count=1)
        int body_crit = binom(1, CRIT_RATE);
        long long clone_cnt = total_ent - 1;
        long long clone_crits = binom(clone_cnt, CRIT_RATE);
        long long total_crits = body_crit + clone_crits;

        // ---- 伤害 ----
        // 本体: 1000 或 1900
        total_damage += body_crit ? (BASE_ATK * CRIT_MULT) : BASE_ATK;
        // 幻象: 1500 或 2850
        double clone_atk = BASE_ATK * CLONE_MULT;
        double clone_crit_dmg = clone_atk * CRIT_MULT;
        total_damage += (double)clone_crits * clone_crit_dmg
                      + (double)(clone_cnt - clone_crits) * clone_atk;

        // ---- CD减少 & 技能释放 ----
        double cd_red = TICK + (double)total_crits; // 时间流逝 + 暴击减CD
        long long new_spawns = 0;

        for (int i = 0; i < g_cnt; i++) {
            // 只有能放技能的才减CD和释放
            if (i == 0 || groups[i].can_cast) {
                groups[i].cd -= cd_red;

                if (groups[i].cd <= 0.0) {
                    // 可能一次减过多，计算释放次数
                    long long casts = (long long)((-groups[i].cd) / BASE_CD) + 1;
                    new_spawns += groups[i].count * casts;
                    groups[i].cd += casts * BASE_CD;
                    if (groups[i].cd < 0.0) groups[i].cd = 0.0;
                }
            }

            // 幻象存活更新（跳过本体 group 0）
            if (i > 0) {
                if (groups[i].duration > 0.0) {
                    groups[i].duration -= TICK;
                } else if (groups[i].extra_hits > 0) {
                    groups[i].extra_hits--;
                } else {
                    groups[i].count = 0;
                }
            }
        }

        // 新幻象
        if (new_spawns > 0) {
            add_group(new_spawns, clones_can_cast);
        }

        // 压缩死亡组
        int w = 1;
        for (int r = 1; r < g_cnt; r++) {
            if (groups[r].count > 0) {
                if (w != r) groups[w] = groups[r];
                w++;
            }
        }
        g_cnt = w;

        total_time += TICK;

        // 安全阀
        long long ent = 0;
        for (int i = 0; i < g_cnt; i++) ent += groups[i].count;
        if (ent > (long long)1e18) {
            printf("  [%.2fs] Overflow at %lld entities. Stop.\n", total_time, ent);
            break;
        }
    }

    long long final_ent = 0;
    for (int i = 0; i < g_cnt; i++) final_ent += groups[i].count;

    printf("=== %s ===\n", label);
    printf("Time: %.2f sec | Entities: %lld | Groups: %d\n",
           total_time, final_ent, g_cnt);
    printf("Total Damage: %.0f\n", total_damage);
    printf("Average DPS:  %.0f\n", total_damage / total_time);
    printf("\n");
}

int main(void) {
    srand((unsigned int)time(NULL));

    // 场景1: 幻象不能放技能
    simulate(40.0,  0, "40s  (clones cannot cast)");
    simulate(80.0,  0, "80s  (clones cannot cast)");
    simulate(160.0, 0, "160s (clones cannot cast)");

    // 场景2: 幻象也能放技能（指数增长）
    simulate(100.0, 1, "100s (clones CAN cast)");

    free(groups);
    return 0;
}