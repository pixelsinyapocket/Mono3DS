// Pixels inya pocket | GPL-3.0-or-later
#include <cstdio>
#include <android/bitmap.h>
#include <arm_neon.h>
#include <dlfcn.h>
#include <jni.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "common/mono_ds.h"

namespace {
using namespace MonoDS;
Session* game;
void* core;
void* rom;
size_t length;
std::string save;
std::vector<char> last;
unsigned count;
std::string stringOf(JNIEnv* env, jstring str) {
    auto p = env->GetStringUTFChars(str, nullptr);
    std::string v(p);
    env->ReleaseStringUTFChars(str, p);
    return v;
}
void stop() {
    delete game;
    game = nullptr;
    if (rom && rom != MAP_FAILED)
        munmap(rom, length);
    rom = nullptr;
    if (core)
        dlclose(core);
    core = nullptr;
    last.clear();
}
bool flush() {
    if (!game || last.empty())
        return true;
    const auto p = game->get_memory_data(0);
    if (!p || game->get_memory_size(0) != last.size())
        return false;
    if (!memcmp(last.data(), p, last.size()))
        return true;
    const std::string temp = save + ".tmp";
    auto f = fopen(temp.c_str(), "wb");
    if (!f)
        return false;
    bool ok = fwrite(p, 1, last.size(), f) == last.size() && !fflush(f) && !fsync(fileno(f));
    if (fclose(f) || !ok || rename(temp.c_str(), save.c_str()))
        return false;
    memcpy(last.data(), p, last.size());
    return true;
}
} // namespace
#define METHOD(type, n)                                                                            \
    extern "C" JNIEXPORT type JNICALL Java_org_citra_citra_1emu_activities_DsActivity_##n
METHOD(jint, startGame)(JNIEnv* env, jclass, jint fd, jstring dir, jstring file) {
    if (game)
        return 0;
    struct stat st{};
    if (fstat(fd, &st) || st.st_size < 512 || st.st_size > 536870912)
        return 0;
    length = st.st_size;
    rom = mmap(nullptr, length, PROT_READ, MAP_PRIVATE, fd, 0);
    core = dlopen("libmelondsds.so", RTLD_LOCAL | RTLD_NOW);
    game = new Session;
    const std::string root = stringOf(env, dir), name = stringOf(env, file);
    if (rom == MAP_FAILED || !core ||
        !game->open([](const char* n) { return dlsym(core, n); }, root, name, (const char*)rom,
                    length)) {
        stop();
        return 0;
    }
    save = root + "/" + name + ".sav";
    auto ram = game->get_memory_data(0);
    if (ram) {
        last.resize(game->get_memory_size(0));
        memcpy(last.data(), ram, last.size());
        auto f = fopen(save.c_str(), "rb");
        if (f) {
            bool ok = fread(last.data(), 1, last.size(), f) == last.size() && fgetc(f) == EOF &&
                      !ferror(f);
            fclose(f);
            if (!ok) {
                stop();
                return 0;
            }
            memcpy(ram, last.data(), last.size());
        } else if (errno != ENOENT) {
            stop();
            return 0;
        }
    }
    count = 0;
    return int(game->av.timing.sample_rate + 0.5);
}
METHOD(jboolean, saveGame)(JNIEnv*, jclass) {
    return flush();
}
METHOD(void, stopGame)(JNIEnv*, jclass) {
    stop();
}
METHOD(jint, stepGame)(JNIEnv* env, jclass, jobject bitmap, jshortArray sound, jint keys,
                       jint input, jint x, jint y, jint action) {
    if (!game)
        return -1;
    auto& s = *game;
    s.manual = input & 1;
    s.automatic = !(input & 2);
    s.down = input & 4;
    if (!s.pulse) {
        s.x = x;
        s.y = y;
    }
    if (input & 8)
        s.pulse = 2;
    if (action >= 0)
        s.choose(action);
    s.tick(keys);
    if (++count % 120 == 0 && !flush())
        return -1;
    void* data = nullptr;
    if (AndroidBitmap_lockPixels(env, bitmap, &data))
        return -1;
    for (size_t i = 0; i < s.frame.size(); i += 16) {
        auto v = vld4q_u8(reinterpret_cast<const uint8_t*>(s.frame.data() + i));
        std::swap(v.val[0], v.val[2]);
        v.val[3] = vdupq_n_u8(255);
        vst4q_u8((uint8_t*)data + 4 * i, v);
    }
    AndroidBitmap_unlockPixels(env, bitmap);
    int n = std::min(int(s.sound.size()), env->GetArrayLength(sound));
    if (n)
        env->SetShortArrayRegion(sound, 0, n, s.sound.data());
    return (n << 8) | (s.selected << 6) | (s.choices() << 4) | s.display();
}
