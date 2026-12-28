#include "raylib.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <map>
#include <random>
#include <string>
#include <vector>

struct Item { const char* name; int mult; int weight; Color color; };
// Fair draw: weight = 450 / multiplier, so every item returns the same 450/463 (97.2%).
static const Item items[8] = {
    {"HOTDOG",10,45,{235,130,50,255}}, {"KEBAB",15,30,{190,80,40,255}},
    {"CHICKEN",25,18,{225,150,110,255}}, {"STEAK",45,10,{220,70,90,255}},
    {"TOMATO",5,90,{230,45,45,255}}, {"CORN",5,90,{240,190,20,255}},
    {"LETTUCE",5,90,{60,170,70,255}}, {"CARROT",5,90,{245,110,20,255}}};
static const int chips[5] = {10000,50000,100000,500000,1000000};
static const char* chipText[5] = {"10K","50K","100K","500K","1M"};
static const Color GOLDC = {245,200,90,255}, NAVY = {12,30,70,255};

static std::random_device rd;
static int draw() {
    std::discrete_distribution<int> d({45,30,18,10,90,90,90,90});
    return d(rd);
}
static std::string money(long long v) {
    if (v >= 1000000) return TextFormat("%.2fM", v / 1e6);
    if (v >= 1000) return TextFormat("%.1fK", v / 1e3);
    return TextFormat("%lld", v);
}
static void center(const std::string& s, float x, float y, int size, Color c) {
    int w = MeasureText(s.c_str(), size);
    DrawText(s.c_str(), x - w / 2 + 2, y - size / 2 + 2, size, Fade(BLACK, .45f));
    DrawText(s.c_str(), x - w / 2, y - size / 2, size, c);
}
static void panel(Rectangle r, Color c) {
    DrawRectangleRounded({r.x, r.y + 6, r.width, r.height}, .3f, 8, Fade(BLACK, .4f));
    DrawRectangleRounded(r, .3f, 8, GOLDC);
    DrawRectangleRounded({r.x + 3, r.y + 3, r.width - 6, r.height - 6}, .3f, 8, c);
}
static void orb(Vector2 p, float r, Color c, bool lit) {
    DrawCircle(p.x + 4, p.y + 8, r + 5, Fade(BLACK, .4f));
    DrawCircleV(p, r + 6, lit ? WHITE : GOLDC);
    DrawCircleGradient(p.x, p.y, r, lit ? WHITE : ColorBrightness(c, .45f), ColorBrightness(c, -.35f));
    DrawEllipse(p.x - r * .2f, p.y - r * .55f, r * .45f, r * .2f, Fade(WHITE, .5f));
}

