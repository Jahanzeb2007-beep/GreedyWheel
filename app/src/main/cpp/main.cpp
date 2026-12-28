#include "raylib.h"
#include <algorithm>
#include <functional>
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
static const Color GOLDC = {250,215,135,255}, NAVYBG = {20,50,100,255};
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

// Bell-like notes with harmonics. step > 0 plays the notes one after another.
static Sound synth(std::vector<float> notes, float step, float secs, float vol) {
    int rate = 44100, n = rate * (step * (notes.size() - 1) + secs);
    std::vector<float> mix(n, 0);
    for (size_t k = 0; k < notes.size(); k++)
        for (int i = 0, at = k * step * rate; i < secs * rate && at + i < n; i++) {
            float t = (float)i / rate, env = std::min(1.f, t * 200) * expf(-4 * t / secs);
            float p = 2 * PI * notes[k] * t;
            mix[at + i] += env * (sinf(p) + .4f * sinf(2 * p) + .2f * sinf(3 * p));
        }
    std::vector<short> d(n);
    for (int i = 0; i < n; i++) d[i] = 32000 * tanhf(mix[i] * vol);
    Wave w = {(unsigned)n, (unsigned)rate, 16, 1, d.data()};
    return LoadSoundFromWave(w);
}
static std::string hostExtra(const char* key) {
    android_app* app = GetAndroidApp(); JavaVM* vm = app->activity->vm; JNIEnv* env;
    vm->AttachCurrentThread(&env, nullptr);
    jclass c = env->GetObjectClass(app->activity->clazz);
    jstring k = env->NewStringUTF(key);
    jstring v = (jstring)env->CallObjectMethod(app->activity->clazz, env->GetMethodID(c, "extra", "(Ljava/lang/String;)Ljava/lang/String;"), k);
    const char* u = env->GetStringUTFChars(v, nullptr);
    std::string out = u;
    env->ReleaseStringUTFChars(v, u); env->DeleteLocalRef(v); env->DeleteLocalRef(k); env->DeleteLocalRef(c);
    vm->DetachCurrentThread();
    return out;
}
static void card(Rectangle r, Color top = {24,60,120,255}, Color bottom = {8,22,55,255}) {
    DrawRectangleRounded({r.x - 8, r.y - 8, r.width + 16, r.height + 16}, 60.f / std::min(r.width, r.height), 12, GOLDC);
    DrawRectangleRounded(r, 50.f / std::min(r.width, r.height), 12, bottom);
    DrawRectangleGradientV(r.x + 20, r.y + 6, r.width - 40, r.height * .5f, top, bottom);
}
static void tick(float x, float y) {
    DrawPoly({x, y}, 16, 34, 0, GOLDC); DrawCircle(x, y, 26, {30,150,245,255});
    DrawLineEx({x - 14, y}, {x - 3, y + 11}, 8, WHITE); DrawLineEx({x - 5, y + 11}, {x + 15, y - 10}, 8, WHITE);
}

