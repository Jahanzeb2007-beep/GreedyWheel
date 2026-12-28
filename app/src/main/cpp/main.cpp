#include "raylib.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "rlgl.h"
#include <atomic>
#include <thread>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <arpa/inet.h>
#include <android_native_app_glue.h>
extern "C" struct android_app* GetAndroidApp(void);

static const char* NAME[10] = {"Hotdog","Kebab","Chicken","Steak","Tomato","Corn","Lettuce","Carrot","Salad","Pizza"};
static const float PAY[10] = {10,15,25,45,5,5,5,5,1.25f,4.37f};
static const Vector2 POS[8] = {{724,615},{1047,745},{1176,1055},{1047,1378},{724,1500},{404,1378},{273,1055},{404,745}};
static const int CHIP[5] = {10000,50000,100000,500000,1000000};
static const Color GOLDC = {250,215,135,255};
static Font font; static Texture2D ruby, icon[10];
static std::random_device rd;
static std::atomic<int> ping{-1};

// Daily chances: published on the rules screen, the same for every player.
static void odds(long long day, double w[8]) {
    const double base[8] = {45,30,18,10,90,90,90,90};
    std::mt19937 g((unsigned)day);
    for (int i = 0; i < 8; i++) w[i] = base[i] * (0.975 + (g() % 26) / 1000.0);
}
static int draw(long long day) {
    double w[8]; odds(day, w);
    return std::discrete_distribution<int>(w, w + 8)(rd);
}
static void pinger() {
    for (;;) {
        int fd = socket(AF_INET, SOCK_STREAM, 0), ms = -1;
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(443); inet_pton(AF_INET, "1.1.1.1", &a.sin_addr);
        fcntl(fd, F_SETFL, O_NONBLOCK);
        timespec s, e; clock_gettime(CLOCK_MONOTONIC, &s);
        connect(fd, (sockaddr*)&a, sizeof a);
        pollfd p{fd, POLLOUT, 0}; int err = 1; socklen_t n = sizeof err;
        if (poll(&p, 1, 2000) == 1 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &n) == 0 && !err) {
            clock_gettime(CLOCK_MONOTONIC, &e);
            ms = (e.tv_sec - s.tv_sec) * 1000 + (e.tv_nsec - s.tv_nsec) / 1000000;
        }
        close(fd); ping = ms; sleep(3);
    }
}
static void vibrate() {
    android_app* app = GetAndroidApp();
    JavaVM* vm = app->activity->vm; JNIEnv* env;
    vm->AttachCurrentThread(&env, nullptr);
    jclass ctx = env->FindClass("android/content/Context");
    jstring name = env->NewStringUTF("vibrator");
    jobject v = env->CallObjectMethod(app->activity->clazz, env->GetMethodID(ctx, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;"), name);
    if (v) { jclass c = env->GetObjectClass(v); env->CallVoidMethod(v, env->GetMethodID(c, "vibrate", "(J)V"), (jlong)40); env->DeleteLocalRef(c); env->DeleteLocalRef(v); }
    env->DeleteLocalRef(name); env->DeleteLocalRef(ctx);
    vm->DetachCurrentThread();
}
static Sound tone(float hz, float secs, float vol) {
    int n = 22050 * secs;
    std::vector<short> d(n);
    for (int i = 0; i < n; i++) d[i] = 32000 * vol * sinf(2 * PI * hz * i / 22050) * (1 - (float)i / n);
    Wave w = {(unsigned)n, 22050, 16, 1, d.data()};
    return LoadSoundFromWave(w);
}
static std::string money(long long v) {
    if (v >= 1000000) return TextFormat("%.2fM", v / 1e6);
    if (v >= 1000) return TextFormat("%.0fK", v / 1e3);
    return TextFormat("%lld", v);
}
static void text(const std::string& s, float x, float y, float size, Color c = GOLDC) {
    Vector2 m = MeasureTextEx(font, s.c_str(), size, 0);
    DrawTextEx(font, s.c_str(), {x - m.x / 2 + 3, y - m.y / 2 + 3}, size, 0, Fade(BLACK, .5f));
    DrawTextEx(font, s.c_str(), {x - m.x / 2, y - m.y / 2}, size, 0, c);
}
static void pic(Texture2D t, float x, float y, float size) {
    DrawTexturePro(t, {0,0,(float)t.width,(float)t.height}, {x - size / 2, y - size / 2, size, size}, {0,0}, 0, WHITE);
}
static void amount(const std::string& s, float x, float y, float size) {
    float w = MeasureTextEx(font, s.c_str(), size, 0).x;
    pic(ruby, x - w / 2 - size * .4f, y, size); text(s, x + size * .3f, y, size);
}
static void avatar(float x, float y, float r, Color c) {
    DrawCircle(x, y, r + 6, GOLDC); DrawCircle(x, y, r, c);
    DrawCircle(x, y - r * .22f, r * .34f, RAYWHITE);
    DrawCircleSector({x, y + r * .75f}, r * .55f, 180, 360, 24, RAYWHITE);
}

int main() {
    SetConfigFlags(FLAG_FULLSCREEN_MODE | FLAG_MSAA_4X_HINT);
    InitWindow(0, 0, "Greedy Wheel");
    SetTargetFPS(60);
    InitAudioDevice();
    auto tex = [](const char* f) { Texture2D t = LoadTexture(f); SetTextureFilter(t, TEXTURE_FILTER_BILINEAR); return t; };
    Texture2D logo = tex("logo.png"), bg = tex("main.png"), winBg = tex("win.png"), setBg = tex("set.png");
    ruby = tex("ruby.png");
    for (int i = 0; i < 10; i++) icon[i] = tex(TextFormat("i%d.png", i));
    font = LoadFontEx("font.ttf", 80, nullptr, 0); SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
    Sound click = tone(880, .08f, .5f), winSound = tone(1320, .5f, .6f), tune[4] = {tone(262,.45f,.12f), tone(330,.45f,.12f), tone(392,.45f,.12f), tone(330,.45f,.12f)};
    std::thread(pinger).detach();

    long long balance = 1000000, profit = 0, profitDay = 0;
    int sfx = 1, music = 1, vib = 1;
    if (char* f = LoadFileText("save2.txt")) {
        sscanf(f, "%lld %lld %lld %d %d %d", &balance, &profit, &profitDay, &sfx, &music, &vib);
        UnloadFileText(f);
    }
    auto save = [&] {
        std::string s = TextFormat("%lld %lld %lld %d %d %d", balance, profit, profitDay, sfx, music, vib);
        SaveFileText("save2.txt", (char*)s.c_str());
    };

    long long mine[10] = {0}, last[10] = {0}, others[8] = {0}, round = -1, earned = 0, spent = 0, bigWin = 0;
    int chip = 0, result = 0, panel = 0, botPick[5], beat = 0; long long botBet[5];
    bool settled = false, closed = false, again = false;
    std::string bigName;
    std::vector<int> history;
    std::vector<std::pair<long long, std::string>> winners;
    std::vector<std::string> report;
    std::map<std::string, long long> ranking;
    for (int i = 0; i < 8; i++) history.push_back(draw(time(nullptr) / 86400));

    auto repeat = [&] {
        long long need = 0, placed = 0;
        for (int i = 0; i < 10; i++) { need += last[i]; placed += mine[i]; }
        if (!placed && need && balance >= need) { for (int i = 0; i < 10; i++) mine[i] = last[i]; balance -= need; save(); }
    };

    while (!WindowShouldClose()) {
        long long now = time(nullptr), id = now / 30, day = now / 86400;
        int t = now % 30;
        if (day != profitDay) { profitDay = day; profit = 0; }
        if (id != round) {
            if (round >= 0 && !settled) for (int i = 0; i < 10; i++) balance += mine[i];
            round = id; settled = closed = false; result = draw(day);
            for (int i = 0; i < 10; i++) mine[i] = 0;
            for (int i = 0; i < 8; i++) others[i] = 0;
            for (int b = 0; b < 5; b++) { botPick[b] = draw(day); botBet[b] = CHIP[GetRandomValue(0, 2)]; others[botPick[b]] += botBet[b]; }
            if (balance < CHIP[0]) balance = 1000000;
            if (again) { again = false; repeat(); }
            if (panel == 1) panel = 0;
            save();
        }
        int group = result < 4 ? 9 : 8;
        if (t >= 25 && !settled) {
            settled = true; earned = spent = 0; winners.clear();
            for (int i = 0; i < 10; i++) spent += mine[i];
            earned = mine[result] * (long long)PAY[result] + (long long)llround(mine[group] * (double)PAY[group]);
            balance += earned; profit += earned - spent;
            if (spent) { std::copy(mine, mine + 10, last); report.insert(report.begin(), TextFormat("Round %lld: bet %lld, won %lld", id % 10000, spent, earned)); if (report.size() > 12) report.pop_back(); }
            if (earned) winners.push_back({earned, "Player"});
            for (int b = 0; b < 5; b++) if (botPick[b] == result) winners.push_back({botBet[b] * (long long)PAY[result], TextFormat("Bot %d", b + 1)});
            std::sort(winners.rbegin(), winners.rend());
            for (auto& w : winners) ranking[w.second] += w.first;
            if (!winners.empty()) { bigWin = winners[0].first; bigName = winners[0].second; }
            history.insert(history.begin(), result); history.resize(8);
            if (sfx && earned) PlaySound(winSound);
            if (vib && earned) vibrate();
            if (panel == 0) panel = 1;
            save();
        }
        if (music && GetTime() * 2 > beat) { beat = GetTime() * 2 + 1; PlaySound(tune[beat % 4]); }

        float sw = GetScreenWidth(), sh = GetScreenHeight();
        // stretch to fill the whole screen
        Camera2D cam = {{0,0},{0,0},0,1};
        float kx = sw / 1449.f, ky = sh / 2576.f;
        Vector2 m = {GetMousePosition().x / kx, GetMousePosition().y / ky};
        bool tap = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        auto hit = [&](float x, float y, float w, float h) {
            bool h_ = tap && CheckCollisionPointRec(m, {x - w / 2, y - h / 2, w, h});
            if (h_) { tap = false; if (sfx) PlaySound(click); if (vib) vibrate(); }
            return h_;
        };
        BeginDrawing();
        ClearBackground(BLACK);
        BeginMode2D(cam);
        rlPushMatrix(); rlScalef(kx, ky, 1);
        if (GetTime() < 2.5) {
            DrawRectangle(0, 0, 1449, 2576, {12,30,70,255});
            pic(logo, 724, 1100, 1449);
            DrawRectangleRounded({224,2100,1000 * (float)GetTime() / 2.5f,50}, 1, 8, SKYBLUE);
        } else if (panel == 2) {  // settings
            DrawTexture(setBg, 0, 0, WHITE);
            text(TextFormat("Round: %lld", id % 10000), 724, 122, 46);
            amount(TextFormat("%lld", balance), 965, 1658, 54);
            int* sw3[3] = {&sfx, &music, &vib};
            for (int i = 0; i < 3; i++) {
                float y = 972 + i * 144;
                if (!*sw3[i]) { DrawRectangleRounded({982,y - 36,172,72}, 1, 8, {70,80,110,255}); DrawCircle(1018, y, 29, RAYWHITE); text("OFF", 1100, y, 38, WHITE); }
                if (hit(1068, y, 180, 90)) { *sw3[i] ^= 1; save(); }
            }
            DrawRectangleRounded({360,1760,730,220}, .2f, 8, GOLDC);
            DrawRectangleRounded({368,1768,714,204}, .2f, 8, {16,45,95,255});
            text("$1", 724, 1825, 80, WHITE); amount("1,000,000 Ruby", 724, 1920, 62);
            if (hit(1008, 1402, 300, 80)) panel = 3;
            if (hit(1238, 700, 110, 110) || hit(485, 2115, 420, 120)) panel = 0;
        } else {
            DrawTexture(bg, 0, 0, WHITE);
            text(TextFormat("Round: %lld", id % 10000), 396, 410, 46);
            int ms = ping;
            text(ms < 0 ? "--" : TextFormat("%dms", ms), 1112, 410, 40, GREEN);
            long long total = 0, my = 0;
            for (int i = 0; i < 10; i++) my += mine[i];
            float e = std::max(0.f, std::min(1.f, (t - 20 + (float)fmod(GetTime(), 1.0)) / 4.6f));
            int spin = (int)((1 - (1 - e) * (1 - e)) * (32 + result));
            for (int i = 0; i < 8; i++) {
                Vector2 p = POS[i];
                bool lit = t >= 25 ? result == i : t >= 20 && spin % 8 == i;
                if (t >= 20 && !lit) DrawCircle(p.x, p.y, 108, Fade(BLACK, .55f));
                if (lit) DrawRing(p, 108, 124, 0, 360, 64, WHITE);
                if (t < 20 && (int)(GetTime() * 3) % 8 == i) DrawRing(p, 108, 118, 0, 360, 64, SKYBLUE);
                total += others[i] + mine[i];
                Vector2 q = i == 0 ? Vector2{724,731} : i == 1 ? Vector2{1047,858} : i == 2 ? Vector2{1176,1173} : i == 3 ? Vector2{1046,1495} : i == 4 ? Vector2{724,1617} : i == 5 ? Vector2{404,1495} : i == 6 ? Vector2{273,1173} : Vector2{404,858};
                text("Total: " + money(others[i] + mine[i]), q.x, q.y, 34);
                if (mine[i]) text("You: " + money(mine[i]), p.x, p.y - 110, 34, YELLOW);
            }
            total += mine[8] + mine[9];
            if (mine[8]) text("You: " + money(mine[8]), 328, 1650, 34, YELLOW);
            if (mine[9]) text("You: " + money(mine[9]), 1118, 1650, 34, YELLOW);
            if (t < 20 || t >= 25) {
                DrawCircle(724, 1050, 112, {60,15,60,255});
                text(t < 20 ? TextFormat("%d", 20 - t) : NAME[result], 724, 1020, t < 20 ? 110 : 48);
                text(t < 20 ? "Select Time" : "WIN", 724, 1100, 32);
            } else { DrawCircle(724, 1005, 55, {60,15,60,255}); text(TextFormat("%d", 25 - t), 724, 1005, 110); }
            int left = 86400 - now % 86400;
            text(TextFormat("%02d:%02d:%02d", left / 3600, left / 60 % 60, left % 60), 724, 1848, 32, WHITE);
            text(TextFormat("%lld", total), 625, 1930, 40);
            text(TextFormat("%lld", my), 838, 1930, 40);
            pic(ruby, 213, 2057, 90);
            text(TextFormat("%lld", balance), 420, 2078, 48);
            text(TextFormat("%lld", profit), 780, 2078, 48);
            DrawRing({256.f + chip * 234, 2250}, 100, 114, 0, 360, 64, WHITE);
            for (int i = 0; i < 8; i++) pic(icon[history[i]], 1240 - i * 128.f, 2425, 90);
            if (bigWin) { avatar(395, 2538, 24, {60,110,190,255}); text("Big Winner  |  " + bigName + "  |  " + money(bigWin), 770, 2538, 38); }
            if (panel == 0) {
                if (hit(192, 408, 120, 120)) break;
                if (hit(192, 551, 120, 120)) panel = 2;
                if (hit(1258, 408, 120, 120) || hit(1258, 548, 120, 120)) panel = 3;
                if (hit(1258, 690, 120, 120)) panel = 4;
                if (hit(1258, 833, 120, 120)) panel = 5;
                for (int i = 0; i < 5; i++) if (hit(256 + i * 234.f, 2250, 200, 200)) chip = i;
                for (int i = 0; i < 10; i++) {
                    Vector2 p = i < 8 ? POS[i] : Vector2{i == 8 ? 328.f : 1118.f, 1795};
                    if (t < 20 && hit(p.x, p.y, i < 8 ? 220 : 360, i < 8 ? 220 : 320) && balance >= CHIP[chip]) { mine[i] += CHIP[chip]; balance -= CHIP[chip]; save(); }
                }
                if (t < 20 && hit(1152, 2058, 280, 110)) repeat();
            }
            if (panel == 1 && !closed && t >= 25) {
                DrawTexture(winBg, 0, 0, WHITE);
                text(TextFormat("Round: %04lld", id % 10000), 372, 377, 46);
                text(TextFormat("Round %04lld's Result:", id % 10000), 724, 1038, 44);
                pic(icon[result], 380, 1036, 100); pic(icon[group], 1070, 1036, 110);
                text("This Round Earnings:", 724, 1165, 44);
                amount(TextFormat("%lld", earned), 724, 1270, 120);
                amount("This Round Bets: " + std::to_string(spent), 724, 1413, 50);
                int n = std::min((int)winners.size(), 3);
                const float X[3] = {724,465,982}, Y[3] = {1700,1745,1765};
                const Color C[3] = {{205,155,50,255},{140,150,175,255},{160,95,60,255}};
                for (int i = 0; i < n; i++) {
                    avatar(X[i], Y[i], 70, C[i]); text(TextFormat("%d", i + 1), X[i], Y[i] + 75, 46, WHITE);
                    text(winners[i].second, X[i], Y[i] + 135, 42, WHITE);
                    DrawRectangleRounded({X[i] - 120, Y[i] + 170, 240, 2030 - Y[i] - 170}, .3f, 8, C[i]);
                    amount(money(winners[i].first), X[i], (Y[i] + 2200) / 2, 46);
                }
                if (hit(525, 2240, 330, 120)) closed = true;
                if (hit(960, 2240, 310, 120)) { again = true; closed = true; }
                if (closed) panel = 0;
            } else if (panel == 1) panel = 0;
            if (panel >= 3) {
                DrawRectangle(0, 0, 1449, 2576, Fade({5,15,40,255}, .96f));
                std::vector<std::string> L;
                if (panel == 3) {
                    double w[8], sum = 0; odds(day, w); for (double v : w) sum += v;
                    L = {"HOW TO PLAY","Zeb Voice - Greedy Wheel","Official game, verified by Zeb Voice","1. Pick a chip","2. Tap a food, Salad or Pizza to bet","3. You have 20 seconds to bet","4. The wheel spins for 5 seconds","5. Match the result to win","Repeat: place your last bet again","Today's chances:"};
                    for (int i = 0; i < 8; i++) L.push_back(TextFormat("%s pays x%.0f   %.1f%%", NAME[i], PAY[i], w[i] * 100 / sum));
                    L.push_back("Salad (all vegetables) pays x1.25"); L.push_back("Pizza (all meats) pays x4.37");
                    L.push_back("Ruby is a Zeb Voice reward."); L.push_back("Use it to play Greedy Wheel"); L.push_back("in the Zeb Voice app.");
                } else if (panel == 4) {
                    L = {"MY REPORT"};
                    if (report.empty()) L.push_back("No bets yet");
                    for (auto& r : report) L.push_back(r);
                } else {
                    L = {"PLAYERS"};
                    std::vector<std::pair<long long, std::string>> list;
                    for (auto& kv : ranking) list.push_back({kv.second, kv.first});
                    std::sort(list.rbegin(), list.rend());
                    for (auto& r : list) L.push_back(r.second + "   " + money(r.first));
                }
                for (size_t i = 0; i < L.size(); i++) text(L[i], 724, 300 + i * 90.f, i ? 48 : 76, i ? WHITE : GOLDC);
                text("X", 1330, 150, 90);
                if (tap) panel = 0;
            }
        }
        rlPopMatrix();
        EndMode2D();
        EndDrawing();
    }
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