int main() {
    SetConfigFlags(FLAG_FULLSCREEN_MODE | FLAG_MSAA_4X_HINT);
    InitWindow(0, 0, "Greedy Wheel");
    SetTargetFPS(60);
    Texture2D logo = LoadTexture("logo.png");

    long long balance = 100000;
    char* saved = LoadFileText("balance.txt");
    if (saved) { balance = TextToInteger(saved); UnloadFileText(saved); }
    auto save = [&] {
        std::string s = std::to_string(std::min(balance, 2000000000LL));
        SaveFileText("balance.txt", (char*)s.c_str());
    };

    long long mine[8] = {0}, last[8] = {0}, others[8] = {0};
    long long round = -1, profit = 0, earned = 0, spent = 0;
    int chip = 0, result = 0, settledResult = -1;
    bool settled = false, showRank = false;
    std::vector<int> history;
    for (int i = 0; i < 9; i++) history.push_back(draw());
    std::vector<std::pair<long long, std::string>> winners;
    std::map<std::string, long long> ranking;
    const char* bots[5] = {"Bot Ali", "Bot Sara", "Bot Ravi", "Bot Noor", "Bot Zed"};
    int botPick[5]; long long botBet[5];

    while (!WindowShouldClose()) {
        // Rounds follow the clock: 20s betting, 5s spin, 5s result.
        long long now = time(nullptr);
        long long id = now / 30;
        int t = now % 30;
        if (id != round) {
            if (round >= 0 && !settled) for (int i = 0; i < 8; i++) balance += mine[i];  // refund if app slept
            round = id; settled = false; result = draw(); winners.clear();
            for (int i = 0; i < 8; i++) { mine[i] = 0; others[i] = 0; }
            for (int b = 0; b < 5; b++) {
                botPick[b] = draw(); botBet[b] = chips[GetRandomValue(0, 2)];
                others[botPick[b]] += botBet[b];
            }
            if (balance < chips[0]) balance = 100000;  // free coins
            save();
        }
        if (t >= 25 && !settled) {
            settled = true; earned = 0; spent = 0;
            for (int i = 0; i < 8; i++) spent += mine[i];
            earned = mine[result] * items[result].mult;
            balance += earned; profit += earned - spent; save();
            if (earned > 0) winners.push_back({earned, "YOU"});
            for (int b = 0; b < 5; b++)
                if (botPick[b] == result) winners.push_back({botBet[b] * items[result].mult, bots[b]});
            std::sort(winners.rbegin(), winners.rend());
            for (auto& w : winners) ranking[w.second] += w.first;
            history.insert(history.begin(), result); history.resize(9);
        }

        float sw = GetScreenWidth(), sh = GetScreenHeight();
        float z = std::min(sw / 720.f, sh / 1280.f);
        Camera2D cam = {{(sw - 720 * z) / 2, (sh - 1280 * z) / 2}, {0, 0}, 0, z};
        Vector2 m = GetScreenToWorld2D(GetMousePosition(), cam);
        bool tap = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        auto hit = [&](Rectangle r) { return tap && CheckCollisionPointRec(m, r); };

        BeginDrawing();
        ClearBackground(NAVY);
        DrawRectangleGradientV(0, 0, sw, sh, {25,65,135,255}, {6,12,35,255});
        BeginMode2D(cam);
        float clock = GetTime();
        if (clock < 2.5f) {
            DrawTexturePro(logo, {0,0,(float)logo.width,(float)logo.height}, {0,240,720,720}, {0,0}, 0, WHITE);
            DrawRectangleRounded({110,1040,500,26}, 1, 8, BLACK);
            DrawRectangleRounded({110,1040,500 * clock / 2.5f,26}, 1, 8, SKYBLUE);
            EndMode2D(); EndDrawing(); continue;
        }
        for (int i = 0; i < 24; i++) {
            float a = i * 15 + clock * 4;
            DrawCircleSector({360,500}, 700, a, a + 6, 4, Fade(SKYBLUE, .05f));
        }
        center("GREEDY WHEEL", 360, 55, 58, GOLDC);
        center(TextFormat("Round %lld", id % 10000), 130, 120, 28, WHITE);
        Rectangle trophy = {540,95,150,55};
        panel(trophy, NAVY); center("RANK", 615, 122, 28, GOLDC);

        Vector2 hub = {360,500};
        DrawLineEx(hub, {230,830}, 22, GOLDC); DrawLineEx(hub, {490,830}, 22, GOLDC);
        DrawRing(hub, 262, 274, 0, 360, 64, GOLDC);
        int spin = (int)((t - 20 + fmodf(clock, 1)) * 10);
        if (t >= 20 && t < 25) {  // slows down and stops on the result
            float e = std::min(1.f, (t - 20 + (float)fmod(GetTime(), 1.0)) / 4.5f);
            spin = (int)((1 - (1 - e) * (1 - e)) * (32 + result));
        }
        for (int i = 0; i < 8; i++) {
            float a = (i * 45 - 90) * DEG2RAD;
            Vector2 p = {hub.x + 268 * cosf(a), hub.y + 268 * sinf(a)};
            DrawLineEx(hub, p, 10, SKYBLUE);
            bool lit = (t >= 20 && t < 25 && spin % 8 == i) || (t >= 25 && result == i);
            orb(p, 72, items[i].color, lit);
            if (t >= 20 && !lit) DrawCircleV(p, 72, Fade(BLACK, .55f));
            if (t < 20 && (int)(clock * 3) % 8 == i) DrawRing(p, 80, 88, 0, 360, 40, WHITE);
            Color ink = lit ? NAVY : WHITE;
            center(items[i].name, p.x, p.y - 30, 20, ink);
            center(TextFormat("%dX", items[i].mult), p.x, p.y, 34, ink);
            center(TextFormat("%.1f%%", items[i].weight * 100.f / 463), p.x, p.y + 28, 18, ink);
            center("T " + money(others[i] + mine[i]), p.x, p.y + 50, 18, ink);
            if (mine[i]) center("You " + money(mine[i]), p.x, p.y - 56, 20, YELLOW);
            if (t < 20 && !showRank && tap && CheckCollisionPointCircle(m, p, 80) && balance >= chips[chip]) {
                mine[i] += chips[chip]; balance -= chips[chip]; save();
            }
        }
        orb(hub, 92, {220,60,70,255}, false);
        center(t < 20 ? TextFormat("%ds", 20 - t) : t < 25 ? TextFormat("%d", 25 - t) : "WIN", 360, 488, 56, WHITE);
        center(t < 20 ? "Select Time" : t < 25 ? "Spinning" : items[result].name, 360, 535, 22, WHITE);

        for (int i = 0; i < 5; i++) {
            Rectangle r = {20 + i * 138.f, 865, 126, 70};
            panel(r, i == chip ? Color{200,40,60,255} : NAVY);
            center(chipText[i], r.x + 63, r.y + 35, 30, GOLDC);
            if (hit(r) && !showRank) chip = i;
        }
        panel({20,960,260,90}, NAVY); center("Balance", 150, 985, 24, WHITE); center(money(balance), 150, 1022, 32, GOLDC);
        panel({295,960,260,90}, NAVY); center("Profit", 425, 985, 24, WHITE);
        center((profit < 0 ? "-" : "") + money(std::llabs(profit)), 425, 1022, 32, GOLDC);
        Rectangle rep = {570,960,130,90};
        panel(rep, {40,130,90,255}); center("Repeat", 635, 1005, 28, WHITE);
        long long need = 0, placed = 0;
        for (int i = 0; i < 8; i++) { need += last[i]; placed += mine[i]; }
        if (hit(rep) && !showRank && t < 20 && !placed && need && balance >= need) {
            for (int i = 0; i < 8; i++) mine[i] = last[i];
            balance -= need; save();
        }
        if (t >= 20) { long long s = 0; for (auto v : mine) s += v; if (s) std::copy(mine, mine + 8, last); }

        center("RESULTS", 360, 1085, 26, WHITE);
        for (int i = 0; i < 9; i++) {
            Vector2 p = {48 + i * 78.f, 1140};
            orb(p, 29, items[history[i]].color, false);
            center(std::string(items[history[i]].name).substr(0, 3), p.x, p.y, 18, WHITE);
        }
        center("Free play coins - no cash value", 360, 1230, 22, LIGHTGRAY);

        if (t >= 25 && settled && !showRank) {
            panel({30,660,660,560}, {40,140,210,255});
            orb({360,725}, 45, items[result].color, false);
            center(TextFormat("Round %lld: %s  %dX", id % 10000, items[result].name, items[result].mult), 360, 800, 32, WHITE);
            center("Your bet: " + money(spent), 360, 855, 32, WHITE);
            center("Your earnings: " + money(earned), 360, 900, 32, GOLDC);
            long long total = 0; for (int i = 0; i < 8; i++) total += others[i] + mine[i];
            center("Total bets: " + money(total), 360, 945, 28, WHITE);
            for (size_t i = 0; i < winners.size() && i < 3; i++) {
                float x = 360 + ((int)i - ((int)std::min(winners.size(), (size_t)3) - 1) / 2.f) * 200;
                orb({x,1050}, 40, GOLDC, false);
                center(TextFormat("%d", (int)i + 1), x, 1050, 34, NAVY);
                center(winners[i].second, x, 1120, 26, WHITE);
                center(money(winners[i].first), x, 1155, 26, GOLDC);
            }
        }
        if (showRank) {
            panel({40,220,640,800}, {10,110,200,255});
            center("Session Revenue Rank", 360, 270, 36, WHITE);
            std::vector<std::pair<long long, std::string>> list;
            for (auto& kv : ranking) list.push_back({kv.second, kv.first});
            std::sort(list.rbegin(), list.rend());
            for (size_t i = 0; i < list.size() && i < 6; i++)
                center(TextFormat("%d.  %s   %s", (int)i + 1, list[i].second.c_str(), money(list[i].first).c_str()), 360, 360 + i * 90, 32, WHITE);
            center("Tap to close", 360, 970, 26, GOLDC);
            if (tap) showRank = false;
        } else if (hit(trophy)) showRank = true;
        EndMode2D();
        EndDrawing();
    }
    UnloadTexture(logo);
    CloseWindow();
    return 0;
}