// Blue backdrop with slow twinkles: fills whatever the 9:16 artwork does not cover.
static void backdrop(float sw, float sh) {
    DrawRectangleGradientV(0, 0, sw, sh / 2 + 1, {13,32,66,255}, {24,66,128,255});
    DrawRectangleGradientV(0, sh / 2, sw, sh / 2 + 1, {24,66,128,255}, {10,24,52,255});
    for (int i = 0; i < 46; i++) {
        float a = .5f + .5f * sinf(GetTime() * (1.2f + i % 5 * .35f) + i * 1.7f);
        float x = fmodf(i * 137.5f, 1000) / 1000 * sw, y = fmodf(i * 311.7f, 997) / 997 * sh;
        DrawCircle(x, y, sw / 420 + sw / 260 * a, Fade(GOLDC, .15f + .55f * a));
    }
}
static void sparkle(float x, float y, float r, float a) {
    Color c = Fade(WHITE, a);
    DrawEllipse(x, y, r, r * .16f, c); DrawEllipse(x, y, r * .16f, r, c);
}
// Splash art with a gold-framed progress bar, k goes from 0 to 1.
static void loadingScreen(Texture2D art, float sw, float sh, float k) {
    float c = std::max(sw / 1449.f, sh / 3220.f), t = GetTime();
    ClearBackground({10,26,69,255});
    rlPushMatrix(); rlTranslatef((sw - 1449 * c) / 2, (sh - 3220 * c) / 2, 0); rlScalef(c, c, 1);
    DrawTexture(art, 0, 0, WHITE);
    DrawCircleGradient(724, 1330, 620, Fade(SKYBLUE, .08f + .08f * sinf(t * 3)), Fade(SKYBLUE, 0));
    for (int i = 0; i < 18; i++) {
        float a = std::max(0.f, sinf(t * 2.5f + i * 2.1f)), g = i * .349f + t * .15f;
        sparkle(724 + cosf(g) * (470 + i % 3 * 60), 1330 + sinf(g) * (470 + i % 4 * 45), 18 + 18 * a, a);
    }
    text(TextFormat("Loading... %d%%", (int)(k * 100)), 724, 2360, 82);
    DrawRectangleRounded({214,2432,1020,96}, 1, 16, {190,140,60,255});
    DrawRectangleRounded({222,2440,1004,80}, 1, 16, GOLDC);
    DrawRectangleRounded({234,2452,980,56}, 1, 16, {8,20,50,255});
    float w = std::max(56.f, 980 * k);
    DrawRectangleRounded({234,2452,w,56}, 1, 16, {30,140,245,255});
    DrawRectangleRounded({250,2458,w - 32,18}, 1, 8, Fade(WHITE, .35f));
    float shine = 250 + fmodf(t * 520, std::max(1.f, w - 60));
    DrawCircleGradient(shine, 2480, 30, Fade(WHITE, .7f), Fade(WHITE, 0));
    DrawCircleGradient(214 + w, 2480, 70, WHITE, Fade(SKYBLUE, 0));
    sparkle(214 + w, 2480, 60, .9f);
    for (int i = 0; i < 2; i++) {
        float x = i ? 1248.f : 200.f;
        DrawPoly({x, 2480}, 4, 46, 0, GOLDC); DrawPoly({x, 2480}, 4, 24, 0, {40,160,250,255});
    }
    for (int i = 0; i < 2; i++) { DrawPoly({724, i ? 2532.f : 2428.f}, 4, 28, 0, GOLDC); DrawPoly({724, i ? 2532.f : 2428.f}, 4, 13, 0, {40,160,250,255}); }
    rlPopMatrix();
}

