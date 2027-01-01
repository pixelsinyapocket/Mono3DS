// Pixels inya pocket | GPL-3.0-or-later
#pragma once
#include "common/mono_wait.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "../../externals/libretro-common/libretro-common/include/libretro.h"

namespace MonoDS {
// Single active libretro instance. The frontend owns the library and the cartridge mapping.
struct Session {
    inline static Session* active{};
    using Word = uint32_t;
    std::array<Word, 256 * 384> frame{};
    std::vector<int16_t> sound;
    std::string directory, path, error;
    retro_system_av_info av{};
    bool white{}, white2{}, loaded{}, initialized{}, heart{}, platinum{}, down{}, manual{},
        automatic = true;
    int x = 128, y = 96, buttons{}, previous{}, menu{}, selected{}, pulse{}, blocked{};
    enum Layout { Top, Touch, Both, Inset, Keyboard, OriginalOverlay };
    Layout layout = Both;
    enum class Bar { None, Fight, Wild, Moves };
    Bar bar = Bar::None;
    bool supports_bar{};
    bool move_page{};
    int commands() const {
        if (!automatic || manual || !supports_bar)
            return 0;
        return bar == Bar::Wild ? 4 : bar == Bar::Fight ? 1 : 0;
    }
    void command(int index) {
        if (index < 0 || index >= commands() || pulse)
            return;
        selected = index;
        // Use the original touch targets. The game owns all action validation.
        constexpr int centers[]{128, 39, 215, 128};
        x = centers[index];
        y = index == 0 ? (white2 ? 96 : 82) : (white2 && index == 3 ? 179 : 169);
        pulse = 3;
    }
    // Bounded transition history. Never infer that a stationary panel is awaiting input.
    MonoInput::Tracker waits{};
    struct Transition {
        Word tick, lower;
        Layout view;
        int choices;
        MonoInput::Wait wait;
    };
    std::array<Transition, 128> changes{};
    Word sequence{}, ticks{};
    Word panel{};
    void record() {
        ++ticks;
        const auto& prev = changes[(sequence - 1) % changes.size()];
        if (!sequence || prev.view != display() || prev.choices != choices() || prev.wait != waits.current) {
            changes[sequence++ % changes.size()] = {ticks, panel, display(), choices(), waits.current};
        }
    }

#define DS_SYMBOLS(F)                                                                              \
    F(init)                                                                                        \
    F(deinit)                                                                                      \
    F(set_environment)                                                                             \
    F(set_video_refresh) F(set_input_state) F(set_input_poll) F(set_audio_sample)                  \
        F(set_audio_sample_batch) F(load_game) F(unload_game) F(run) F(get_memory_data)            \
            F(get_memory_size) F(get_system_av_info) F(api_version)
#define DS_MEMBER(n) decltype(&retro_##n) n{};
    DS_SYMBOLS(DS_MEMBER)
#undef DS_MEMBER
    static bool environment(unsigned cmd, void* data) {
        switch (cmd) {
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
            *static_cast<const char**>(data) = active->directory.c_str();
            return true;
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
            return true;
        case RETRO_ENVIRONMENT_GET_CAN_DUPE:
            *static_cast<bool*>(data) = true;
            return true;
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
            return *static_cast<retro_pixel_format*>(data) == RETRO_PIXEL_FORMAT_XRGB8888;
        case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
            *static_cast<unsigned*>(data) = 2;
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            auto& v = *static_cast<retro_variable*>(data);
            if (!strcmp(v.key, "melonds_touch_mode"))
                v.value = "touch";
            else if (!strcmp(v.key, "melonds_show_cursor"))
                v.value = "disabled";
            else if (!strcmp(v.key, "melonds_number_of_screen_layouts"))
                v.value = "1";
            else if (!strcmp(v.key, "melonds_screen_layout1"))
                v.value = "top-bottom";
            else
                return false;
            return true;
        }
        case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:
            if (static_cast<retro_message_ext*>(data)->level == RETRO_LOG_ERROR)
                active->error = static_cast<retro_message_ext*>(data)->msg;
            return true;
        default:
            return false;
        }
    }
    static int16_t input(unsigned port, unsigned device, unsigned, unsigned id) {
        if (port)
            return 0;
        const auto& s = *active;
        if (device == RETRO_DEVICE_JOYPAD && id < 16)
            return (s.buttons >> id) & 1;
        if (device != RETRO_DEVICE_POINTER)
            return 0;
        if (id == 0)
            return int16_t(s.x * 65534 / 255 - 32767);
        if (id == 1)
            return int16_t((192 + s.y) * 65534 / 383 - 32767);
        return (id == 2 || id == 3) && (s.down || s.pulse);
    }
    static void video(const void* p, unsigned w, unsigned h, size_t pitch) {
        if (!p)
            return;
        if (w != 256 || h != 384 || pitch < 1024) {
            active->error = "Unsupported DS video layout";
            return;
        }
        for (unsigned i = 0; i < h; i++)
            memcpy(active->frame.data() + 256 * i, static_cast<const uint8_t*>(p) + i * pitch,
                   1024);
    }
    static size_t audio(const int16_t* p, size_t n) {
        auto& v = active->sound;
        if (n && v.size() + n * 2 <= 16384)
            v.insert(v.end(), p, p + n * 2);
        return n;
    }
    template <class Resolve>
    bool open(Resolve resolve, std::string root, std::string file, const char* data, size_t size) {
        if (active || !data || size < 512)
            return false;
#define DS_BIND(n)                                                                                 \
    if (!(n = reinterpret_cast<decltype(n)>(resolve("retro_" #n))))                                \
        return false;
        DS_SYMBOLS(DS_BIND)
#undef DS_BIND
#undef DS_SYMBOLS
        if (api_version() != RETRO_API_VERSION)
            return false;
        directory = root;
        path = file;
        heart = !memcmp(data, "POKEMON HG", 10) && !memcmp(data + 12, "IPKE", 4) && data[30] == 0;
        platinum = !memcmp(data, "POKEMON PL", 10) && !memcmp(data + 12, "CPUE", 4) &&
                   (data[30] == 10 || data[30] == 0);
        white = !memcmp(data + 12, "IRAO", 4);
        white2 = !memcmp(data + 12, "IRDO", 4);
        active = this;
        sound.reserve(16384);
        set_environment(environment);
        set_input_poll([] {});
        set_input_state(input);
        set_video_refresh(video);
        set_audio_sample_batch(audio);
        set_audio_sample([](int16_t a, int16_t b) {
            int16_t pair[]{a, b};
            audio(pair, 1);
        });
        init();
        initialized = true;
        retro_game_info info{path.c_str(), data, size, nullptr};
        if (!(loaded = load_game(&info)))
            return false;
        get_system_av_info(&av);
        return av.timing.fps > 1 && av.timing.sample_rate > 0;
    }
    void close() {
        if (loaded)
            unload_game();
        if (initialized)
            deinit();
        loaded = initialized = false;
        if (active == this)
            active = nullptr;
    }
    ~Session() {
        close();
    }
    // Match known static DS backgrounds and controls in the core's software buffer.
    // Unknown screens always retain both originals. No readback or guest memory access.
    Word signature(int left = 0, int top = 0, int w = 256, int h = 192, int step = 5) const {
        Word v = 2166136261u;
        for (int j = top; j < top + h; j += step)
            for (int i = left; i < left + w; i += step)
                v = (v ^ (frame[(192 + j) * 256 + i] & 0xffffff)) * 16777619u;
        return v;
    }
    bool UnovaFight() const {
        // Both games pulse the background, White 2 also pulses the foreground.
        // Only the shape of the red legend stays constant.
        const int left = white2 ? 101 : 96, top = white2 ? 90 : 79;
        Word mark = 2166136261u;
        for (int j = top; j < top + (white2 ? 11 : 18); j += 2) {
            for (int i = left; i < left + (white2 ? 56 : 64); i += 2) {
                const Word p = frame[(192 + j) * 256 + i] & 0xffffff;
                const bool ink = white2 ? (p >> 16) > ((p >> 8) & 255) + 100 : p == 0xcb0038;
                mark = (mark ^ ink) * 16777619u;
            }
        }
        return white2 ? mark == 0xeac8abb9 && signature(21,164,36,9,2) == 0xaf3bfa55 &&
                           signature(110,175,36,10,2) == 0x8d527729 &&
                           signature(190,164,58,9,2) == 0x177e254f
                      : mark == 0xb65a7b75 && signature(20,160,38,14,2) == 0x41a35edd &&
                           signature(100,166,52,18,2) == 0x0b6b2a91 &&
                           signature(190,159,59,18,2) == 0xba27d56b;
    }
    void classify() {
        const Word bg = panel = signature();
        int next = heart && (bg == 0x32f511e3 || bg == 0x7da1383b) ? 1 : 0;
        if (heart && (bg == 0x36aac54f || bg == 0xe87dc429 || bg == 0xb9a56c85))
            next = 3;
        if ((heart && bg == 0xfcf5c2f5) || (platinum && bg == 0xf41651fa))
            next = 2;
        if (next != menu) {
            menu = next;
            selected = 0;
            if (next > 1)
                blocked |= previous & 0x1f0;
        }
        const bool plain = frame[49152] == frame.back() && frame[49152] == frame[73728] &&
                           std::all_of(frame.begin() + 49152, frame.end(),
                                       [this](Word p) { return p == frame[49152]; });
        const bool keyboard = (heart && (signature(16, 60, 220, 60, 3) == 0x97ba6bea || signature(16,56,218,26,2) == 0x4096b980)) ||
                              ((white || white2) && signature(40, 48, 184, 96, 2) == 0xcf94958);
        const bool decoration =
            ((white || white2) && (bg == 0x63fc3669 || bg == 0x3aaff0a1)) ||
            // Unova's empty striped background and Sinnoh's bare Poké Ball.
            (white && bg == 0xe7fd2801) ||
            (white2 && (bg == 0x138ced49 || bg == 0x38bfd291)) ||
            (platinum && (bg == 0x5f0e5d61 || bg == 0x119d39af || bg == 0xfb618b31)) ||
            (heart && (bg == 0xacf1cc49 || bg == 0x32f511e3 || bg == 0x7da1383b)) ||
            (platinum && (bg == 0xe80d685 || bg == 0x64056bd));
        layout = keyboard ? Keyboard : menu || plain || decoration ? Top : Both;
        // Sinnoh trainer and wild battles. Match the original Fight button inside its
        // blinking cursor, or the move grid frame and Cancel control. Names,
        // types, PP and player input stay entirely in the game.
        // Johto puts both portraits on the touch LCD. Keep the original
        // question with Yes/No afterwards, since it identifies the selection.
        if (heart && (bg == 0x1c9aca06 || (signature(28,44,72,114,3) == 0xa0d57e11 &&
                      signature(156,44,72,114,3) == 0x391eedb4)))
            layout = Touch;
        if (heart && (bg == 0xa0dc745d || (signature(0,0,160,16,3) == 0xc93b245 &&
                       signature(165,148,91,43,3) == 0xd776eb6e)))
            layout = Top; // empty pre-gear panel with redundant A prompt
        Bar next_bar = Bar::None;
        if ((white || white2) && layout == Both) {
            // Ignore the changing clock, wireless icons and cursor. Require
            // all four original legends; leave other action layouts intact.
            if (signature(0, 16, 256, 176) == (white2 ? 0xc3064fa0u : 0xa17bdc7du)) {
                layout = Top;
            } else if (supports_bar && UnovaFight()) {
                next_bar = Bar::Wild;
            } else if ((white2 ? signature(206,160,18,16,2) == 0x9aecd447 : signature(199,149,33,31,2) == 0xcbeb3129)) {
                unsigned occupied = 0;
                bool valid = true;
                for (int i = 0; i < 4; ++i) {
                    const int dx = i % 2 * 128, dy = i / 2 * 48;
                    if (signature(25 + dx,46 + dy,80,23,2) == 0x38653f45)
                        continue;
                    int ink = 0;
                    for (int y = 59; y < 70; y += 2)
                        for (int x = 17; x < 64; x += 2)
                            ink += (frame[(192 + dy + y)*256 + dx + x] & 0xffffff) == 0xfbfbfb;
                    if (ink < 3) {
                        valid = false;
                        break;
                    }
                    occupied |= 1u << i;
                }
                if (valid && occupied) {
                    next_bar = Bar::Moves;
                }
            }
        }
        // One screen, no manual switching. Keep the complete original roster
        // and Shift sheet together. Match fixed legends, never party contents.
        if (platinum && layout == Both && signature(221, 158, 32, 32, 2) == 0xd4bda2e8 &&
            (signature(12, 164, 170, 20, 2) == 0x4b4529b4 ||
             (signature(16, 168, 76, 16, 2) == 0x280f8f62 &&
              signature(120, 168, 79, 16, 2) == 0x2191014a)))
            layout = OriginalOverlay;
        if (platinum && layout == Both) {
            const bool fight = signature(20, 44, 33, 69, 3) == 0x6dc6d555 &&
                               signature(110, 49, 92, 60, 3) == 0x8c1b49b0;
            const bool moves = signature(95, 161, 67, 29, 3) == 0x4da52b02;
            if (fight && supports_bar) {
                const auto bag = signature(16, 158, 47, 18, 3);
                const auto run_button = signature(105, 171, 46, 16, 3);
                const auto party = signature(171, 155, 68, 20, 3);
                if (bag == 0x863e06f7 && run_button == 0x83092d5f && (party == 0xe2e43591 || signature(184,155,58,20,2) == 0x51a3155d))
                    next_bar = Bar::Wild;
                else if (bag == 0xe2b95075 && run_button == 0xa4f99835 && party == 0x7a127273)
                    next_bar = Bar::Fight;
            } else if (moves) {
                // Platinum move grid: a white type label or a plain empty slot.
                // Leave partial transitions and other grids to the original UI.
                unsigned occupied = 0;
                bool valid = true;
                for (int i = 0; i < 4; ++i) {
                    const int dx = (i % 2) * 128, dy = (i / 2) * 64;
                    if (signature(15 + dx, 33 + dy, 85, 32, 3) == 0x2ae751ee)
                        continue;
                    int ink = 0;
                    for (int y = 57; y < 67; y += 2)
                        for (int x = 17; x < 47; x += 2)
                            ink += (frame[(192 + dy + y) * 256 + dx + x] & 0xffffff) == 0xfbfbfb;
                    if (ink < 3) {
                        valid = false;
                        break;
                    }
                    occupied |= 1u << i;
                }
                if (valid && occupied) {
                    next_bar = Bar::Moves;
                }
            }
        }
        // DS move ownership and disabled slots are not independently verified.
        // Keep the entire live interface and give navigation back to the game.
        move_page = next_bar == Bar::Moves;
        if (move_page) {
            layout = OriginalOverlay;
            next_bar = Bar::None;
        }
        if (next_bar != bar) {
            blocked |= previous & 0x1f0;
            selected = 0;
            bar = next_bar;
        }
        if (bar != Bar::None)
            layout = Top;
        if (layout == Both && frame.front() == frame[49151] &&
            std::all_of(frame.begin(), frame.begin() + 49152,
                        [this](Word p) { return p == frame.front(); }))
            layout = Touch;
    }
    int choices() const {
        return automatic && !manual && menu > 1 ? menu : 0;
    }
    Layout display() const {
        return manual ? Inset : automatic ? layout : Both;
    }
    void choose(int index) {
        if (index < 0 || index >= choices() || pulse)
            return;
        selected = index;
        x = heart ? 130 : 120;
        y = menu == 3 ? 40 + 56 * index
            : heart     ? 72 + 48 * index
                        : 80 + 40 * index;
        pulse = 3;
    }
    void tick(int keys) {
        int edge = keys & ~previous;
        previous = keys;
        blocked &= keys;
        buttons = keys & ~blocked;
        edge &= ~blocked;
        if (const int count = commands()) {
            if (edge & 0x50)
                selected = (selected + count - 1) % count;
            else if (edge & 0xa0)
                selected = (selected + 1) % count;
            if (edge & 256)
                command(selected);
            blocked |= keys & 0x1f0;
            buttons &= ~0x1f0;
        } else if (menu == 1 && automatic && !manual) {
            // HeartGold tutorial also has touch-only pages. One A edge
            // activates the original hotspot, never both a tap and a key.
            if ((edge & 256) && !pulse) {
                x = 211;
                y = 170;
                pulse = 3;
            }
            blocked |= keys & 256;
            buttons &= ~256;
        } else if (choices() > 1) {
            if (edge & 0x50)
                selected = (selected + menu - 1) % menu;
            if (edge & 0xa0)
                selected = (selected + 1) % menu;
            if (edge & 256)
                choose(selected);
            blocked |= keys & 0x1f0;
            buttons &= ~0x1f0;
        }
        sound.clear();
        run();
        if (pulse)
            --pulse;
        classify();
        using MonoInput::Wait;
        const auto prompt = layout == Keyboard ? Wait::Keyboard :
            move_page ? Wait::Moves : bar != Bar::None || menu || layout == OriginalOverlay ? Wait::Choice : Wait::Unknown;
        waits.Observe(prompt, panel, (keys & 0x1f1) || down, down, layout != Top);
        record();
    }
};
} // namespace MonoDS