int main() {
    SetConfigFlags(FLAG_FULLSCREEN_MODE | FLAG_MSAA_4X_HINT);
    InitWindow(0, 0, "Greedy Wheel");
    SetTargetFPS(60);
    auto tex = [](const char* f) { Texture2D t = LoadTexture(f); SetTextureFilter(t, TEXTURE_FILTER_BILINEAR); return t; };
    // show the loading screen first, then load everything else one item per frame
    Texture2D load = tex("loading.png"), bg{}, winBg{}, setBg{}, dp{};
    font = LoadFontEx("font.ttf", 96, nullptr, 0); SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
    BeginDrawing(); loadingScreen(load, GetScreenWidth(), GetScreenHeight(), 0); EndDrawing();
    Sound click{}, blip{}, winSound{}, loseSound{}, song{};
    std::thread(pinger).detach();
    std::string uid = hostExtra("userId"), uname = hostExtra("userName"), dpPath = hostExtra("dpPath");
    if (uname.empty()) uname = "Player";
    std::vector<std::function<void()>> steps = {
        [&] { bg = tex("main.png"); }, [&] { winBg = tex("win.png"); }, [&] { setBg = tex("set.png"); },
        [&] { ruby = tex("ruby.png"); if (!dpPath.empty()) dp = tex(dpPath.c_str()); },
        [&] { for (int i = 0; i < 10; i++) icon[i] = tex(TextFormat("i%d.png", i)); },
        [&] { InitAudioDevice(); click = synth({1047,1568}, .04f, .15f, .7f); blip = synth({880}, 0, .09f, .6f); },
        [&] { winSound = synth({523,659,784,1047,1319,1568}, .11f, .9f, .6f); loseSound = synth({392,330}, .18f, .5f, .5f); },
        [&] { song = synth({262,330,392,523,392,330,220,262,330,440,330,262,175,220,262,349,262,220,196,247,294,392,294,247}, .3f, .7f, .22f); },
    };
    size_t done = 0;
    double started = GetTime(), openedAt = 0, tapAt = -9;
    Vector2 tapPos{};

    long long balance = 1000000, profit = 0, profitDay = 0, myId = 0;
    int sfx = 1, music = 1, vib = 1;
    if (char* f = LoadFileText("save2.txt")) {
        sscanf(f, "%lld %lld %lld %d %d %d %lld", &balance, &profit, &profitDay, &sfx, &music, &vib, &myId);
        UnloadFileText(f);
    }
    if (!myId) myId = 1000000 + rd() % 9000000;
    if (uid.empty()) uid = std::to_string(myId);
    auto save = [&] {
        std::string s = TextFormat("%lld %lld %lld %d %d %d %lld", balance, profit, profitDay, sfx, music, vib, myId);
        SaveFileText("save2.txt", (char*)s.c_str());
    };

    long long mine[10] = {0}, last[10] = {0}, others[8] = {0}, round = -1, earned = 0, spent = 0, bigWin = 0;
    int chip = 0, result = 0, panel = 0, botPick[5], lastSpin = -1, lastSec = -1; long long botBet[5];
    bool settled = false, again = false;
    double popAt = 0;
    std::string bigName;
    std::vector<int> history;
    std::vector<std::pair<long long, std::string>> winners;
    std::map<std::string, long long> ranking;
    for (int i = 0; i < 8; i++) history.push_back(draw(time(nullptr) / 86400));
    auto play = [&](Sound s) { if (sfx) PlaySound(s); };
    auto face = [&](float x, float y, float r, Color c, bool me) {
        avatar(x, y, r, c);
        if (me && dp.id) { pic(dp, x, y, r * 2); DrawRing({x, y}, r - 2, r * 1.45f, 0, 360, 48, c); DrawRing({x, y}, r - 2, r + 6, 0, 360, 48, GOLDC); }
    };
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
            round = id; settled = false; result = draw(day);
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
            if (spent) std::copy(mine, mine + 10, last);
            if (earned) winners.push_back({earned, uname});
            for (int b = 0; b < 5; b++) if (botPick[b] == result) winners.push_back({botBet[b] * (long long)PAY[result], TextFormat("Bot %d", b + 1)});
            std::sort(winners.rbegin(), winners.rend());
            for (auto& w : winners) ranking[w.second] += w.first;
            if (!winners.empty()) { bigWin = winners[0].first; bigName = winners[0].second; }
            history.insert(history.begin(), result); history.resize(8);
            // the result card opens only for rounds you bet on
            if (spent && panel == 0) { panel = 1; popAt = GetTime(); play(earned ? winSound : loseSound); if (vib) vibrate(); }
            save();
        }
        float k = 1;
        if (!openedAt) {
            if (done < steps.size()) steps[done++]();
            k = std::min((float)done / steps.size(), (float)(GetTime() - started) / 3.f);
            if (k >= 1) openedAt = GetTime();
        }
        if (openedAt) {
            if (music && !IsSoundPlaying(song)) PlaySound(song);
            if (!music && IsSoundPlaying(song)) StopSound(song);
        }

        float sw = GetScreenWidth(), sh = GetScreenHeight();
        float s = std::min(sw / 1449.f, sh / 2576.f), ox = (sw - 1449 * s) / 2, oy = (sh - 2576 * s) / 2;
        Vector2 m = {(GetMousePosition().x - ox) / s, (GetMousePosition().y - oy) / s};
        bool tap = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        auto hit = [&](float x, float y, float w, float h) {
            bool yes = tap && CheckCollisionPointRec(m, {x - w / 2, y - h / 2, w, h});
            if (yes) { tap = false; play(click); if (vib) vibrate(); }
            return yes;
        };
        BeginDrawing();
        if (!openedAt) { loadingScreen(load, sw, sh, k); EndDrawing(); continue; }
        if (tap) { tapAt = GetTime(); tapPos = GetMousePosition(); }
        // plain blue around the artwork, never a second copy of it
        backdrop(sw, sh);
        rlPushMatrix(); rlTranslatef(ox, oy, 0); rlScalef(s, s, 1);
        if (panel == 2) {
            DrawTexture(setBg, 0, 0, WHITE);
            text(TextFormat("Round: %lld", id % 10000), 724, 122, 46);
            DrawRectangle(1140, 92, 235, 100, {18,42,88,255});
            text(uname, 1255, 118, 38, WHITE); text("ID " + uid, 1255, 168, 36);
            if (dp.id) face(1055, 122, 58, NAVYBG, true);
            amount(TextFormat("%lld", balance), 965, 1658, 54);
            int* sw3[3] = {&sfx, &music, &vib};
            static float knob[3] = {1,1,1};
            for (int i = 0; i < 3; i++) {
                float y = 972 + i * 144;
                knob[i] += (*sw3[i] - knob[i]) * .25f;
                card({984,y - 34,168,68}, *sw3[i] ? Color{90,210,250,255} : Color{90,100,130,255}, *sw3[i] ? Color{25,140,220,255} : Color{50,60,90,255});
                text(*sw3[i] ? "ON" : "OFF", 1105 - knob[i] * 70, y, 38, WHITE);
                DrawCircle(1018 + knob[i] * 100, y, 30, RAYWHITE);
                if (hit(1068, y, 200, 100)) { *sw3[i] ^= 1; save(); }
            }
            card({374,1766,700,215});
            text("$1", 724, 1825, 84, WHITE); amount("1,000,000 Ruby", 724, 1925, 62);
            if (hit(1008, 1402, 300, 90)) panel = 3;
            if (hit(1238, 700, 120, 120) || hit(485, 2115, 420, 120)) panel = 0;
        } else {
            DrawTexture(bg, 0, 0, WHITE);
            text(TextFormat("Round: %lld", id % 10000), 396, 410, 46);
            int ms = ping;
            text(ms < 0 ? "--" : TextFormat("%dms", ms), 1112, 410, 40, GREEN);
            long long total = mine[8] + mine[9], my = 0;
            for (int i = 0; i < 10; i++) my += mine[i];
            float e = std::max(0.f, std::min(1.f, (t - 20 + (float)fmod(GetTime(), 1.0)) / 4.6f));
            int spin = (int)((1 - (1 - e) * (1 - e)) * (32 + result));
            if (t >= 20 && t < 25 && spin != lastSpin) { lastSpin = spin; play(blip); }
            if (t >= 15 && t < 20 && t != lastSec) { lastSec = t; play(blip); }
            const Vector2 Q[8] = {{724,731},{1047,858},{1176,1173},{1046,1495},{724,1617},{404,1495},{273,1173},{404,858}};
            for (int i = 0; i < 8; i++) {
                Vector2 p = POS[i];
                bool lit = t >= 25 ? result == i : t >= 20 && spin % 8 == i;
                if (t >= 20 && !lit) DrawCircle(p.x, p.y, 108, Fade(BLACK, .55f));
                if (lit) { DrawCircleGradient(p.x, p.y, 170, Fade(WHITE, .55f), Fade(GOLDC, 0)); DrawRing(p, 108, 122, 0, 360, 64, WHITE); }
                if (t < 20 && (int)(GetTime() * 4) % 8 == i) DrawRing(p, 108, 118, 0, 360, 64, SKYBLUE);
                total += others[i] + mine[i];
                text("Total: " + money(others[i] + mine[i]), Q[i].x, Q[i].y, 34);
                if (mine[i]) { card({p.x - 80,p.y - 135,160,44}); text(money(mine[i]), p.x, p.y - 113, 34, YELLOW); }
            }
            for (int i = 8; i < 10; i++) if (mine[i]) { float x = i == 8 ? 328 : 1118; card({x - 80,1590,160,44}); text(money(mine[i]), x, 1612, 34, YELLOW); }
            DrawCircleGradient(724, 1050, 138, {110,30,90,255}, {45,10,55,255});
            DrawRing({724,1050}, 134, 146, 0, 360, 64, GOLDC);
            float pulse = 1 + .07f * sinf(GetTime() * 6);
            for (int i = 0; i < 12; i++) {
                float g = i * PI / 6 + GetTime() * (t >= 20 && t < 25 ? 3.f : .6f);
                sparkle(724 + cosf(g) * 185, 1050 + sinf(g) * 185, 20, .35f + .3f * sinf(GetTime() * 4 + i));
            }
            for (int i = 0; i < 14; i++) {
                float a = std::max(0.f, sinf(GetTime() * 1.8f + i * 2.3f));
                sparkle(150 + (i * 389) % 1150, 620 + (i * 571) % 1000, 14 + 16 * a, a * .8f);
            }
            sparkle(1045 + fmodf(GetTime() * 140, 420), 2010, 26, fmodf(GetTime() * 140, 420) < 220 ? .9f : 0);
            text(t < 20 ? TextFormat("%d", 20 - t) : t < 25 ? TextFormat("%d", 25 - t) : NAME[result], 724, 1025, (t < 25 ? 120 : 50) * pulse);
            text(t < 20 ? "Select Time" : t < 25 ? "The Result is Coming" : "WIN", 724, 1112, t >= 20 && t < 25 ? 22 : 32, WHITE);
            int left = 86400 - now % 86400;
            text(TextFormat("%02d:%02d:%02d", left / 3600, left / 60 % 60, left % 60), 724, 1848, 32, WHITE);
            text(TextFormat("%lld", total), 625, 1930, 40);
            text(TextFormat("%lld", my), 838, 1930, 40);
            DrawCircle(213, 2056, 48, {14,38,78,255}); pic(ruby, 213, 2056, 100);
            text(TextFormat("%lld", balance), 420, 2078, 48);
            text(TextFormat("%lld", profit), 780, 2078, 48);
            DrawRing({256.f + chip * 234, 2250}, 100 * pulse, 114 * pulse, 0, 360, 64, GOLDC);
            for (int i = 0; i < 8; i++) { float x = 1240 - i * 128.f; pic(icon[history[i]], x, 2425, 90); DrawRing({x,2425}, 44, 50, 0, 360, 32, GOLDC); }
            text("NEW", 1240, 2368, 34, YELLOW);
            if (bigWin) { face(395, 2538, 26, {60,110,190,255}, bigName == uname); text("Big Winner  |  " + bigName + "  |  " + money(bigWin), 780, 2538, 38); }
            if (panel == 0) {
                if (hit(192, 408, 120, 120)) break;
                if (hit(192, 551, 120, 120)) panel = 2;
                if (hit(1258, 408, 120, 120) || hit(1258, 548, 120, 120)) panel = 3;
                if (hit(1258, 690, 120, 130)) panel = 4;
                for (int i = 0; i < 5; i++) if (hit(256 + i * 234.f, 2250, 200, 200)) chip = i;
                for (int i = 0; i < 10; i++) {
                    Vector2 p = i < 8 ? POS[i] : Vector2{i == 8 ? 328.f : 1118.f, 1795};
                    if (t < 20 && hit(p.x, p.y, i < 8 ? 220 : 360, i < 8 ? 220 : 320) && balance >= CHIP[chip]) { mine[i] += CHIP[chip]; balance -= CHIP[chip]; save(); }
                }
                if (t < 20 && hit(1152, 2058, 280, 110)) repeat();
            }
            if (panel == 1) {
                float a = std::min(1.f, (float)(GetTime() - popAt) * 3);
                DrawTexture(winBg, 0, 0, WHITE);
                // one clean panel inside the gold frame, so nothing from the artwork shows through
                DrawRectangle(272, 955, 905, 1085, {10,32,72,255});
                DrawRectangleGradientV(272, 955, 905, 600, {24,68,130,255}, {10,32,72,255});
                card({255,2085,940,90});
                text(uname + "   ID " + uid, 724, 2130, 36);
                DrawRectangle(245, 350, 260, 55, {10,28,62,255});
                text(TextFormat("Round: %04lld", id % 10000), 372, 377, 46);
                pic(icon[result], 350, 1040, 110); pic(icon[group], 1100, 1040, 120);
                text(TextFormat("Round %04lld's Result:", id % 10000), 724, 1038, 46);
                text("This Round Earnings:", 724, 1165, 50);
                amount(TextFormat("%lld", (long long)(earned * a)), 724, 1270, 120);
                amount("This Round Bets: " + std::to_string(spent), 724, 1405, 50);
                text("This Round Ranking:", 724, 1520, 50);
                int n = std::min((int)winners.size(), 3);
                const float X[3] = {724,450,998}, Y[3] = {1650,1700,1720};
                const Color C[3] = {{205,155,50,255},{140,150,175,255},{160,95,60,255}};
                for (int i = 0; i < n; i++) {
                    float y = Y[i] + (1 - a) * 80;
                    face(X[i], y, 62, C[i], winners[i].second == uname);
                    text(TextFormat("%d", i + 1), X[i], y + 68, 46, WHITE);
                    text(winners[i].second.substr(0, 12), X[i], y + 125, 40, WHITE);
                    DrawRectangleRounded({X[i] - 115, y + 160, 230, 2025 - y - 160}, .25f, 8, C[i]);
                    amount(money(winners[i].first), X[i], (y + 2185) / 2, 42);
                }
                if (earned) for (int i = 0; i < 60; i++)
                    DrawRectanglePro({(float)(i * 173 % 1449), (float)fmod(i * 97 + (GetTime() - popAt) * (300 + i % 5 * 70), 2576.0), 16, 30}, {8,15}, GetTime() * 200 + i * 40, i % 3 ? GOLDC : SKYBLUE);
                if (hit(525, 2240, 330, 120)) panel = 0;
                if (hit(960, 2240, 310, 120)) { again = true; panel = 0; }
            }
            if (panel >= 3) {
                DrawRectangle(-200, -600, 1850, 3800, Fade({3,10,30,255}, .85f));
                card({90,110,1270,2360});
                if (panel == 3) {
                    double w[8], sum = 0; odds(day, w); for (double v : w) sum += v;
                    text("HOW TO PLAY", 724, 220, 92);
                    text("Zeb Voice - Greedy Wheel", 724, 325, 52, WHITE);
                    card({180,380,1090,100}, {45,100,180,255}, {20,55,115,255});
                    tick(250, 430); text("Official game, verified by Zeb Voice", 750, 430, 46);
                    const char* R[6] = {"1. Pick a chip","2. Tap a food, Salad or Pizza to bet","3. You have 20 seconds to bet","4. The wheel spins for 5 seconds","5. Match the result to win","Repeat: place your last bet again"};
                    for (int i = 0; i < 6; i++) text(R[i], 724, 560 + i * 78.f, 46, WHITE);
                    text("Today's chances:", 724, 1055, 56);
                    for (int i = 0; i < 8; i++) {
                        float x = 160 + (i % 2) * 575, y = 1110 + (i / 2) * 175;
                        card({x,y,555,150});
                        pic(icon[i], x + 75, y + 75, 125);
                        text(TextFormat("%s pays x%.0f", NAME[i], PAY[i]), x + 345, y + 48, 40, WHITE);
                        text(TextFormat("%.1f%%", w[i] * 100 / sum), x + 345, y + 104, 46);
                    }
                    pic(icon[8], 220, 1870, 110); text("Salad (all vegetables) pays x1.25", 780, 1870, 44, WHITE);
                    pic(icon[9], 220, 2000, 120); text("Pizza (all meats) pays x4.37", 780, 2000, 44, WHITE);
                    text("Ruby is a Zeb Voice reward.", 724, 2180, 46);
                    text("Use it to play Greedy Wheel", 724, 2260, 46);
                    text("in the Zeb Voice app.", 724, 2340, 46);
                } else {
                    text("PLAYERS", 724, 240, 92);
                    std::vector<std::pair<long long, std::string>> list;
                    for (auto& kv : ranking) list.push_back({kv.second, kv.first});
                    std::sort(list.rbegin(), list.rend());
                    for (size_t i = 0; i < list.size() && i < 8; i++) {
                        float y = 430 + i * 200.f;
                        card({180,y - 80,1090,160});
                        text(TextFormat("%d", (int)i + 1), 260, y, 60);
                        face(400, y, 55, {60,110,190,255}, list[i].second == uname);
                        text(list[i].second.substr(0, 12), 690, y, 48, WHITE);
                        amount(money(list[i].first), 1090, y, 46);
                    }
                }
                DrawCircle(1315, 140, 62, GOLDC); DrawCircle(1315, 140, 52, {150,25,50,255}); text("X", 1315, 140, 60, WHITE);
                if (tap) { play(click); panel = 0; }
            }
        }
        rlPopMatrix();
        if (oy > 1) {
            int f = 36 * s;
            DrawRectangleGradientV(0, oy - 1, sw, f, {14,36,74,255}, {14,36,74,0});
            DrawRectangleGradientV(0, sh - oy - f + 1, sw, f, {12,30,62,0}, {12,30,62,255});
        }
        float ta = (GetTime() - tapAt) / .45f;
        if (ta < 1) DrawRing(tapPos, sw * .09f * ta, sw * .09f * ta + 4, 0, 360, 48, Fade(GOLDC, 1 - ta));
        float fade = 1 - (GetTime() - openedAt) / .5f;
        if (fade > 0) DrawRectangle(0, 0, sw, sh, Fade({10,26,69,255}, fade));
        EndDrawing();
    }
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
